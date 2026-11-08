// 五区审阅工作区实现（implement.md §P3.1 / T5）。
// 完全离线；校审经 ReviewService 工作线程，本文件只在主线程更新 UI，不触碰 worker。
#include "gui/mainWindow.h"

#include "common/unicode.h"

#include <QAbstractItemView>
#include <QAction>
#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QStringList>
#include <QStatusBar>
#include <QSysInfo>
#include <QTextCursor>
#include <QTextEdit>  // QTextExtraSelection
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace proofreader {

namespace {
QString severityLabel(const std::string& s) {
    if (s == "error") return QString::fromUtf8("错误");
    if (s == "warning") return QString::fromUtf8("警告");
    if (s == "suggestion") return QString::fromUtf8("建议");
    return QString::fromStdString(s);
}
// 码点区间 → 块文本内的 UTF-16 偏移（借助 unicode::sliceCp 的 UTF-8 前缀长度）。
int cpToU16(const std::string& utf8, uint32_t cp) {
    return static_cast<int>(
        QString::fromStdString(unicode::sliceCp(utf8, 0, cp)).size());
}
}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QString::fromUtf8("公文校审工作台"));
    service_.setUserDictPath(QString());  // 使用默认用户目录
    buildUi();

    connect(&service_, &ReviewService::progress, this, &MainWindow::onProgress);
    connect(&service_, &ReviewService::reviewFinished, this,
            &MainWindow::onReviewFinished);
    connect(&service_, &ReviewService::reviewFailed, this, &MainWindow::onReviewFailed);
    connect(&service_, &ReviewService::reviewCancelled, this, &MainWindow::onReviewCancelled);

    resize(1200, 760);
    statusArch_->setText(QString::fromUtf8("架构：%1").arg(
        QSysInfo::currentCpuArchitecture()));
    statusModel_->setText(QString::fromUtf8("模型：未安装（规则模式）"));
    statusElapsed_->setText(QString::fromUtf8("耗时：-"));
}

