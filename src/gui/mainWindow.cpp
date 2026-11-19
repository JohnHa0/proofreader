// 五区审阅工作区实现（implement.md §P3.1 / T5）。
// 完全离线；校审经 ReviewService 工作线程，本文件只在主线程更新 UI，不触碰 worker。
#include "gui/mainWindow.h"

#include "common/unicode.h"
#include "export/reportJson.h"
#include "export/reportHtml.h"
#include "version.h"
#include <QDateTime>
#include <QSaveFile>
#include <QKeySequence>
#include <QSignalBlocker>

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
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>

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

    updateActions();
    setAcceptDrops(true);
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
    actOpen_->setShortcut(QKeySequence::Open);
    actQuick_ = bar->addAction(QString::fromUtf8("快速校审"));
    actQuick_->setShortcut(QKeySequence(Qt::Key_F5));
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
    previewEdit_->setLineWrapMode(QPlainTextEdit::WidgetWidth);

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
    stateFilter_ = new QComboBox;
    stateFilter_->addItem("全部状态", "all");
    stateFilter_->addItem("待处理", "pending");
    stateFilter_->addItem("已接受", "accepted");
    stateFilter_->addItem("已忽略", "ignored");
    stateFilter_->addItem("已加入词典", "added_to_dict");
    rv->addWidget(stateFilter_);
    searchEdit_ = new QLineEdit;
    searchEdit_->setPlaceholderText("搜索原文、建议或解释");
    searchEdit_->setClearButtonEnabled(true);
    rv->addWidget(searchEdit_);
    noticeLabel_ = new QLabel;
    noticeLabel_->setWordWrap(true);
    noticeLabel_->setTextFormat(Qt::PlainText);
    rv->addWidget(noticeLabel_);
    connect(stateFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onFilterChanged);
    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::onFilterChanged);
    issueTree_ = new QTreeWidget;
    issueTree_->setHeaderLabels(QStringList()
        << QString::fromUtf8("级别") << QString::fromUtf8("类别")
        << QString::fromUtf8("原文") << QString::fromUtf8("建议") << "状态");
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
    openDocument(file);
}

bool MainWindow::openDocument(const QString& file) {
    if (busy_ || !QFileInfo(file).isFile()) return false;
    filePath_ = QFileInfo(file).absoluteFilePath();
    setWindowTitle(QFileInfo(file).fileName() + " — 公文校审工作台");
    hasResult_ = false;
    result_ = {};
    noticeLabel_->clear();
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
    statusBar()->showMessage(QString::fromUtf8("已打开，点击“快速校审”或按 F5 开始"), 4000);
    updateActions();
    return true;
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

exporter::ReportMeta MainWindow::reportMeta() const {
    exporter::ReportMeta meta;
    meta.sourcePath = result_.file;
    meta.fileSha256 = result_.sourceSha256;
    meta.kind = result_.kind;
    meta.runMode = "rules";
    meta.rulesPackVersion = result_.rulesPackVersion;
    meta.softwareVersion = PROOFREADER_VERSION;
    meta.platformArch = QSysInfo::currentCpuArchitecture().toStdString();
    meta.generatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    meta.checkScope = "正文/标题/表格文本（按各规则范围检查）";
    meta.uncheckedStructures = exporter::collectUncheckedStructures(result_.snapshot);
    meta.warnings = result_.warnings;
    for (const auto& d : decisions_)
        meta.reviewStates[d.issueId] = d.action == ReviewDecision::Action::Accepted ? "accepted" :
            d.action == ReviewDecision::Action::Ignored ? "ignored" : "added_to_dict";
    return meta;
}

bool MainWindow::exportReport(const QString& path, QString& error) const {
    if (!hasResult_ || busy_) { error = "请先完成校审"; return false; }
    if (QFileInfo(path).canonicalFilePath() == QFileInfo(filePath_).canonicalFilePath()) {
        error = "报告路径不能与源文档相同"; return false;
    }
    const auto meta = reportMeta();
    const auto text = path.endsWith(".json", Qt::CaseInsensitive)
        ? exporter::renderJsonReport(meta, result_.snapshot, issues_)
        : exporter::renderHtmlReport(meta, result_.snapshot, issues_);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(text.data(), text.size()) != static_cast<qint64>(text.size()) || !file.commit()) {
        error = file.errorString(); return false;
    }
    return true;
}

exporter::WriteResult MainWindow::exportCopy(const QString& path) const {
    exporter::WriteResult failure;
    if (!hasResult_ || busy_ || result_.kind != "docx") {
        failure.error = "请先完成 DOCX 校审"; return failure;
    }
    if (exporter::fileSha256Hex(result_.file) != result_.sourceSha256) {
        failure.error = "源文档已变化，请重新校审后再导出副本"; return failure;
    }
    std::vector<exporter::ApplyDecision> accepted;
    for (const auto& i : issues_)
        for (const auto& d : decisions_)
            if (d.issueId == i.id && d.action == ReviewDecision::Action::Accepted &&
                exporter::isApplySupported(result_.snapshot, i)) accepted.push_back({i, true});
    if (accepted.empty()) { failure.error = "请先接受可自动应用的建议"; return failure; }
    return exporter::DocxCopyWriter::writeCopy(result_.file, path.toStdString(), accepted, result_.snapshot, {});
}

void MainWindow::onExportReport() {
    QString filter = "HTML 报告 (*.html)";
    QString path = QFileDialog::getSaveFileName(this, "导出报告", filePath_ + ".report.html",
        "HTML 报告 (*.html);;JSON 报告 (*.json)", &filter);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += filter.startsWith("JSON") ? ".json" : ".html";
    QString error;
    if (!exportReport(path, error)) QMessageBox::warning(this, "导出失败", error);
    else statusBar()->showMessage("报告已导出：" + path, 5000);
}

void MainWindow::onExportCopy() {
    QString path = QFileDialog::getSaveFileName(this, "导出修订副本",
        QFileInfo(filePath_).absolutePath() + "/" + QFileInfo(filePath_).completeBaseName() + "_校订.docx",
        "Word 文档 (*.docx)", nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) return;
    if (!path.endsWith(".docx", Qt::CaseInsensitive)) path += ".docx";
    const auto r = exportCopy(path);
    if (!r.ok) QMessageBox::warning(this, "导出失败", QString::fromStdString(r.error));
    else QMessageBox::information(this, "副本已导出", QString("已应用 %1 处，跳过 %2 处。\n%3").arg(r.applied).arg(r.skipped).arg(path));
}

void MainWindow::updateActions() {
    actOpen_->setEnabled(!busy_);
    actQuick_->setEnabled(!busy_ && !filePath_.isEmpty());
    actExportReport_->setEnabled(!busy_ && hasResult_);
    bool canCopy = false;
    if (hasResult_ && result_.kind == "docx")
        for (const auto& d : decisions_)
            if (d.action == ReviewDecision::Action::Accepted)
                for (const auto& i : issues_)
                    if (i.id == d.issueId && exporter::isApplySupported(result_.snapshot, i)) canCopy = true;
    actExportCopy_->setEnabled(!busy_ && canCopy);
    actCancel_->setEnabled(busy_);
    if (busy_) clearCard();
}