void MainWindow::buildUi() {
    // ---- (1) 工具栏 ----
    QToolBar* bar = addToolBar(QString::fromUtf8("工具栏"));
    bar->setMovable(false);
    actOpen_ = bar->addAction(QString::fromUtf8("打开…"));
    actQuick_ = bar->addAction(QString::fromUtf8("快速校审"));
    actFull_ = bar->addAction(QString::fromUtf8("全面校审"));
    actFull_->setEnabled(false);
    actFull_->setToolTip(QString::fromUtf8("模型未安装（当前为规则模式）"));
    actCancel_ = bar->addAction(QString::fromUtf8("取消"));
    actCancel_->setEnabled(false);
    bar->addSeparator();
    actExportReport_ = bar->addAction(QString::fromUtf8("导出报告"));
    actExportCopy_ = bar->addAction(QString::fromUtf8("导出副本"));

    connect(actOpen_, &QAction::triggered, this, &MainWindow::onOpen);
    connect(actQuick_, &QAction::triggered, this, &MainWindow::onQuickReview);
    connect(actCancel_, &QAction::triggered, this, &MainWindow::onCancel);
    connect(actExportReport_, &QAction::triggered, this, &MainWindow::onExportReport);
    connect(actExportCopy_, &QAction::triggered, this, &MainWindow::onExportCopy);

    // ---- 中央：左(预览+卡片) / 右(问题列表) ----
    QSplitter* root = new QSplitter(Qt::Horizontal, this);

    // (2) 只读预览
    previewEdit_ = new QPlainTextEdit;
    previewEdit_->setReadOnly(true);
    previewEdit_->setLineWrapMode(QPlainTextEdit::NoWrap);

    // (4) 问题卡片
    QGroupBox* card = new QGroupBox(QString::fromUtf8("问题详情"));
    QGridLayout* cg = new QGridLayout(card);
    originalEdit_ = new QLineEdit;
    originalEdit_->setReadOnly(true);
    originalEdit_->setPlaceholderText(QString::fromUtf8("原文（点击右侧问题定位）"));
    suggestionEdit_ = new QLineEdit;
    suggestionEdit_->setReadOnly(true);
    suggestionEdit_->setPlaceholderText(QString::fromUtf8("建议"));
    explainLabel_ = new QLabel;
    explainLabel_->setWordWrap(true);
    explainLabel_->setStyleSheet("color:#444;");
    sourceLabel_ = new QLabel;
    sourceLabel_->setWordWrap(true);
    sourceLabel_->setStyleSheet("color:#666;");
    acceptBtn_ = new QPushButton(QString::fromUtf8("接受"));
    ignoreBtn_ = new QPushButton(QString::fromUtf8("忽略"));
    addDictBtn_ = new QPushButton(QString::fromUtf8("加入词典"));
    acceptBtn_->setEnabled(false);
    ignoreBtn_->setEnabled(false);
    addDictBtn_->setEnabled(false);
    cg->addWidget(new QLabel(QString::fromUtf8("原文")), 0, 0);
    cg->addWidget(originalEdit_, 0, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("建议")), 1, 0);
    cg->addWidget(suggestionEdit_, 1, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("解释")), 2, 0);
    cg->addWidget(explainLabel_, 2, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("来源")), 3, 0);
    cg->addWidget(sourceLabel_, 3, 1);
    QWidget* btnRow = new QWidget;
    QHBoxLayout* bl = new QHBoxLayout(btnRow);
    bl->addWidget(acceptBtn_);
    bl->addWidget(ignoreBtn_);
    bl->addWidget(addDictBtn_);
    bl->addStretch(1);
    cg->addWidget(btnRow, 4, 0, 1, 2);
    connect(acceptBtn_, &QPushButton::clicked, this, &MainWindow::onAccept);
    connect(ignoreBtn_, &QPushButton::clicked, this, &MainWindow::onIgnore);
    connect(addDictBtn_, &QPushButton::clicked, this, &MainWindow::onAddToDict);

    QWidget* leftCol = new QWidget;
    QVBoxLayout* lv = new QVBoxLayout(leftCol);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->addWidget(previewEdit_, 3);
    lv->addWidget(card, 1);

    // (3) 可筛选问题列表
    QWidget* rightCol = new QWidget;
    QVBoxLayout* rv = new QVBoxLayout(rightCol);
    rv->setContentsMargins(0, 0, 0, 0);
    QWidget* filterRow = new QWidget;
    QHBoxLayout* fl = new QHBoxLayout(filterRow);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->addWidget(new QLabel(QString::fromUtf8("级别")));
    sevFilter_ = new QComboBox;
    sevFilter_->addItem(QString::fromUtf8("全部"), "all");
    sevFilter_->addItem(QString::fromUtf8("错误"), "error");
    sevFilter_->addItem(QString::fromUtf8("警告"), "warning");
    sevFilter_->addItem(QString::fromUtf8("建议"), "suggestion");
    fl->addWidget(sevFilter_);
    fl->addWidget(new QLabel(QString::fromUtf8("类别")));
    catFilter_ = new QComboBox;
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    fl->addWidget(catFilter_);
    fl->addStretch(1);
    rv->addWidget(filterRow);
    issueTree_ = new QTreeWidget;
    issueTree_->setHeaderLabels(QStringList()
        << QString::fromUtf8("级别") << QString::fromUtf8("类别")
        << QString::fromUtf8("原文") << QString::fromUtf8("建议"));
    issueTree_->setRootIsDecorated(false);
    issueTree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    issueTree_->setSelectionMode(QAbstractItemView::SingleSelection);
    issueTree_->header()->setStretchLastSection(true);
    rv->addWidget(issueTree_, 1);
    connect(issueTree_, &QTreeWidget::itemSelectionChanged,
            this, &MainWindow::onIssueSelectionChanged);
    connect(sevFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onFilterChanged);
    connect(catFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onFilterChanged);

    root->addWidget(leftCol);
    root->addWidget(rightCol);
    root->setStretchFactor(0, 3);
    root->setStretchFactor(1, 2);
    setCentralWidget(root);

    // ---- (5) 状态栏 ----
    progressBar_ = new QProgressBar;
    progressBar_->setMaximumWidth(160);
    progressBar_->setValue(0);
    statusArch_ = new QLabel;
    statusMode_ = new QLabel(QString::fromUtf8("模式：-"));
    statusModel_ = new QLabel;
    statusElapsed_ = new QLabel;
    statusBar()->addPermanentWidget(progressBar_);
    statusBar()->addPermanentWidget(statusArch_);
    statusBar()->addPermanentWidget(statusMode_);
    statusBar()->addPermanentWidget(statusModel_);
    statusBar()->addPermanentWidget(statusElapsed_);
}

void MainWindow::onOpen() {
    const QString file = QFileDialog::getOpenFileName(
        this, QString::fromUtf8("打开文档"), QString(),
        QString::fromUtf8("文档 (*.docx *.txt);;DOCX (*.docx);;文本 (*.txt);;所有文件 (*)"));
    if (file.isEmpty()) return;
    filePath_ = file;
    // 打开新文件：清空既有结果。
    blocks_.clear();
    issues_.clear();
    decisions_.clear();
    blockTextStartU16_.clear();
    blockIndexById_.clear();
    currentIndex_ = -1;
    previewEdit_->clear();
    issueTree_->clear();
    catFilter_->clear();
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    clearCard();
    statusMode_->setText(QString::fromUtf8("已打开：%1").arg(QFileInfo(file).fileName()));
    statusBar()->showMessage(QString::fromUtf8("已打开，点击“快速校审”开始"), 4000);
}

void MainWindow::onQuickReview() {
    if (filePath_.isEmpty()) {
        statusBar()->showMessage(QString::fromUtf8("请先打开文档"), 3000);
        return;
    }
    lastFullMode_ = false;
    setBusy(true);
    service_.startReview(filePath_, false);
}

void MainWindow::onCancel() {
    if (!service_.isRunning()) return;
    service_.cancel();
    statusBar()->showMessage(QString::fromUtf8("正在取消…"), 2000);
}

void MainWindow::onExportReport() {
    statusBar()->showMessage(
        QString::fromUtf8("报告导出将在 T6 实现（当前 T5 仅交互审阅）"), 4000);
}

void MainWindow::onExportCopy() {
    statusBar()->showMessage(
        QString::fromUtf8("DOCX 安全副本写回将在 T6 实现（当前 T5 仅交互审阅）"), 4000);
}

void MainWindow::setBusy(bool busy) {
    actOpen_->setEnabled(!busy);
    actQuick_->setEnabled(!busy);
    actExportReport_->setEnabled(!busy);
    actExportCopy_->setEnabled(!busy);
    actCancel_->setEnabled(busy);
    if (busy) {
        progressBar_->setValue(0);
    }
}

QString MainWindow::roleLabel(const std::string& role) {
    if (role == "body") return QString::fromUtf8("段落");
    if (role == "title") return QString::fromUtf8("标题");
    if (role == "table") return QString::fromUtf8("表格");
    if (role == "header") return QString::fromUtf8("页眉");
    if (role == "footer") return QString::fromUtf8("页脚");
    return QString::fromStdString(role);
}

void MainWindow::populatePreview(const std::vector<TextBlock>& blocks) {
    blockTextStartU16_.clear();
    blockIndexById_.clear();
    QString doc;
    int off = 0;
    for (size_t i = 0; i < blocks.size(); ++i) {
        const TextBlock& b = blocks[i];
        const QString header = QString("[%1] (id=%2)\n")
            .arg(roleLabel(b.role))
            .arg(QString::fromStdString(b.id));
        blockIndexById_[b.id] = static_cast<int>(i);
        blockTextStartU16_.push_back(off + header.size());
        doc += header;
        off += header.size();
        const QString txt = QString::fromStdString(b.textUtf8);
        doc += txt;
        off += txt.size();
        doc += "\n";
        off += 1;
    }
    previewEdit_->setPlainText(doc);
}