void MainWindow::setBusy(bool busy) {
    busy_ = busy;
    updateActions();
    if (busy) progressBar_->setValue(0);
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
    QSignalBlocker catSignals(catFilter_);
    issueTree_->setUpdatesEnabled(false);
    issueTree_->clear();
    QSet<QString> cats;
    for (const auto& iss : issues) cats.insert(QString::fromStdString(iss.category));
    catFilter_->clear();
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    const QStringList sorted = cats.values();
    for (const QString& c : sorted)
        catFilter_->addItem(c, c);

    int errCnt = 0, warnCnt = 0, sugCnt = 0;
    for (size_t i = 0; i < issues.size(); ++i) {
        const Issue& iss = issues[i];
        auto* item = new QTreeWidgetItem(issueTree_);
        item->setText(0, severityLabel(iss.severity));
        item->setText(1, QString::fromStdString(iss.category));
        item->setText(2, QString::fromStdString(iss.original));
        item->setText(3, QString::fromStdString(iss.suggestion));
        item->setText(4, "待处理");
        item->setData(0, Qt::UserRole, static_cast<int>(i));
        item->setData(0, Qt::UserRole + 1, QString::fromStdString(iss.severity));
        item->setData(0, Qt::UserRole + 2, QString::fromStdString(iss.category));
        // 颜色标注
        QColor rowColor;
        if (iss.severity == "error") { rowColor = QColor(255, 240, 240); ++errCnt; }
        else if (iss.severity == "warning") { rowColor = QColor(255, 253, 230); ++warnCnt; }
        else { rowColor = QColor(240, 247, 255); ++sugCnt; }
        for (int col = 0; col < 5; ++col)
            item->setBackground(col, QBrush(rowColor));
    }
    issueTree_->setUpdatesEnabled(true);
    // 更新统计摘要
    if (issues.empty()) {
        noticeLabel_->setText(QString::fromUtf8("未发现问题"));
    } else {
        noticeLabel_->setText(QString::fromUtf8("共 %1 条问题：错误 %2 / 警告 %3 / 建议 %4")
            .arg(issues.size()).arg(errCnt).arg(warnCnt).arg(sugCnt));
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
        const int idx = it->data(0, Qt::UserRole).toInt();
        const auto& issue = issues_[idx];
        QString state = "pending";
        for (const auto& d : decisions_) if (d.issueId == issue.id)
            state = d.action == ReviewDecision::Action::Accepted ? "accepted" :
                d.action == ReviewDecision::Action::Ignored ? "ignored" : "added_to_dict";
        const auto query = searchEdit_->text().trimmed();
        const QString hay = QString::fromStdString(issue.original + " " + issue.suggestion + " " + issue.explanation);
        const bool ok = (sev == "all" || sev == isev) && (cat == "all" || cat == icat) &&
            (stateFilter_->currentData() == "all" || stateFilter_->currentData() == state) &&
            (query.isEmpty() || hay.contains(query, Qt::CaseInsensitive));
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
    const bool supported = exporter::isApplySupported(result_.snapshot, iss);
    acceptBtn_->setText(supported ? "接受并用于副本" : "标记已接受（人工修改）");
    acceptBtn_->setEnabled(!busy_);
    ignoreBtn_->setEnabled(!busy_);
    addDictBtn_->setEnabled(!busy_ && iss.sourceId == "SPELL.ENGLISH");
    addDictBtn_->setToolTip("用户词典用于英文拼写白名单，下次校审生效");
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
    bool found = false;
    for (auto& d : decisions_) if (d.issueId == iss.id) { d.action = action; found = true; break; }
    if (!found) decisions_.push_back({iss.id, action});
    const QString label = action == ReviewDecision::Action::Accepted ? "已接受" :
        action == ReviewDecision::Action::Ignored ? "已忽略" : "已加入词典";
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (issues_[item->data(0, Qt::UserRole).toInt()].id == iss.id) item->setText(4, label);
    }
    applyFilters();
    updateActions();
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
    if (ok) recordDecision(issues_[idx], ReviewDecision::Action::AddedToDict);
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
    result_ = result;
    hasResult_ = true;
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
    noticeLabel_->clear();
    updateActions();
    if (!result.warnings.empty()) {
        QStringList warns;
        for (const auto& s : result.warnings) warns << QString::fromStdString(s);
        noticeLabel_->setText(warns.join("\n"));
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

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        const QList<QUrl> urls = event->mimeData()->urls();
        for (const QUrl& url : urls) {
            if (url.isLocalFile()) {
                const QString path = url.toLocalFile();
                if (path.endsWith(QString::fromUtf8(".docx"), Qt::CaseInsensitive) ||
                    path.endsWith(QString::fromUtf8(".txt"), Qt::CaseInsensitive)) {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    if (event->mimeData()->hasUrls()) {
        const QList<QUrl> urls = event->mimeData()->urls();
        for (const QUrl& url : urls) {
            if (url.isLocalFile()) {
                const QString path = url.toLocalFile();
                if (path.endsWith(QString::fromUtf8(".docx"), Qt::CaseInsensitive) ||
                    path.endsWith(QString::fromUtf8(".txt"), Qt::CaseInsensitive)) {
                    if (openDocument(path)) {
                        event->acceptProposedAction();
                    }
                    return;
                }
            }
        }
    }
}

}  // namespace proofreader