void MainWindow::populateIssues(const std::vector<Issue>& issues) {
    issueTree_->clear();
    QSet<QString> cats;
    for (const auto& iss : issues) cats.insert(QString::fromStdString(iss.category));
    catFilter_->clear();
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    const QStringList sorted = cats.values();
    for (const QString& c : sorted)
        catFilter_->addItem(c, c);

    for (size_t i = 0; i < issues.size(); ++i) {
        const Issue& iss = issues[i];
        auto* item = new QTreeWidgetItem(issueTree_);
        item->setText(0, severityLabel(iss.severity));
        item->setText(1, QString::fromStdString(iss.category));
        item->setText(2, QString::fromStdString(iss.original));
        item->setText(3, QString::fromStdString(iss.suggestion));
        item->setData(0, Qt::UserRole, static_cast<int>(i));
        item->setData(0, Qt::UserRole + 1, QString::fromStdString(iss.severity));
        item->setData(0, Qt::UserRole + 2, QString::fromStdString(iss.category));
    }
    applyFilters();
}

void MainWindow::applyFilters() {
    const QString sev = sevFilter_->currentData().toString();
    const QString cat = catFilter_->currentData().toString();
    const int n = issueTree_->topLevelItemCount();
    for (int i = 0; i < n; ++i) {
        QTreeWidgetItem* it = issueTree_->topLevelItem(i);
        const QString isev = it->data(0, Qt::UserRole + 1).toString();
        const QString icat = it->data(0, Qt::UserRole + 2).toString();
        const bool ok = (sev == "all" || sev == isev) &&
                        (cat == "all" || cat == icat);
        it->setHidden(!ok);
    }
}

void MainWindow::onFilterChanged() { applyFilters(); }

int MainWindow::currentIndex() const {
    QList<QTreeWidgetItem*> sel = issueTree_->selectedItems();
    if (sel.isEmpty()) return -1;
    return sel.first()->data(0, Qt::UserRole).toInt();
}

void MainWindow::onIssueSelectionChanged() {
    const int idx = currentIndex();
    if (idx < 0 || idx >= static_cast<int>(issues_.size())) {
        clearCard();
        return;
    }
    currentIndex_ = idx;
    showIssueCard(issues_[idx]);
    highlightIssue(idx);
}

void MainWindow::showIssueCard(const Issue& iss) {
    originalEdit_->setText(QString::fromStdString(iss.original));
    suggestionEdit_->setText(QString::fromStdString(iss.suggestion));
    explainLabel_->setText(QString::fromStdString(iss.explanation));
    const QString src = QString("%1 / %2 · v%3")
        .arg(QString::fromStdString(iss.sourceKind),
             QString::fromStdString(iss.sourceId),
             QString::fromStdString(iss.sourceVersion));
    sourceLabel_->setText(src);
    acceptBtn_->setEnabled(true);
    ignoreBtn_->setEnabled(true);
    addDictBtn_->setEnabled(true);
}

void MainWindow::clearCard() {
    originalEdit_->clear();
    suggestionEdit_->clear();
    explainLabel_->clear();
    sourceLabel_->clear();
    acceptBtn_->setEnabled(false);
    ignoreBtn_->setEnabled(false);
    addDictBtn_->setEnabled(false);
}

void MainWindow::highlightIssue(int issueIndex) {
    if (issueIndex < 0 || issueIndex >= static_cast<int>(issues_.size())) return;
    const Issue& iss = issues_[issueIndex];
    auto it = blockIndexById_.find(iss.anchor.blockId);
    if (it == blockIndexById_.end()) return;
    const int bi = it->second;
    const std::string& btxt = blocks_[bi].textUtf8;
    const int base = blockTextStartU16_[bi];
    const int startU16 = base + cpToU16(btxt, iss.anchor.span.startCp);
    const int endU16 = base + cpToU16(btxt, iss.anchor.span.endCp);

    // 清除既有高亮，标记当前问题。
    QList<QTextEdit::ExtraSelection> extra;
    QTextEdit::ExtraSelection sel;
    sel.cursor = QTextCursor(previewEdit_->document());
    sel.cursor.setPosition(startU16);
    sel.cursor.setPosition(endU16, QTextCursor::KeepAnchor);
    sel.format.setBackground(QBrush(QColor(255, 235, 120)));
    extra.append(sel);
    previewEdit_->setExtraSelections(extra);

    QTextCursor cur(previewEdit_->document());
    cur.setPosition(startU16);
    previewEdit_->setTextCursor(cur);
    previewEdit_->ensureCursorVisible();
}

void MainWindow::recordDecision(const Issue& iss, ReviewDecision::Action action) {
    for (auto& d : decisions_) {
        if (d.issueId == iss.id) {
            d.action = action;
            return;
        }
    }
    ReviewDecision d;
    d.issueId = iss.id;
    d.action = action;
    decisions_.push_back(d);
}

void MainWindow::onAccept() {
    const int idx = currentIndex();
    if (idx < 0) return;
    recordDecision(issues_[idx], ReviewDecision::Action::Accepted);
    statusBar()->showMessage(QString::fromUtf8("已接受该建议"), 2500);
}

void MainWindow::onIgnore() {
    const int idx = currentIndex();
    if (idx < 0) return;
    recordDecision(issues_[idx], ReviewDecision::Action::Ignored);
    statusBar()->showMessage(QString::fromUtf8("已忽略该问题"), 2500);
}

void MainWindow::onAddToDict() {
    const int idx = currentIndex();
    if (idx < 0) return;
    const QString term = QString::fromStdString(issues_[idx].original).trimmed();
    if (term.isEmpty()) {
        statusBar()->showMessage(QString::fromUtf8("无可加入词典的原文"), 3000);
        return;
    }
    const bool ok = service_.addToUserDict(term);
    recordDecision(issues_[idx], ReviewDecision::Action::AddedToDict);
    if (ok)
        statusBar()->showMessage(
            QString::fromUtf8("已加入用户词典：%1（%2）").arg(term,
                service_.userDictPath()), 4000);
    else
        statusBar()->showMessage(QString::fromUtf8("加入词典失败"), 3000);
}

void MainWindow::onProgress(int percent, const QString& stage) {
    progressBar_->setValue(percent);
    statusBar()->showMessage(
        QString::fromUtf8("%1（%2%）").arg(stage).arg(percent), 0);
}

void MainWindow::onReviewFinished(const ReviewResult& result) {
    setBusy(false);
    blocks_ = result.blocks;
    issues_ = result.issues;
    decisions_.clear();
    populatePreview(blocks_);
    populateIssues(issues_);
    clearCard();
    currentIndex_ = -1;
    statusMode_->setText(QString::fromUtf8("模式：%1 · %2")
        .arg(lastFullMode_ ? QString::fromUtf8("全面") : QString::fromUtf8("快速"),
             QString::fromStdString(result.kind)));
    statusElapsed_->setText(QString::fromUtf8("耗时：%1 ms · 问题 %2").arg(result.elapsedMs)
        .arg(static_cast<qulonglong>(issues_.size())));
    progressBar_->setValue(100);
    statusBar()->showMessage(QString::fromUtf8("校审完成"), 3000);
    if (!result.warnings.empty()) {
        QStringList warns;
        for (const auto& s : result.warnings) warns << QString::fromStdString(s);
        QMessageBox::information(this, QString::fromUtf8("校审告警"),
            QString::fromUtf8("以下告警不影响结果：\n") + warns.join(QStringLiteral("\n")));
    }
}

void MainWindow::onReviewFailed(const QString& error) {
    setBusy(false);
    progressBar_->setValue(0);
    statusBar()->showMessage(QString::fromUtf8("校审失败"), 3000);
    QMessageBox::critical(this, QString::fromUtf8("校审失败"), error);
}

void MainWindow::onReviewCancelled() {
    setBusy(false);
    progressBar_->setValue(0);
    statusBar()->showMessage(QString::fromUtf8("已取消校审"), 3000);
}

}  // namespace proofreader
