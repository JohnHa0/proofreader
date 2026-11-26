// 五区审阅工作区实现（implement.md §P3.1 / T5 / v0.4.0 增强版）。
// 完全离线；校审经 ReviewService 工作线程，本文件只在主线程更新 UI，不触碰 worker。
#include "gui/mainWindow.h"
#include "gui/batchReviewDialog.h"
#include "gui/modelConfigDialog.h"
#include "gui/ruleSettingsDialog.h"
#include "gui/termDictDialog.h"

#include "common/config.h"
#include "common/unicode.h"
#include "document/documentReader.h"
#include "export/reportJson.h"
#include "export/reportHtml.h"
#include "inference/cscBackend.h"
#include "version.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QStringList>
#include <QSysInfo>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QToolBar>
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace proofreader {

namespace {
QString severityLabel(const std::string& s) {
    if (s == "error") return QString::fromUtf8("错误");
    if (s == "warning") return QString::fromUtf8("警告");
    if (s == "suggestion") return QString::fromUtf8("建议");
    return QString::fromStdString(s);
}

int cpToU16(const std::string& utf8, uint32_t cp) {
    return static_cast<int>(
        QString::fromStdString(unicode::sliceCp(utf8, 0, cp)).size());
}

QString appWindowTitle(const QString& docName = QString()) {
    const QString base = QString::fromUtf8("%1 v%2")
        .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
             QString::fromUtf8(PROOFREADER_VERSION));
    if (docName.isEmpty()) return base;
    return docName + QString::fromUtf8(" — ") + base;
}
}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(appWindowTitle());
    service_.setUserDictPath(QString());
    service_.setUserTermDictPath(QString());
    service_.setUserRulesOverridePath(QString());
    service_.setUserRulesPackPath(QString());
    service_.setUserModelConfigPath(QString());
    buildUi();
    buildMenus();

    connect(&service_, &ReviewService::progress, this, &MainWindow::onProgress);
    connect(&service_, &ReviewService::reviewFinished, this,
            &MainWindow::onReviewFinished);
    connect(&service_, &ReviewService::reviewFailed, this, &MainWindow::onReviewFailed);
    connect(&service_, &ReviewService::reviewCancelled, this, &MainWindow::onReviewCancelled);

    renderWelcomeGuide();
    updateModelStatus();
    updateActions();
    setAcceptDrops(true);
    resize(1340, 840);
    statusArch_->setText(QString::fromUtf8("架构：%1").arg(
        QSysInfo::currentCpuArchitecture()));
    statusElapsed_->setText(QString::fromUtf8("耗时：-"));
}

QString MainWindow::categoryLabel(const std::string& cat) {
    if (cat == "punctuation") return QString::fromUtf8("标点符号");
    if (cat == "word") return QString::fromUtf8("重复字词");
    if (cat == "typo") return QString::fromUtf8("错字漏字");
    if (cat == "format") return QString::fromUtf8("空白格式");
    if (cat == "date") return QString::fromUtf8("日期表达");
    if (cat == "structure") return QString::fromUtf8("标题结构");
    if (cat == "terminology") return QString::fromUtf8("专名词典");
    if (cat == "spell") return QString::fromUtf8("英文拼写");
    if (cat == "consistency") return QString::fromUtf8("全文一致");
    return QString::fromStdString(cat);
}

bool MainWindow::isLiteralReplacementSuggestion(const Issue& iss) {
    if (iss.suggestion.empty()) return false;
    if (iss.safeToOfferApply) return true;
    if (iss.sourceId == "HEAD.NUMBERING") return true;
    if (iss.sourceId == "SPELL.ENGLISH") {
        return iss.suggestion != "请人工核对拼写";
    }
    if (iss.sourceId == "FORMAT.SPACE_WIDTH") {
        return iss.suggestion == " " || iss.suggestion == "，" ||
               iss.suggestion == "；" || iss.suggestion == "：" ||
               iss.suggestion == "！" || iss.suggestion == "？" ||
               iss.suggestion == "。" || iss.suggestion == "（" ||
               iss.suggestion == "）";
    }
    return false;
}

void MainWindow::buildUi() {
    // 专业现代政企办公风格 QSS
    setStyleSheet(QString::fromUtf8(
        "QMainWindow { background: #F4F6FA; }"
        "QMenuBar { background: #FFFFFF; border-bottom: 1px solid #E2E8F0; padding: 2px 6px; color: #1E293B; }"
        "QMenuBar::item { padding: 4px 10px; border-radius: 4px; }"
        "QMenuBar::item:selected { background: #EEF2FF; color: #1D4ED8; }"
        "QMenu { background: #FFFFFF; border: 1px solid #CBD5E1; padding: 4px; }"
        "QMenu::item { padding: 6px 24px 6px 14px; border-radius: 4px; color: #1E293B; }"
        "QMenu::item:selected { background: #EFF6FF; color: #1D4ED8; }"
        "QMenu::item:disabled { color: #94A3B8; }"
        "QToolBar { background: #FFFFFF; border-bottom: 1px solid #DCE3EC; spacing: 6px; padding: 5px 10px; }"
        "QToolButton { padding: 5px 10px; border-radius: 5px; color: #1E293B; font-weight: 500; }"
        "QToolButton:hover { background: #EEF2F6; }"
        "QToolButton:disabled { color: #94A3B8; }"
        "QGroupBox { background: #FFFFFF; border: 1px solid #DCE3EC; border-radius: 8px; "
        "  margin-top: 10px; padding-top: 10px; font-weight: 600; color: #1F2937; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 5px; }"
        "QTextEdit { background: #FFFFFF; border: 1px solid #DCE3EC; border-radius: 8px; "
        "  padding: 14px 18px; selection-background-color: #BFDBFE; color: #1E293B; }"
        "QTreeWidget { background: #FFFFFF; border: 1px solid #DCE3EC; border-radius: 8px; "
        "  alternate-background-color: #F8FAFC; }"
        "QTreeWidget::item { padding: 5px 3px; }"
        "QTreeWidget::item:selected { background: #DBEAFE; color: #1E3A8A; }"
        "QHeaderView::section { background: #F1F5F9; border: none; border-bottom: 1px solid #DCE3EC; "
        "  padding: 6px; font-weight: 600; color: #334155; }"
        "QLineEdit, QComboBox { background: #FFFFFF; border: 1px solid #CFD8E3; border-radius: 5px; "
        "  padding: 4px 8px; min-height: 22px; }"
        "QLineEdit:focus, QComboBox:focus { border-color: #2563EB; }"
        "QPushButton { background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 5px; "
        "  padding: 5px 12px; color: #1E293B; }"
        "QPushButton:hover { background: #F1F5F9; border-color: #94A3B8; }"
        "QPushButton:disabled { color: #94A3B8; background: #F8FAFC; border-color: #E2E8F0; }"
        "QPushButton#primaryBtn { background: #2563EB; color: #FFFFFF; border-color: #1D4ED8; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background: #1D4ED8; }"
        "QPushButton#primaryBtn:disabled { background: #93C5FD; border-color: #93C5FD; color: #FFFFFF; }"
        "QPushButton#successBtn { background: #059669; color: #FFFFFF; border-color: #047857; font-weight: 600; }"
        "QPushButton#successBtn:hover { background: #047857; }"
        "QPushButton#successBtn:disabled { background: #A7F3D0; border-color: #A7F3D0; color: #FFFFFF; }"
        "QStatusBar { background: #FFFFFF; border-top: 1px solid #DCE3EC; color: #475569; }"
        "QProgressBar { border: 1px solid #CBD5E1; border-radius: 4px; text-align: center; background: #F1F5F9; height: 14px; }"
        "QProgressBar::chunk { background: #2563EB; border-radius: 3px; }"));

    // ---- (1) 工具栏 ----
    QToolBar* bar = addToolBar(QString::fromUtf8("主工具栏"));
    bar->setMovable(false);
    actOpen_ = bar->addAction(QString::fromUtf8("打开文档…"));
    actOpen_->setShortcut(QKeySequence::Open);
    actOpen_->setToolTip(QString::fromUtf8("打开本地 .docx 或 .txt 文档（Ctrl+O，亦支持直接拖拽文件到窗口）"));
    bar->addWidget(new QLabel(QString::fromUtf8(" 文种：")));
    docTypeCombo_ = new QComboBox;
    docTypeCombo_->addItem(QString::fromUtf8("通用 (自动)"), "all");
    docTypeCombo_->addItem(QString::fromUtf8("通知"), "notice");
    docTypeCombo_->addItem(QString::fromUtf8("请示"), "request");
    docTypeCombo_->addItem(QString::fromUtf8("报告"), "report");
    docTypeCombo_->addItem(QString::fromUtf8("函"), "letter");
    docTypeCombo_->setToolTip(QString::fromUtf8("选择公文文种以启用对应格式要素检查（R08）"));
    bar->addWidget(docTypeCombo_);

    actQuick_ = bar->addAction(QString::fromUtf8("快速校审 (F5)"));
    actQuick_->setShortcut(QKeySequence(Qt::Key_F5));
    actQuick_->setToolTip(QString::fromUtf8("执行本地 13 类公文规则、错字漏字、专名与一致性智能检查（F5）"));
    actFull_ = bar->addAction(QString::fromUtf8("全面校审"));
    actFull_->setShortcut(QKeySequence(Qt::SHIFT + Qt::Key_F5));
    actFull_->setEnabled(false);
    actFull_->setToolTip(QString::fromUtf8("模型未安装（当前为规则模式）"));
    actCancel_ = bar->addAction(QString::fromUtf8("取消"));
    actCancel_->setShortcut(QKeySequence(Qt::Key_Escape));
    actCancel_->setEnabled(false);
    bar->addSeparator();
    actExportReport_ = bar->addAction(QString::fromUtf8("导出报告"));
    actExportReport_->setShortcut(QKeySequence::Save);
    actExportReport_->setToolTip(QString::fromUtf8("导出离线 HTML 或 JSON 审阅报告（Ctrl+S）"));
    actExportCopy_ = bar->addAction(QString::fromUtf8("导出修订副本"));
    actExportCopy_->setShortcut(QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_S));
    actExportCopy_->setToolTip(QString::fromUtf8("将已接受的修改写入全新 DOCX 副本，绝不改动原文件（Ctrl+Shift+S）"));
    bar->addSeparator();
    actTermDict_ = bar->addAction(QString::fromUtf8("专名词典…"));
    actTermDict_->setToolTip(QString::fromUtf8("管理自定义机构名、简称/历史旧称映射及保护词"));
    actRuleSettings_ = bar->addAction(QString::fromUtf8("规则管理…"));
    actRuleSettings_->setToolTip(QString::fromUtf8("查看、导入更新规则包，启停规则或调整严重度"));
    actModelConfig_ = bar->addAction(QString::fromUtf8("模型配置…"));
    actModelConfig_->setToolTip(QString::fromUtf8("安装、校验离线中文纠错（CSC）模型包以启用全面校审"));
    actBatchReview_ = bar->addAction(QString::fromUtf8("批量校审…"));
    actBatchReview_->setShortcut(QKeySequence(Qt::CTRL + Qt::Key_B));
    actBatchReview_->setToolTip(QString::fromUtf8("扫描文件夹或多文档进行批量校审并导出汇总报告（Ctrl+B）"));

    connect(actOpen_, &QAction::triggered, this, &MainWindow::onOpen);
    connect(actQuick_, &QAction::triggered, this, &MainWindow::onQuickReview);
    connect(actFull_, &QAction::triggered, this, &MainWindow::onFullReview);
    connect(actCancel_, &QAction::triggered, this, &MainWindow::onCancel);
    connect(actExportReport_, &QAction::triggered, this, &MainWindow::onExportReport);
    connect(actExportCopy_, &QAction::triggered, this, &MainWindow::onExportCopy);
    connect(actTermDict_, &QAction::triggered, this, &MainWindow::onOpenTermDict);
    connect(actRuleSettings_, &QAction::triggered, this, &MainWindow::onOpenRuleSettings);
    connect(actModelConfig_, &QAction::triggered, this, &MainWindow::onOpenModelConfig);
    connect(actBatchReview_, &QAction::triggered, this, &MainWindow::onOpenBatchReview);

    // ---- 中央：左(预览+卡片) / 右(问题列表) ----
    QSplitter* root = new QSplitter(Qt::Horizontal, this);
    root->setContentsMargins(10, 8, 10, 8);
    root->setHandleWidth(8);

    // (2) 实时修改预览 + 阅读辅助条
    QWidget* previewToolbar = new QWidget;
    QHBoxLayout* ptLay = new QHBoxLayout(previewToolbar);
    ptLay->setContentsMargins(2, 0, 2, 0);
    ptLay->setSpacing(10);
    previewRevisedChk_ = new QCheckBox(QString::fromUtf8("实时显示修改后结果"));
    previewRevisedChk_->setChecked(true);
    previewRevisedChk_->setStyleSheet(QString::fromUtf8("font-weight: 600; color: #0F766E;"));
    previewRevisedChk_->setToolTip(QString::fromUtf8(
        "开启后，已接受的修改建议将在下方预览窗中实时替换为修改后正文（绿色底纹标注）；取消勾选可随时对照原稿"));
    showBlockTagsChk_ = new QCheckBox(QString::fromUtf8("显示段落/ID 标记"));
    showBlockTagsChk_->setChecked(false);
    showBlockTagsChk_->setToolTip(QString::fromUtf8("默认以干净公文排版预览；勾选后可查看各块 XML ID 与角色"));
    openExternalBtn_ = new QPushButton(QString::fromUtf8("用默认软件打开原件"));
    openExternalBtn_->setToolTip(QString::fromUtf8("使用系统默认办公软件（如 WPS/LibreOffice）打开原件对照版式"));
    openExternalBtn_->setEnabled(false);

    previewAppliedBadge_ = new QLabel;
    previewAppliedBadge_->setVisible(false);
    previewAppliedBadge_->setStyleSheet(QString::fromUtf8(
        "background: #DCFCE7; color: #166534; border: 1px solid #86EFAC; "
        "border-radius: 10px; padding: 2px 10px; font-size: 12px; font-weight: 600;"));

    auto* previewTip = new QLabel(QString::fromUtf8("提示：点击高亮处可反向定位问题卡片"));
    previewTip->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 12px;"));
    ptLay->addWidget(previewRevisedChk_);
    ptLay->addWidget(showBlockTagsChk_);
    ptLay->addWidget(openExternalBtn_);
    ptLay->addWidget(previewAppliedBadge_);
    ptLay->addStretch(1);
    ptLay->addWidget(previewTip);
    connect(previewRevisedChk_, &QCheckBox::toggled, this, &MainWindow::onTogglePreviewRevised);
    connect(showBlockTagsChk_, &QCheckBox::toggled, this, &MainWindow::onToggleBlockTags);
    connect(openExternalBtn_, &QPushButton::clicked, this, &MainWindow::onOpenExternal);

    previewEdit_ = new QTextEdit;
    previewEdit_->setReadOnly(true);
    previewEdit_->setLineWrapMode(QTextEdit::WidgetWidth);
    previewEdit_->document()->setDocumentMargin(32);
    QFont previewFont = previewEdit_->font();
    previewFont.setPointSize(11);
    previewEdit_->setFont(previewFont);
    previewEdit_->viewport()->setMouseTracking(true);
    previewEdit_->viewport()->installEventFilter(this);

    // (4) 问题详情卡片
    QGroupBox* card = new QGroupBox(QString::fromUtf8("问题详情与改写确认"));
    QGridLayout* cg = new QGridLayout(card);
    cg->setSpacing(8);
    originalEdit_ = new QLineEdit;
    originalEdit_->setReadOnly(true);
    originalEdit_->setPlaceholderText(QString::fromUtf8("原文片段（点击文档高亮或右侧列表定位）"));
    originalEdit_->setStyleSheet(QString::fromUtf8("background: #FEF2F2; color: #991B1B;"));
    suggestionEdit_ = new QLineEdit;
    suggestionEdit_->setReadOnly(true);
    suggestionEdit_->setPlaceholderText(QString::fromUtf8("修改建议（选中单节点问题时可直接编辑，点击接受后实时预览）"));
    suggestionEdit_->setStyleSheet(QString::fromUtf8("background: #F0FDF4; color: #166534;"));
    explainLabel_ = new QLabel;
    explainLabel_->setWordWrap(true);
    explainLabel_->setStyleSheet("color:#334155;");
    sourceLabel_ = new QLabel;
    sourceLabel_->setWordWrap(true);
    sourceLabel_->setStyleSheet("color:#64748B; font-size:12px;");

    acceptBtn_ = new QPushButton(QString::fromUtf8("接受 (Alt+A)"));
    acceptBtn_->setObjectName(QStringLiteral("primaryBtn"));
    acceptBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_A));
    cardAcceptAllBtn_ = new QPushButton(QString::fromUtf8("全部接受"));
    cardAcceptAllBtn_->setObjectName(QStringLiteral("successBtn"));
    cardAcceptAllBtn_->setToolTip(QString::fromUtf8(
        "一键接受当前筛选列表中的全部待处理建议，并在上方预览区实时呈现修改后结果"));
    ignoreBtn_ = new QPushButton(QString::fromUtf8("忽略 (Alt+I)"));
    ignoreBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_I));
    resetIssueBtn_ = new QPushButton(QString::fromUtf8("重置 (Alt+Z)"));
    resetIssueBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_Z));
    resetIssueBtn_->setToolTip(QString::fromUtf8("撤销本条问题的接受/忽略状态，恢复为待处理及初始建议"));
    addDictBtn_ = new QPushButton(QString::fromUtf8("加入词典"));

    acceptBtn_->setEnabled(false);
    cardAcceptAllBtn_->setEnabled(false);
    ignoreBtn_->setEnabled(false);
    resetIssueBtn_->setEnabled(false);
    addDictBtn_->setEnabled(false);

    cg->addWidget(new QLabel(QString::fromUtf8("原文")), 0, 0);
    cg->addWidget(originalEdit_, 0, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("建议")), 1, 0);
    cg->addWidget(suggestionEdit_, 1, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("说明")), 2, 0);
    cg->addWidget(explainLabel_, 2, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("来源")), 3, 0);
    cg->addWidget(sourceLabel_, 3, 1);
    QWidget* btnRow = new QWidget;
    QHBoxLayout* bl = new QHBoxLayout(btnRow);
    bl->setContentsMargins(0, 2, 0, 0);
    bl->setSpacing(8);
    bl->addWidget(acceptBtn_);
    bl->addWidget(cardAcceptAllBtn_);
    bl->addWidget(ignoreBtn_);
    bl->addWidget(resetIssueBtn_);
    bl->addWidget(addDictBtn_);
    bl->addStretch(1);
    cg->addWidget(btnRow, 4, 0, 1, 2);
    connect(acceptBtn_, &QPushButton::clicked, this, &MainWindow::onAccept);
    connect(cardAcceptAllBtn_, &QPushButton::clicked, this, &MainWindow::onAcceptAll);
    connect(ignoreBtn_, &QPushButton::clicked, this, &MainWindow::onIgnore);
    connect(resetIssueBtn_, &QPushButton::clicked, this, &MainWindow::onResetIssue);
    connect(addDictBtn_, &QPushButton::clicked, this, &MainWindow::onAddToDict);

    QWidget* leftCol = new QWidget;
    QVBoxLayout* lv = new QVBoxLayout(leftCol);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(6);
    lv->addWidget(previewToolbar);
    lv->addWidget(previewEdit_, 3);
    lv->addWidget(card, 1);

    // (3) 可筛选问题列表与批量操作区
    QWidget* rightCol = new QWidget;
    QVBoxLayout* rv = new QVBoxLayout(rightCol);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(6);
    QWidget* filterRow = new QWidget;
    QHBoxLayout* fl = new QHBoxLayout(filterRow);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->setSpacing(6);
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
    fl->addWidget(new QLabel(QString::fromUtf8("状态")));
    stateFilter_ = new QComboBox;
    stateFilter_->addItem(QString::fromUtf8("全部"), "all");
    stateFilter_->addItem(QString::fromUtf8("待处理"), "pending");
    stateFilter_->addItem(QString::fromUtf8("已接受"), "accepted");
    stateFilter_->addItem(QString::fromUtf8("已忽略"), "ignored");
    stateFilter_->addItem(QString::fromUtf8("已加入词典"), "added_to_dict");
    fl->addWidget(stateFilter_);
    fl->addStretch(1);
    rv->addWidget(filterRow);

    searchEdit_ = new QLineEdit;
    searchEdit_->setPlaceholderText(QString::fromUtf8("搜索原文、建议、规则说明…"));
    searchEdit_->setClearButtonEnabled(true);
    rv->addWidget(searchEdit_);

    QWidget* batchRow = new QWidget;
    QHBoxLayout* batchLay = new QHBoxLayout(batchRow);
    batchLay->setContentsMargins(0, 0, 0, 0);
    batchLay->setSpacing(6);
    acceptAllBtn_ = new QPushButton(QString::fromUtf8("全部接受"));
    acceptAllBtn_->setObjectName(QStringLiteral("successBtn"));
    acceptAllBtn_->setToolTip(QString::fromUtf8(
        "接受当前筛选范围内全部待处理问题；凡具备明确替换文本的单节点修改将实时同步到预览窗口与导出副本"));
    acceptAllBtn_->setEnabled(false);

    acceptAllSafeBtn_ = new QPushButton(QString::fromUtf8("接受安全建议"));
    acceptAllSafeBtn_->setToolTip(QString::fromUtf8(
        "仅批量接受保守确定性规则建议（重复标点、重复词、错别字漏字、专名映射）"));
    acceptAllSafeBtn_->setEnabled(false);

    resetAllBtn_ = new QPushButton(QString::fromUtf8("重置全部"));
    resetAllBtn_->setToolTip(QString::fromUtf8("清空当前文档全部审阅决策，恢复预览原貌"));
    resetAllBtn_->setEnabled(false);

    nextPendingBtn_ = new QPushButton(QString::fromUtf8("下一待办 (Alt+↓)"));
    nextPendingBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_Down));
    nextPendingBtn_->setEnabled(false);

    batchLay->addWidget(acceptAllBtn_);
    batchLay->addWidget(acceptAllSafeBtn_);
    batchLay->addWidget(resetAllBtn_);
    batchLay->addWidget(nextPendingBtn_);
    batchLay->addStretch(1);
    rv->addWidget(batchRow);
    connect(acceptAllBtn_, &QPushButton::clicked, this, &MainWindow::onAcceptAll);
    connect(acceptAllSafeBtn_, &QPushButton::clicked, this, &MainWindow::onAcceptAllSafe);
    connect(resetAllBtn_, &QPushButton::clicked, this, &MainWindow::onResetAllDecisions);
    connect(nextPendingBtn_, &QPushButton::clicked, this, &MainWindow::onNextPending);

    noticeLabel_ = new QLabel(QString::fromUtf8("请打开或拖入文档开始离线校审。"));
    noticeLabel_->setWordWrap(true);
    noticeLabel_->setTextFormat(Qt::PlainText);
    noticeLabel_->setStyleSheet(QString::fromUtf8(
        "background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 6px; "
        "padding: 6px 10px; color: #334155; font-size: 12px;"));
    rv->addWidget(noticeLabel_);
    connect(stateFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onFilterChanged);
    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::onFilterChanged);

    issueTree_ = new QTreeWidget;
    issueTree_->setAlternatingRowColors(true);
    issueTree_->setHeaderLabels(QStringList()
        << QString::fromUtf8("级别") << QString::fromUtf8("类别")
        << QString::fromUtf8("原文") << QString::fromUtf8("建议") << QString::fromUtf8("状态"));
    issueTree_->setRootIsDecorated(false);
    issueTree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    issueTree_->setSelectionMode(QAbstractItemView::SingleSelection);
    issueTree_->header()->setStretchLastSection(true);
    issueTree_->setColumnWidth(0, 56);
    issueTree_->setColumnWidth(1, 78);
    issueTree_->setColumnWidth(2, 115);
    issueTree_->setColumnWidth(3, 125);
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

    // ---- (5) 状态栏（含进度、运行模式、模型状态、耗时、架构、版本与版权） ----
    progressBar_ = new QProgressBar;
    progressBar_->setMaximumWidth(150);
    progressBar_->setValue(0);
    statusArch_ = new QLabel;
    statusMode_ = new QLabel(QString::fromUtf8("模式：待命"));
    statusModel_ = new QLabel;
    statusElapsed_ = new QLabel;
    statusVersion_ = new QLabel(QString::fromUtf8("v%1 · © 2026 Proofreader")
        .arg(QString::fromUtf8(PROOFREADER_VERSION)));
    statusVersion_->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 11px; padding: 0 4px;"));
    statusVersion_->setToolTip(QString::fromUtf8("%1 v%2（构建日期 %3）\n%4\n100% 本地离线运行 · 绝不改动源文档")
        .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
             QString::fromUtf8(PROOFREADER_VERSION),
             QString::fromUtf8(PROOFREADER_BUILD_DATE),
             QString::fromUtf8(PROOFREADER_COPYRIGHT)));

    statusBar()->addPermanentWidget(progressBar_);
    statusBar()->addPermanentWidget(statusMode_);
    statusBar()->addPermanentWidget(statusModel_);
    statusBar()->addPermanentWidget(statusElapsed_);
    statusBar()->addPermanentWidget(statusArch_);
    statusBar()->addPermanentWidget(statusVersion_);
}

void MainWindow::buildMenus() {
    QMenu* fileMenu = menuBar()->addMenu(QString::fromUtf8("文件(&F)"));
    fileMenu->addAction(actOpen_);
    fileMenu->addAction(actBatchReview_);
    QAction* actExt = fileMenu->addAction(QString::fromUtf8("用默认软件打开原件(&E)"), this, &MainWindow::onOpenExternal);
    connect(this, &QObject::destroyed, actExt, &QObject::deleteLater);
    fileMenu->addSeparator();
    fileMenu->addAction(actExportReport_);
    fileMenu->addAction(actExportCopy_);
    fileMenu->addSeparator();
    QAction* actQuit = fileMenu->addAction(QString::fromUtf8("退出(&Q)"), this, &QWidget::close);
    actQuit->setShortcut(QKeySequence::Quit);

    QMenu* reviewMenu = menuBar()->addMenu(QString::fromUtf8("校审(&R)"));
    reviewMenu->addAction(actQuick_);
    reviewMenu->addAction(actFull_);
    reviewMenu->addAction(actCancel_);
    reviewMenu->addSeparator();
    actMenuAcceptAll_ = reviewMenu->addAction(QString::fromUtf8("全部接受待处理建议(&A)"), this, &MainWindow::onAcceptAll);
    actMenuAcceptAll_->setShortcut(QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_A));
    actMenuAcceptSafe_ = reviewMenu->addAction(QString::fromUtf8("仅接受安全建议(&S)"), this, &MainWindow::onAcceptAllSafe);
    actMenuResetAll_ = reviewMenu->addAction(QString::fromUtf8("重置全部审阅决策(&R)"), this, &MainWindow::onResetAllDecisions);

    QMenu* cfgMenu = menuBar()->addMenu(QString::fromUtf8("词典与规则(&C)"));
    cfgMenu->addAction(actTermDict_);
    cfgMenu->addAction(actRuleSettings_);
    cfgMenu->addAction(actModelConfig_);

    QMenu* viewMenu = menuBar()->addMenu(QString::fromUtf8("视图(&V)"));
    actViewRevised_ = viewMenu->addAction(QString::fromUtf8("实时显示修改后结果"));
    actViewRevised_->setCheckable(true);
    actViewRevised_->setChecked(true);
    connect(actViewRevised_, &QAction::toggled, previewRevisedChk_, &QCheckBox::setChecked);
    connect(previewRevisedChk_, &QCheckBox::toggled, actViewRevised_, &QAction::setChecked);

    actViewTags_ = viewMenu->addAction(QString::fromUtf8("显示段落/ID 结构标记"));
    actViewTags_->setCheckable(true);
    actViewTags_->setChecked(false);
    connect(actViewTags_, &QAction::toggled, showBlockTagsChk_, &QCheckBox::setChecked);
    connect(showBlockTagsChk_, &QCheckBox::toggled, actViewTags_, &QAction::setChecked);

    QMenu* helpMenu = menuBar()->addMenu(QString::fromUtf8("帮助(&H)"));
    QAction* actHelp = helpMenu->addAction(QString::fromUtf8("快捷键与操作指南(&K)"), this, &MainWindow::onShortcutHelp);
    actHelp->setShortcut(QKeySequence::HelpContents);
    helpMenu->addSeparator();
    helpMenu->addAction(QString::fromUtf8("关于公文智能校审系统(&A)…"), this, &MainWindow::onAbout);
}

void MainWindow::renderWelcomeGuide() {
    previewEdit_->clear();
    previewAppliedBadge_->setVisible(false);
    previewEdit_->setHtml(QString::fromUtf8(
        "<div style='margin: 18px 12px; color: #1E293B; line-height: 1.75;'>"
        "<h2 style='color: #1E3A8A; margin-bottom: 4px;'>%1 <span style='font-size: 13px; color: #2563EB;'>v%2</span></h2>"
        "<p style='color: #64748B; margin-top: 0;'>轻量级 · 100% 离线安全 · 原文件零改动 · 实时修订预览</p>"
        "<hr style='border: none; border-top: 1px solid #E2E8F0; margin: 14px 0;'/>"
        "<h3 style='color: #0F172A; margin-bottom: 6px;'>三步快速上手</h3>"
        "<ol style='margin-top: 4px; padding-left: 20px;'>"
        "<li><b>导入公文</b>：点击工具栏<b>“打开文档…”</b>（<code>Ctrl+O</code>），或直接将 <code>.docx</code> / <code>.txt</code> 文件拖入本窗口。</li>"
        "<li><b>智能校审与实时预览</b>：按 <code>F5</code> 执行快速校审；点击单条<b>“接受”</b>或一键<b>“全部接受”</b>，本窗口将<b>实时显示修改后的公文效果</b>（绿色标注）。</li>"
        "<li><b>安全导出</b>：点击<b>“导出报告”</b>生成 HTML/JSON 审阅单，或点击<b>“导出修订副本”</b>生成全新 <code>.docx</code> 文件（绝不修改原件）。</li>"
        "</ol>"
        "<h3 style='color: #0F172A; margin-bottom: 6px;'>本地内置 13 类深度校审能力（无需大模型即可开箱即用）</h3>"
        "<ul style='margin-top: 4px; padding-left: 20px; color: #334155;'>"
        "<li><b>错字漏字与公文语病（R13）</b>：高频同音/形近错别字、成语误写、核心政治与公文短语漏字、双重否定失当、语义赘余及数词量词误用。</li>"
        "<li><b>标点、字词与版式规范（R01–R06）</b>：连续重复标点、括号引号书名号配对、重复字词、中英文空白全半角、非法日期、多级标题编号跳号。</li>"
        "<li><b>机构专名与全文一致性（R07–R12）</b>：25+ 部委标准名映射（支持自定义词典）、英文拼写、附件引用核对、文种五要素、数字单位及简称一致性。</li>"
        "</ul>"
        "<p style='margin-top: 18px; color: #94A3B8; font-size: 12px;'>%3</p>"
        "</div>")
        .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
             QString::fromUtf8(PROOFREADER_VERSION),
             QString::fromUtf8(PROOFREADER_COPYRIGHT)));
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
    setWindowTitle(appWindowTitle(QFileInfo(file).fileName()));
    hasResult_ = false;
    result_ = {};
    noticeLabel_->setText(QString::fromUtf8("文档已加载，点击工具栏“快速校审 (F5)”开始检查。"));
    blocks_.clear();
    previewStyles_.clear();
    issues_.clear();
    originalIssues_.clear();
    decisions_.clear();
    decisionMap_.clear();
    sessionNotice_.clear();
    blockTextStartU16_.clear();
    blockIndexById_.clear();
    issueU16Spans_.clear();
    currentIndex_ = -1;
    liveAppliedCount_ = 0;
    previewEdit_->clear();
    previewAppliedBadge_->setVisible(false);
    issueTree_->clear();
    catFilter_->clear();
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    clearCard();

    DocumentReader quickReader(AppConfig::resolve().securityLimits());
    if (quickReader.load(filePath_.toStdString())) {
        const auto& snap = quickReader.snapshot();
        blocks_ = snap.blocks;
        previewStyles_ = snap.styles;
        populatePreview(blocks_, false);
        statusMode_->setText(QString::fromUtf8("已加载：%1").arg(QFileInfo(file).fileName()));
        statusBar()->showMessage(QString::fromUtf8("文档已预览，点击“快速校审”或按 F5 开始检查"), 4000);
    } else {
        statusMode_->setText(QString::fromUtf8("已打开：%1").arg(QFileInfo(file).fileName()));
        statusBar()->showMessage(QString::fromUtf8("预读失败：%1").arg(QString::fromStdString(quickReader.lastError())), 5000);
    }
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
    const QString docType = docTypeCombo_ ? docTypeCombo_->currentData().toString() : QStringLiteral("all");
    service_.startReview(filePath_, false, docType);
}

void MainWindow::onFullReview() {
    if (filePath_.isEmpty()) {
        statusBar()->showMessage(QString::fromUtf8("请先打开文档"), 3000);
        return;
    }
    lastFullMode_ = true;
    setBusy(true);
    const QString docType = docTypeCombo_ ? docTypeCombo_->currentData().toString() : QStringLiteral("all");
    service_.startReview(filePath_, true, docType);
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
    for (const auto& i : issues_) {
        auto it = decisionMap_.find(i.id);
        if (it != decisionMap_.end() && it->second == ReviewDecision::Action::Accepted &&
            exporter::isApplySupported(result_.snapshot, i)) {
            accepted.push_back({i, true});
        }
    }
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
    else QMessageBox::information(this, "副本已导出", QString("已应用 %1 处，跳过 %2 处。\n原文档保持未修改。\n%3").arg(r.applied).arg(r.skipped).arg(path));
}

void MainWindow::updateModelStatus() {
    const QString packDir = service_.activeModelPackDir();
    auto backend = makeCscBackend(packDir.toStdString());
    modelAvailable_ = backend->available();
    if (modelAvailable_) {
        statusModel_->setText(QString::fromUtf8("模型：就绪 (%1)")
            .arg(QString::fromStdString(backend->backendName())));
        actFull_->setToolTip(QString::fromUtf8("使用规则 + 本地 CSC 模型进行全面校审"));
    } else {
        statusModel_->setText(QString::fromUtf8("模型：本地增强规则模式"));
        actFull_->setToolTip(QString::fromUtf8("模型未就绪：%1（点击“模型配置…”管理）")
            .arg(QString::fromStdString(backend->unavailableReason())));
    }
    updateActions();
}

void MainWindow::updateActions() {
    actOpen_->setEnabled(!busy_);
    if (docTypeCombo_) docTypeCombo_->setEnabled(!busy_);
    if (actTermDict_) actTermDict_->setEnabled(!busy_);
    if (actRuleSettings_) actRuleSettings_->setEnabled(!busy_);
    if (actModelConfig_) actModelConfig_->setEnabled(!busy_);
    if (actBatchReview_) actBatchReview_->setEnabled(!busy_);
    if (openExternalBtn_) openExternalBtn_->setEnabled(!busy_ && !filePath_.isEmpty());
    actQuick_->setEnabled(!busy_ && !filePath_.isEmpty());
    actFull_->setEnabled(!busy_ && !filePath_.isEmpty() && modelAvailable_);
    actExportReport_->setEnabled(!busy_ && hasResult_);
    bool canCopy = false;
    bool hasSafePending = false;
    bool hasPending = false;
    if (hasResult_) {
        for (const auto& i : issues_) {
            const auto it = decisionMap_.find(i.id);
            const bool isPending = (it == decisionMap_.end());
            if (isPending) {
                hasPending = true;
                if ((result_.kind == "docx")
                        ? exporter::isApplySupported(result_.snapshot, i)
                        : (i.safeToOfferApply && !i.suggestion.empty())) {
                    hasSafePending = true;
                }
            } else if (result_.kind == "docx" && it->second == ReviewDecision::Action::Accepted &&
                       exporter::isApplySupported(result_.snapshot, i)) {
                canCopy = true;
            }
        }
    }
    const bool hasDecisions = hasResult_ && !decisions_.empty();
    actExportCopy_->setEnabled(!busy_ && canCopy);
    if (acceptAllBtn_) acceptAllBtn_->setEnabled(!busy_ && hasPending);
    if (cardAcceptAllBtn_) cardAcceptAllBtn_->setEnabled(!busy_ && hasPending);
    if (acceptAllSafeBtn_) acceptAllSafeBtn_->setEnabled(!busy_ && hasSafePending);
    if (resetAllBtn_) resetAllBtn_->setEnabled(!busy_ && hasDecisions);
    if (actMenuAcceptAll_) actMenuAcceptAll_->setEnabled(!busy_ && hasPending);
    if (actMenuAcceptSafe_) actMenuAcceptSafe_->setEnabled(!busy_ && hasSafePending);
    if (actMenuResetAll_) actMenuResetAll_->setEnabled(!busy_ && hasDecisions);
    if (nextPendingBtn_) nextPendingBtn_->setEnabled(!busy_ && hasPending);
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

void MainWindow::populatePreview(const std::vector<TextBlock>& blocks, bool preserveScroll) {
    int savedScroll = 0;
    if (preserveScroll && previewEdit_->verticalScrollBar()) {
        savedScroll = previewEdit_->verticalScrollBar()->value();
    }

    blockTextStartU16_.clear();
    blockIndexById_.clear();
    issueU16Spans_.clear();
    liveAppliedCount_ = 0;

    if (blocks.empty() && filePath_.isEmpty()) {
        renderWelcomeGuide();
        return;
    }

    previewEdit_->clear();
    const bool showTags = showBlockTagsChk_ && showBlockTagsChk_->isChecked();
    const bool showRevised = hasResult_ && (!previewRevisedChk_ || previewRevisedChk_->isChecked());

    // 预先按 blockId 分组问题索引，保持单次线性渲染
    std::unordered_map<std::string, std::vector<int>> issuesByBlock;
    if (hasResult_) {
        issuesByBlock.reserve(blocks.size());
        for (int idx = 0; idx < static_cast<int>(issues_.size()); ++idx) {
            issuesByBlock[issues_[idx].anchor.blockId].push_back(idx);
        }
    }

    QTextCursor cur(previewEdit_->document());
    cur.beginEditBlock();

    QTextCharFormat tagFmt;
    tagFmt.setForeground(QBrush(QColor(100, 116, 139)));
    tagFmt.setFontPointSize(9);

    QTextCharFormat titleCharFmt;
    titleCharFmt.setFontWeight(QFont::Bold);
    titleCharFmt.setFontPointSize(14);
    titleCharFmt.setForeground(QBrush(QColor(15, 23, 42)));

    QTextCharFormat bodyCharFmt;
    bodyCharFmt.setFontPointSize(11);
    bodyCharFmt.setForeground(QBrush(QColor(30, 41, 59)));

    QTextCharFormat tableCharFmt;
    tableCharFmt.setFontPointSize(10.5);
    tableCharFmt.setForeground(QBrush(QColor(51, 65, 85)));

    QTextCharFormat auxCharFmt;
    auxCharFmt.setFontPointSize(9.5);
    auxCharFmt.setForeground(QBrush(QColor(100, 116, 139)));

    struct AppliedEdit {
        int origStartU16 = 0;
        int origEndU16 = 0;
        int dispStartU16 = 0;
        int dispEndU16 = 0;
        int issueIdx = -1;
    };

    int off = 0;
    for (size_t i = 0; i < blocks.size(); ++i) {
        const TextBlock& b = blocks[i];
        blockIndexById_[b.id] = static_cast<int>(i);

        QTextBlockFormat bfmt;
        bfmt.setTopMargin(4);
        bfmt.setBottomMargin(6);
        bfmt.setLineHeight(140, QTextBlockFormat::ProportionalHeight);

        const auto stIt = previewStyles_.find(b.id);
        const BlockStyle* bs = (stIt == previewStyles_.end()) ? nullptr : &stIt->second;

        if (bs && bs->align == "center") {
            bfmt.setAlignment(Qt::AlignHCenter);
        } else if (bs && bs->align == "right") {
            bfmt.setAlignment(Qt::AlignRight);
        } else if (bs && (bs->align == "both" || bs->align == "justify")) {
            bfmt.setAlignment(Qt::AlignJustify);
        } else if (b.role == "title") {
            bfmt.setAlignment(Qt::AlignHCenter);
        }

        if (b.role == "title") {
            bfmt.setTopMargin(12);
            bfmt.setBottomMargin(12);
        } else if (b.role == "table") {
            bfmt.setBackground(QBrush(QColor(248, 250, 252)));
            bfmt.setLeftMargin(16);
            bfmt.setRightMargin(16);
            bfmt.setTopMargin(3);
            bfmt.setBottomMargin(3);
        } else if (b.role == "header" || b.role == "footer" || b.role == "footnote") {
            bfmt.setBackground(QBrush(QColor(241, 245, 249)));
            bfmt.setLeftMargin(10);
            bfmt.setTopMargin(2);
            bfmt.setBottomMargin(2);
        } else if (bs && bs->firstLineIndent && bfmt.alignment() != Qt::AlignHCenter &&
                   bfmt.alignment() != Qt::AlignRight) {
            bfmt.setTextIndent(24);
        }

        if (i > 0) {
            cur.insertBlock(bfmt);
            ++off;
        } else {
            cur.setBlockFormat(bfmt);
        }

        if (showTags) {
            const QString header = QString("[%1] (id=%2)\n")
                .arg(roleLabel(b.role))
                .arg(QString::fromStdString(b.id));
            cur.insertText(header, tagFmt);
            off += header.size();
        } else if (b.role == "header" || b.role == "footer" || b.role == "footnote") {
            const QString prefix = QString("[%1] ").arg(roleLabel(b.role));
            cur.insertText(prefix, tagFmt);
            off += prefix.size();
        }

        const int base = off;
        blockTextStartU16_.push_back(base);

        const QString origQ = QString::fromStdString(b.textUtf8);
        QString displayTxt = origQ;

        const auto bit = issuesByBlock.find(b.id);
        if (bit != issuesByBlock.end()) {
            const auto& blkIssues = bit->second;
            std::vector<AppliedEdit> appliedEdits;

            if (showRevised) {
                std::vector<AppliedEdit> cands;
                for (int idx : blkIssues) {
                    const Issue& iss = issues_[idx];
                    const auto dit = decisionMap_.find(iss.id);
                    if (dit == decisionMap_.end() || dit->second != ReviewDecision::Action::Accepted)
                        continue;
                    const bool canApply = (result_.kind == "docx")
                        ? exporter::isApplySupported(result_.snapshot, iss)
                        : (iss.safeToOfferApply && !iss.suggestion.empty() &&
                           iss.anchor.span.endCp > iss.anchor.span.startCp);
                    if (!canApply) continue;
                    const int sU16 = cpToU16(b.textUtf8, iss.anchor.span.startCp);
                    const int eU16 = cpToU16(b.textUtf8, iss.anchor.span.endCp);
                    if (eU16 > sU16 && eU16 <= origQ.size()) {
                        cands.push_back(AppliedEdit{sU16, eU16, 0, 0, idx});
                    }
                }
                std::stable_sort(cands.begin(), cands.end(),
                                 [](const AppliedEdit& x, const AppliedEdit& y) {
                    if (x.origStartU16 != y.origStartU16) return x.origStartU16 < y.origStartU16;
                    return (x.origEndU16 - x.origStartU16) > (y.origEndU16 - y.origStartU16);
                });
                int lastEnd = 0;
                for (auto& ce : cands) {
                    if (ce.origStartU16 >= lastEnd) {
                        lastEnd = ce.origEndU16;
                        appliedEdits.push_back(ce);
                    }
                }
            }

            if (appliedEdits.empty()) {
                for (int idx : blkIssues) {
                    const Issue& iss = issues_[idx];
                    const int sU16 = cpToU16(b.textUtf8, iss.anchor.span.startCp);
                    const int eU16 = cpToU16(b.textUtf8, iss.anchor.span.endCp);
                    if (eU16 > sU16) {
                        issueU16Spans_.push_back(IssueU16Span{base + sU16, base + eU16, idx, false});
                    }
                }
            } else {
                displayTxt.clear();
                displayTxt.reserve(origQ.size() + 16);
                int origCur = 0;
                std::unordered_map<int, size_t> appliedIdxMap;
                for (size_t k = 0; k < appliedEdits.size(); ++k) {
                    auto& ed = appliedEdits[k];
                    displayTxt.append(origQ.mid(origCur, ed.origStartU16 - origCur));
                    ed.dispStartU16 = displayTxt.size();
                    displayTxt.append(QString::fromStdString(issues_[ed.issueIdx].suggestion));
                    ed.dispEndU16 = displayTxt.size();
                    origCur = ed.origEndU16;
                    appliedIdxMap[ed.issueIdx] = k;
                    ++liveAppliedCount_;
                }
                displayTxt.append(origQ.mid(origCur));

                auto mapOrigToDisp = [&](int u) -> int {
                    int delta = 0;
                    for (const auto& ed : appliedEdits) {
                        if (u <= ed.origStartU16) return u + delta;
                        if (u < ed.origEndU16) return ed.dispStartU16;
                        delta += (ed.dispEndU16 - ed.dispStartU16) - (ed.origEndU16 - ed.origStartU16);
                    }
                    return u + delta;
                };

                for (int idx : blkIssues) {
                    const auto ait = appliedIdxMap.find(idx);
                    if (ait != appliedIdxMap.end()) {
                        const auto& ed = appliedEdits[ait->second];
                        if (ed.dispEndU16 > ed.dispStartU16) {
                            issueU16Spans_.push_back(
                                IssueU16Span{base + ed.dispStartU16, base + ed.dispEndU16, idx, true});
                        }
                    } else {
                        const Issue& iss = issues_[idx];
                        const int sU16 = mapOrigToDisp(cpToU16(b.textUtf8, iss.anchor.span.startCp));
                        const int eU16 = mapOrigToDisp(cpToU16(b.textUtf8, iss.anchor.span.endCp));
                        if (eU16 > sU16) {
                            issueU16Spans_.push_back(
                                IssueU16Span{base + sU16, base + eU16, idx, false});
                        }
                    }
                }
            }
        }

        QTextCharFormat cf =
            (b.role == "title") ? titleCharFmt :
            (b.role == "table") ? tableCharFmt :
            (b.role == "header" || b.role == "footer" || b.role == "footnote") ? auxCharFmt :
            bodyCharFmt;
        if (bs) {
            if (bs->bold) cf.setFontWeight(QFont::Bold);
            if (bs->fontSizePt > 0.0) {
                double pt = bs->fontSizePt;
                if (pt < 9.5) pt = 9.5;
                if (pt > 20.0) pt = 20.0;
                cf.setFontPointSize(pt);
            }
        }
        cur.insertText(displayTxt, cf);
        off += displayTxt.size();
    }
    cur.endEditBlock();

    if (previewAppliedBadge_) {
        if (hasResult_ && showRevised && liveAppliedCount_ > 0) {
            previewAppliedBadge_->setText(
                QString::fromUtf8("已实时更新 %1 处修改").arg(liveAppliedCount_));
            previewAppliedBadge_->setStyleSheet(QString::fromUtf8(
                "background: #DCFCE7; color: #166534; border: 1px solid #86EFAC; "
                "border-radius: 10px; padding: 2px 10px; font-size: 12px; font-weight: 600;"));
            previewAppliedBadge_->setVisible(true);
        } else if (hasResult_ && !showRevised && !decisions_.empty()) {
            previewAppliedBadge_->setText(QString::fromUtf8("当前查看：原始未改稿"));
            previewAppliedBadge_->setStyleSheet(QString::fromUtf8(
                "background: #F1F5F9; color: #475569; border: 1px solid #CBD5E1; "
                "border-radius: 10px; padding: 2px 10px; font-size: 12px;"));
            previewAppliedBadge_->setVisible(true);
        } else {
            previewAppliedBadge_->setVisible(false);
        }
    }

    if (preserveScroll && previewEdit_->verticalScrollBar()) {
        previewEdit_->verticalScrollBar()->setValue(savedScroll);
    } else {
        QTextCursor top(previewEdit_->document());
        top.setPosition(0);
        previewEdit_->setTextCursor(top);
    }
}

void MainWindow::onTogglePreviewRevised() {
    if (blocks_.empty()) return;
    populatePreview(blocks_, true);
    refreshPreviewHighlights(currentIndex_);
}

void MainWindow::onToggleBlockTags() {
    if (blocks_.empty()) return;
    populatePreview(blocks_, true);
    refreshPreviewHighlights(currentIndex_);
}

void MainWindow::onOpenExternal() {
    if (filePath_.isEmpty() || !QFileInfo::exists(filePath_)) return;
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(filePath_))) {
        statusBar()->showMessage(QString::fromUtf8("未能调起系统默认办公软件打开该文件"), 3500);
    }
}

void MainWindow::populateIssues(const std::vector<Issue>& issues) {
    QSignalBlocker catSignals(catFilter_);
    issueTree_->setUpdatesEnabled(false);
    issueTree_->clear();
    QSet<QString> cats;
    for (const auto& iss : issues) cats.insert(QString::fromStdString(iss.category));
    catFilter_->clear();
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    QStringList sorted = cats.values();
    sorted.sort();
    for (const QString& c : sorted)
        catFilter_->addItem(categoryLabel(c.toStdString()), c);

    for (size_t i = 0; i < issues.size(); ++i) {
        const Issue& iss = issues[i];
        auto* item = new QTreeWidgetItem(issueTree_);
        item->setText(0, severityLabel(iss.severity));
        item->setText(1, categoryLabel(iss.category));
        item->setText(2, QString::fromStdString(iss.original));
        item->setText(3, iss.suggestion.empty()
                           ? QString::fromUtf8("需人工核对")
                           : QString::fromStdString(iss.suggestion));
        item->setText(4, QString::fromUtf8("待处理"));
        item->setData(0, Qt::UserRole, static_cast<int>(i));
        item->setData(0, Qt::UserRole + 1, QString::fromStdString(iss.severity));
        item->setData(0, Qt::UserRole + 2, QString::fromStdString(iss.category));
        QColor rowColor;
        if (iss.severity == "error") rowColor = QColor(255, 242, 242);
        else if (iss.severity == "warning") rowColor = QColor(255, 252, 232);
        else rowColor = QColor(240, 247, 255);
        for (int col = 0; col < 5; ++col)
            item->setBackground(col, QBrush(rowColor));
    }
    issueTree_->setUpdatesEnabled(true);
    updateNoticeSummary();
    applyFilters();
}

void MainWindow::updateNoticeSummary() {
    int errCnt = 0, warnCnt = 0, sugCnt = 0, pendingCnt = 0, acceptedCnt = 0;
    for (const auto& iss : issues_) {
        if (iss.severity == "error") ++errCnt;
        else if (iss.severity == "warning") ++warnCnt;
        else ++sugCnt;
        const auto dit = decisionMap_.find(iss.id);
        if (dit == decisionMap_.end()) {
            ++pendingCnt;
        } else if (dit->second == ReviewDecision::Action::Accepted) {
            ++acceptedCnt;
        }
    }
    QStringList lines;
    if (issues_.empty()) {
        lines << QString::fromUtf8("校审通过，未发现问题。");
    } else {
        QString stat = QString::fromUtf8("共 %1 条：错误 %2 / 警告 %3 / 建议 %4 ｜ 待处理 %5")
                           .arg(issues_.size()).arg(errCnt).arg(warnCnt).arg(sugCnt).arg(pendingCnt);
        if (acceptedCnt > 0) {
            stat += QString::fromUtf8(" ｜ 已接受 %1").arg(acceptedCnt);
        }
        lines << stat;
    }
    if (!sessionNotice_.isEmpty())
        lines << sessionNotice_;
    for (const auto& w : result_.warnings)
        lines << QString::fromStdString(w);
    noticeLabel_->setText(lines.join("\n"));
}

void MainWindow::applyFilters() {
    const QString sev = sevFilter_->currentData().toString();
    const QString cat = catFilter_->currentData().toString();
    const QString targetState = stateFilter_->currentData().toString();
    const QString query = searchEdit_->text().trimmed();
    const int n = issueTree_->topLevelItemCount();
    for (int i = 0; i < n; ++i) {
        QTreeWidgetItem* it = issueTree_->topLevelItem(i);
        const QString isev = it->data(0, Qt::UserRole + 1).toString();
        const QString icat = it->data(0, Qt::UserRole + 2).toString();
        const int idx = it->data(0, Qt::UserRole).toInt();
        const auto& issue = issues_[idx];
        QString state = QStringLiteral("pending");
        const auto dit = decisionMap_.find(issue.id);
        if (dit != decisionMap_.end()) {
            state = dit->second == ReviewDecision::Action::Accepted ? QStringLiteral("accepted") :
                    dit->second == ReviewDecision::Action::Ignored ? QStringLiteral("ignored") :
                    QStringLiteral("added_to_dict");
        }
        bool matchQuery = query.isEmpty();
        if (!matchQuery) {
            const QString hay = QString::fromStdString(
                issue.original + " " + issue.suggestion + " " + issue.explanation + " " + issue.sourceId);
            matchQuery = hay.contains(query, Qt::CaseInsensitive);
        }
        const bool ok = (sev == "all" || sev == isev) && (cat == "all" || cat == icat) &&
            (targetState == "all" || targetState == state) && matchQuery;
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
    const bool locSafe = (result_.kind == "docx")
        ? exporter::isPatchLocationSafe(result_.snapshot, iss)
        : (iss.anchor.span.endCp > iss.anchor.span.startCp);
    suggestionEdit_->setReadOnly(busy_ || !locSafe);
    if (iss.suggestion.empty()) {
        suggestionEdit_->clear();
        suggestionEdit_->setPlaceholderText(
            locSafe
                ? QString::fromUtf8("可在此直接输入修改后文本，点击“接受”即可实时预览")
                : QString::fromUtf8("需人工核对（跨节点/只读区不支持自动替换）"));
    } else {
        suggestionEdit_->setText(QString::fromStdString(iss.suggestion));
    }
    explainLabel_->setText(QString::fromStdString(iss.explanation));
    const QString src = QString("%1 / %2 · v%3")
        .arg(categoryLabel(iss.category),
             QString::fromStdString(iss.sourceId),
             QString::fromStdString(iss.sourceVersion));
    sourceLabel_->setText(src);
    const bool literalOk = locSafe && isLiteralReplacementSuggestion(iss);
    if (literalOk) {
        acceptBtn_->setText(QString::fromUtf8("接受并改写 (Alt+A)"));
    } else if (locSafe) {
        acceptBtn_->setText(QString::fromUtf8("接受/采纳输入 (Alt+A)"));
    } else {
        acceptBtn_->setText(QString::fromUtf8("标记已接受 (Alt+A)"));
    }
    const bool hasDec = (decisionMap_.find(iss.id) != decisionMap_.end());
    acceptBtn_->setEnabled(!busy_);
    ignoreBtn_->setEnabled(!busy_);
    if (resetIssueBtn_) resetIssueBtn_->setEnabled(!busy_ && hasDec);
    addDictBtn_->setEnabled(!busy_ && iss.sourceId == "SPELL.ENGLISH");
    addDictBtn_->setToolTip(QString::fromUtf8("用户词典用于英文拼写白名单，下次校审生效"));
}

void MainWindow::clearCard() {
    originalEdit_->clear();
    suggestionEdit_->clear();
    suggestionEdit_->setReadOnly(true);
    explainLabel_->clear();
    sourceLabel_->clear();
    acceptBtn_->setEnabled(false);
    ignoreBtn_->setEnabled(false);
    if (resetIssueBtn_) resetIssueBtn_->setEnabled(false);
    addDictBtn_->setEnabled(false);
}

void MainWindow::refreshPreviewHighlights(int focusedIssueIndex) {
    QList<QTextEdit::ExtraSelection> extra;
    constexpr int kMaxBackgroundHighlights = 1500;
    int bgCount = 0;

    for (const auto& sp : issueU16Spans_) {
        if (sp.issueIndex == focusedIssueIndex) continue;
        if (bgCount >= kMaxBackgroundHighlights) break;
        const Issue& iss = issues_[sp.issueIndex];
        const auto dit = decisionMap_.find(iss.id);
        if (dit != decisionMap_.end()) {
            if (dit->second == ReviewDecision::Action::Accepted) {
                QTextEdit::ExtraSelection sel;
                sel.cursor = QTextCursor(previewEdit_->document());
                sel.cursor.setPosition(sp.startU16);
                sel.cursor.setPosition(sp.endU16, QTextCursor::KeepAnchor);
                if (sp.isAppliedEdit) {
                    sel.format.setBackground(QBrush(QColor(220, 252, 231)));
                    sel.format.setForeground(QBrush(QColor(21, 128, 61)));
                    sel.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
                    sel.format.setUnderlineColor(QColor(22, 163, 74));
                } else {
                    sel.format.setBackground(QBrush(QColor(240, 253, 244)));
                    sel.format.setUnderlineStyle(QTextCharFormat::DashUnderline);
                    sel.format.setUnderlineColor(QColor(134, 239, 172));
                }
                extra.append(sel);
                ++bgCount;
            }
            continue;
        }

        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(previewEdit_->document());
        sel.cursor.setPosition(sp.startU16);
        sel.cursor.setPosition(sp.endU16, QTextCursor::KeepAnchor);
        if (iss.severity == "error") {
            sel.format.setBackground(QBrush(QColor(254, 226, 226)));
            sel.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
            sel.format.setUnderlineColor(QColor(220, 38, 38));
        } else if (iss.severity == "warning") {
            sel.format.setBackground(QBrush(QColor(254, 243, 199)));
            sel.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
            sel.format.setUnderlineColor(QColor(217, 119, 6));
        } else {
            sel.format.setBackground(QBrush(QColor(219, 234, 254)));
            sel.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
            sel.format.setUnderlineColor(QColor(37, 99, 235));
        }
        extra.append(sel);
        ++bgCount;
    }

    if (focusedIssueIndex >= 0 && focusedIssueIndex < static_cast<int>(issues_.size())) {
        for (const auto& sp : issueU16Spans_) {
            if (sp.issueIndex == focusedIssueIndex) {
                QTextEdit::ExtraSelection sel;
                sel.cursor = QTextCursor(previewEdit_->document());
                sel.cursor.setPosition(sp.startU16);
                sel.cursor.setPosition(sp.endU16, QTextCursor::KeepAnchor);
                if (sp.isAppliedEdit) {
                    sel.format.setBackground(QBrush(QColor(187, 247, 208)));
                    sel.format.setForeground(QBrush(QColor(20, 83, 45)));
                    sel.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
                    sel.format.setUnderlineColor(QColor(21, 128, 61));
                } else {
                    sel.format.setBackground(QBrush(QColor(253, 224, 71)));
                    sel.format.setForeground(QBrush(QColor(17, 24, 39)));
                }
                extra.append(sel);
                break;
            }
        }
    }
    previewEdit_->setExtraSelections(extra);
}

void MainWindow::highlightIssue(int issueIndex) {
    if (issueIndex < 0 || issueIndex >= static_cast<int>(issues_.size())) return;
    refreshPreviewHighlights(issueIndex);
    for (const auto& sp : issueU16Spans_) {
        if (sp.issueIndex == issueIndex) {
            QTextCursor cur(previewEdit_->document());
            cur.setPosition(sp.startU16);
            previewEdit_->setTextCursor(cur);
            previewEdit_->ensureCursorVisible();
            break;
        }
    }
}

void MainWindow::selectIssueByIndex(int issueIndex) {
    if (issueIndex < 0 || issueIndex >= static_cast<int>(issues_.size())) return;
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (item->data(0, Qt::UserRole).toInt() == issueIndex) {
            if (item->isHidden()) {
                QSignalBlocker b1(sevFilter_), b2(catFilter_), b3(stateFilter_), b4(searchEdit_);
                sevFilter_->setCurrentIndex(0);
                catFilter_->setCurrentIndex(0);
                stateFilter_->setCurrentIndex(0);
                searchEdit_->clear();
                applyFilters();
            }
            issueTree_->setCurrentItem(item);
            issueTree_->scrollToItem(item);
            return;
        }
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (previewEdit_ && watched == previewEdit_->viewport()) {
        if (event->type() == QEvent::MouseButtonRelease) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && !previewEdit_->textCursor().hasSelection()) {
                const int pos = previewEdit_->cursorForPosition(me->pos()).position();
                for (const auto& sp : issueU16Spans_) {
                    if (pos >= sp.startU16 && pos < sp.endU16) {
                        selectIssueByIndex(sp.issueIndex);
                        break;
                    }
                }
            }
        } else if (event->type() == QEvent::ToolTip) {
            auto* he = static_cast<QHelpEvent*>(event);
            const int pos = previewEdit_->cursorForPosition(he->pos()).position();
            for (const auto& sp : issueU16Spans_) {
                if (pos >= sp.startU16 && pos < sp.endU16) {
                    const Issue& iss = issues_[sp.issueIndex];
                    QString tip;
                    if (sp.isAppliedEdit) {
                        tip = QString::fromUtf8("【已实时修改】原文“%1” → 现为“%2”")
                            .arg(QString::fromStdString(iss.original),
                                 QString::fromStdString(iss.suggestion));
                        if (!iss.explanation.empty())
                            tip += QString::fromUtf8("\n%1").arg(QString::fromStdString(iss.explanation));
                        tip += QString::fromUtf8("\n（点击可定位卡片，支持重新编辑或重置撤销）");
                    } else {
                        tip = QString::fromUtf8("【%1 · %2】%3")
                            .arg(severityLabel(iss.severity),
                                 categoryLabel(iss.category),
                                 QString::fromStdString(iss.original));
                        if (!iss.suggestion.empty())
                            tip += QString::fromUtf8(" → %1").arg(QString::fromStdString(iss.suggestion));
                        if (!iss.explanation.empty())
                            tip += QString::fromUtf8("\n%1").arg(QString::fromStdString(iss.explanation));
                        tip += QString::fromUtf8("\n（点击定位并处理）");
                    }
                    QToolTip::showText(he->globalPos(), tip, previewEdit_->viewport());
                    return true;
                }
            }
            QToolTip::hideText();
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::recordDecision(const Issue& iss, ReviewDecision::Action action, bool save) {
    decisionMap_[iss.id] = action;
    bool found = false;
    for (auto& d : decisions_) if (d.issueId == iss.id) { d.action = action; found = true; break; }
    if (!found) decisions_.push_back({iss.id, action});
    const QString label = action == ReviewDecision::Action::Accepted ? QString::fromUtf8("已接受") :
        action == ReviewDecision::Action::Ignored ? QString::fromUtf8("已忽略") : QString::fromUtf8("已加入词典");
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (issues_[item->data(0, Qt::UserRole).toInt()].id == iss.id) item->setText(4, label);
    }
    populatePreview(blocks_, true);
    updateNoticeSummary();
    applyFilters();
    refreshPreviewHighlights(currentIndex_);
    updateActions();
    if (save) saveSession();
}

QString MainWindow::sessionFilePath() const {
    if (filePath_.isEmpty()) return {};
    const QFileInfo fi(filePath_);
    return fi.absolutePath() + "/" + fi.completeBaseName() + ".proofreader-session.json";
}

bool MainWindow::saveSession() const {
    if (!hasResult_ || filePath_.isEmpty()) return false;
    const QString path = sessionFilePath();
    if (path.isEmpty()) return false;

    QJsonObject root;
    root.insert(QStringLiteral("schema"), QStringLiteral("proofreader-session-v1"));
    root.insert(QStringLiteral("source_file"), QFileInfo(filePath_).fileName());
    root.insert(QStringLiteral("source_sha256"), QString::fromStdString(result_.sourceSha256));
    root.insert(QStringLiteral("updated_at"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QJsonArray arr;
    for (const auto& d : decisions_) {
        QJsonObject o;
        o.insert(QStringLiteral("issue_id"), QString::fromStdString(d.issueId));
        o.insert(QStringLiteral("action"),
                 d.action == ReviewDecision::Action::Accepted ? QStringLiteral("accepted") :
                 d.action == ReviewDecision::Action::Ignored ? QStringLiteral("ignored") :
                 QStringLiteral("added_to_dict"));
        if (d.action == ReviewDecision::Action::Accepted) {
            for (const auto& iss : issues_) {
                if (iss.id == d.issueId) {
                    o.insert(QStringLiteral("suggestion"), QString::fromStdString(iss.suggestion));
                    o.insert(QStringLiteral("safe_to_apply"), iss.safeToOfferApply);
                    break;
                }
            }
        }
        arr.append(o);
    }
    root.insert(QStringLiteral("decisions"), arr);

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}

int MainWindow::loadSession() {
    const QString path = sessionFilePath();
    if (path.isEmpty() || !QFileInfo::exists(path)) return 0;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return 0;

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("schema")).toString() != QStringLiteral("proofreader-session-v1"))
        return 0;
    const std::string savedHash = root.value(QStringLiteral("source_sha256")).toString().toStdString();
    if (savedHash.empty() || savedHash != result_.sourceSha256) {
        sessionNotice_ = QString::fromUtf8("提示：检测到文档内容已修改，未恢复旧版审阅会话记录。");
        return 0;
    }

    struct LoadedDecision {
        ReviewDecision::Action action;
        bool hasSuggestion = false;
        std::string suggestion;
        bool safeToApply = false;
    };
    std::unordered_map<std::string, LoadedDecision> loaded;
    const QJsonArray arr = root.value(QStringLiteral("decisions")).toArray();
    for (const QJsonValue& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject o = v.toObject();
        const std::string id = o.value(QStringLiteral("issue_id")).toString().toStdString();
        const QString act = o.value(QStringLiteral("action")).toString();
        if (id.empty()) continue;
        LoadedDecision ld;
        if (act == QStringLiteral("accepted")) ld.action = ReviewDecision::Action::Accepted;
        else if (act == QStringLiteral("added_to_dict")) ld.action = ReviewDecision::Action::AddedToDict;
        else if (act == QStringLiteral("ignored")) ld.action = ReviewDecision::Action::Ignored;
        else continue;
        if (o.contains(QStringLiteral("suggestion"))) {
            ld.hasSuggestion = true;
            ld.suggestion = o.value(QStringLiteral("suggestion")).toString().toStdString();
            ld.safeToApply = o.value(QStringLiteral("safe_to_apply")).toBool(false);
        }
        loaded[id] = std::move(ld);
    }

    int restored = 0;
    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        const auto it = loaded.find(issues_[idx].id);
        if (it != loaded.end()) {
            if (it->second.hasSuggestion && !it->second.suggestion.empty()) {
                issues_[idx].suggestion = it->second.suggestion;
                const bool locOk = (result_.kind == "docx")
                    ? exporter::isPatchLocationSafe(result_.snapshot, issues_[idx])
                    : (issues_[idx].anchor.span.endCp > issues_[idx].anchor.span.startCp);
                if (it->second.safeToApply && locOk) {
                    issues_[idx].safeToOfferApply = true;
                }
                item->setText(3, QString::fromStdString(issues_[idx].suggestion));
            }
            decisionMap_[issues_[idx].id] = it->second.action;
            decisions_.push_back({issues_[idx].id, it->second.action});
            const QString label = it->second.action == ReviewDecision::Action::Accepted ? QString::fromUtf8("已接受") :
                it->second.action == ReviewDecision::Action::Ignored ? QString::fromUtf8("已忽略") :
                QString::fromUtf8("已加入词典");
            item->setText(4, label);
            ++restored;
        }
    }
    issueTree_->setUpdatesEnabled(true);
    if (restored > 0) {
        sessionNotice_ = QString::fromUtf8("已从会话文件恢复 %1 条历史审阅决策。").arg(restored);
    }
    return restored;
}

void MainWindow::onOpenTermDict() {
    TermDictDialog dlg(service_.userTermDictPath(), this);
    if (dlg.exec() == QDialog::Accepted) {
        statusBar()->showMessage(
            QString::fromUtf8("自定义专名词典已保存，将在下次校审时生效"), 4000);
    }
}

void MainWindow::onOpenRuleSettings() {
    RuleSettingsDialog dlg(service_.userRulesOverridePath(),
                           service_.userRulesPackPath(), this);
    if (dlg.exec() == QDialog::Accepted) {
        statusBar()->showMessage(
            QString::fromUtf8("规则包与规则设置已保存，将在下次校审时生效"), 4000);
    }
}

void MainWindow::onOpenModelConfig() {
    ModelConfigDialog dlg(service_.userModelConfigPath(), this);
    if (dlg.exec() == QDialog::Accepted) {
        updateModelStatus();
        statusBar()->showMessage(
            modelAvailable_
                ? QString::fromUtf8("模型包已配置就绪，可点击“全面校审”执行增强检查")
                : QString::fromUtf8("模型配置已保存（当前为本地增强规则模式）"),
            4000);
    }
}

void MainWindow::onOpenBatchReview() {
    const QString docType = docTypeCombo_ ? docTypeCombo_->currentData().toString() : QStringLiteral("all");
    BatchReviewDialog dlg(service_.userDictPath(), service_.userTermDictPath(),
                          service_.userRulesOverridePath(), docType, this);
    connect(&dlg, &BatchReviewDialog::openFileRequested, this, [this, &dlg](const QString& path) {
        if (openDocument(path)) {
            dlg.accept();
            onQuickReview();
        }
    });
    dlg.exec();
}

int MainWindow::acceptAll(bool visibleOnly) {
    if (!hasResult_ || busy_) return 0;
    int count = 0;
    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (visibleOnly && item->isHidden()) continue;
        const int idx = item->data(0, Qt::UserRole).toInt();
        Issue& iss = issues_[idx];
        if (decisionMap_.find(iss.id) != decisionMap_.end()) continue;

        const bool locSafe = (result_.kind == "docx")
            ? exporter::isPatchLocationSafe(result_.snapshot, iss)
            : (iss.anchor.span.endCp > iss.anchor.span.startCp);
        if (locSafe && isLiteralReplacementSuggestion(iss)) {
            iss.safeToOfferApply = true;
        }
        decisionMap_[iss.id] = ReviewDecision::Action::Accepted;
        decisions_.push_back({iss.id, ReviewDecision::Action::Accepted});
        item->setText(4, QString::fromUtf8("已接受"));
        ++count;
    }
    issueTree_->setUpdatesEnabled(true);
    if (count > 0) {
        populatePreview(blocks_, true);
        updateNoticeSummary();
        applyFilters();
        if (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(issues_.size()))
            showIssueCard(issues_[currentIndex_]);
        refreshPreviewHighlights(currentIndex_);
        updateActions();
        saveSession();
    }
    return count;
}

void MainWindow::onAcceptAll() {
    const int beforeLive = liveAppliedCount_;
    const int n = acceptAll(true);
    if (n > 0) {
        const int deltaLive = liveAppliedCount_ - beforeLive;
        statusBar()->showMessage(
            QString::fromUtf8("已全部接受 %1 条建议（预览窗口已实时更新 %2 处修改结果）")
                .arg(n).arg(deltaLive >= 0 ? deltaLive : liveAppliedCount_),
            4500);
    } else {
        statusBar()->showMessage(QString::fromUtf8("当前列表没有待处理的建议"), 2500);
    }
}

int MainWindow::acceptAllSafe() {
    if (!hasResult_ || busy_) return 0;
    int count = 0;
    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        const Issue& iss = issues_[idx];
        const bool safeOk = (result_.kind == "docx")
            ? exporter::isApplySupported(result_.snapshot, iss)
            : (iss.safeToOfferApply && !iss.suggestion.empty() &&
               iss.anchor.span.endCp > iss.anchor.span.startCp);
        if (decisionMap_.find(iss.id) == decisionMap_.end() && safeOk) {
            decisionMap_[iss.id] = ReviewDecision::Action::Accepted;
            decisions_.push_back({iss.id, ReviewDecision::Action::Accepted});
            item->setText(4, QString::fromUtf8("已接受"));
            ++count;
        }
    }
    issueTree_->setUpdatesEnabled(true);
    if (count > 0) {
        populatePreview(blocks_, true);
        updateNoticeSummary();
        applyFilters();
        if (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(issues_.size()))
            showIssueCard(issues_[currentIndex_]);
        refreshPreviewHighlights(currentIndex_);
        updateActions();
        saveSession();
    }
    return count;
}

void MainWindow::onAcceptAllSafe() {
    const int n = acceptAllSafe();
    if (n > 0) {
        statusBar()->showMessage(
            QString::fromUtf8("已批量接受 %1 条安全建议，并在预览窗实时显示修改结果").arg(n), 3500);
    } else {
        statusBar()->showMessage(QString::fromUtf8("没有待处理的可安全回写建议"), 2500);
    }
}

int MainWindow::resetAllDecisions() {
    if (!hasResult_ || busy_ || decisions_.empty()) return 0;
    const int count = static_cast<int>(decisions_.size());
    decisions_.clear();
    decisionMap_.clear();
    sessionNotice_.clear();
    if (originalIssues_.size() == issues_.size()) {
        issues_ = originalIssues_;
    }
    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        item->setText(3, issues_[idx].suggestion.empty()
                             ? QString::fromUtf8("需人工核对")
                             : QString::fromStdString(issues_[idx].suggestion));
        item->setText(4, QString::fromUtf8("待处理"));
    }
    issueTree_->setUpdatesEnabled(true);
    populatePreview(blocks_, true);
    updateNoticeSummary();
    applyFilters();
    if (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(issues_.size()))
        showIssueCard(issues_[currentIndex_]);
    refreshPreviewHighlights(currentIndex_);
    updateActions();
    saveSession();
    return count;
}

void MainWindow::onResetAllDecisions() {
    const int n = resetAllDecisions();
    if (n > 0) {
        statusBar()->showMessage(QString::fromUtf8("已重置全部 %1 条审阅决策，预览已恢复原稿").arg(n), 3500);
    }
}

void MainWindow::onNextPending() {
    const int total = issueTree_->topLevelItemCount();
    if (total == 0) return;
    int startRow = 0;
    const QList<QTreeWidgetItem*> sel = issueTree_->selectedItems();
    if (!sel.isEmpty())
        startRow = issueTree_->indexOfTopLevelItem(sel.first()) + 1;

    for (int step = 0; step < total; ++step) {
        const int r = (startRow + step) % total;
        auto* item = issueTree_->topLevelItem(r);
        if (item->isHidden()) continue;
        const int idx = item->data(0, Qt::UserRole).toInt();
        if (decisionMap_.find(issues_[idx].id) == decisionMap_.end()) {
            issueTree_->setCurrentItem(item);
            issueTree_->scrollToItem(item);
            return;
        }
    }
    statusBar()->showMessage(QString::fromUtf8("当前筛选范围内已无待处理问题"), 2500);
}

void MainWindow::onAccept() {
    const int idx = currentIndex();
    if (idx < 0) return;
    const QString edited = suggestionEdit_->text();
    const bool userEdited = (!edited.isEmpty() && edited != QString::fromStdString(issues_[idx].suggestion));
    if (userEdited) {
        issues_[idx].suggestion = edited.toStdString();
        for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
            auto* item = issueTree_->topLevelItem(i);
            if (item->data(0, Qt::UserRole).toInt() == idx) {
                item->setText(3, edited);
                break;
            }
        }
    }
    const bool locSafe = (result_.kind == "docx")
        ? exporter::isPatchLocationSafe(result_.snapshot, issues_[idx])
        : (issues_[idx].anchor.span.endCp > issues_[idx].anchor.span.startCp);
    if (locSafe && (userEdited || isLiteralReplacementSuggestion(issues_[idx]))) {
        issues_[idx].safeToOfferApply = true;
    }
    recordDecision(issues_[idx], ReviewDecision::Action::Accepted);
    showIssueCard(issues_[idx]);
    const bool appliedNow = (result_.kind == "docx")
        ? exporter::isApplySupported(result_.snapshot, issues_[idx])
        : (issues_[idx].safeToOfferApply && !issues_[idx].suggestion.empty());
    statusBar()->showMessage(
        appliedNow
            ? QString::fromUtf8("已接受修改并在预览窗实时生效（导出修订副本可保存新 DOCX）")
            : QString::fromUtf8("已标记为接受（提示类或跨节点项请在编辑框输入替换词或人工核改）"),
        3500);
}

void MainWindow::onIgnore() {
    const int idx = currentIndex();
    if (idx < 0) return;
    recordDecision(issues_[idx], ReviewDecision::Action::Ignored);
    showIssueCard(issues_[idx]);
    statusBar()->showMessage(QString::fromUtf8("已忽略该问题"), 2500);
}

void MainWindow::onResetIssue() {
    const int idx = currentIndex();
    if (idx < 0 || idx >= static_cast<int>(issues_.size())) return;
    const std::string id = issues_[idx].id;
    if (decisionMap_.find(id) == decisionMap_.end()) return;
    decisionMap_.erase(id);
    decisions_.erase(
        std::remove_if(decisions_.begin(), decisions_.end(),
                       [&](const ReviewDecision& d) { return d.issueId == id; }),
        decisions_.end());
    if (idx < static_cast<int>(originalIssues_.size())) {
        issues_[idx] = originalIssues_[idx];
    }
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (item->data(0, Qt::UserRole).toInt() == idx) {
            item->setText(3, issues_[idx].suggestion.empty()
                                 ? QString::fromUtf8("需人工核对")
                                 : QString::fromStdString(issues_[idx].suggestion));
            item->setText(4, QString::fromUtf8("待处理"));
            break;
        }
    }
    populatePreview(blocks_, true);
    updateNoticeSummary();
    applyFilters();
    showIssueCard(issues_[idx]);
    refreshPreviewHighlights(idx);
    updateActions();
    saveSession();
    statusBar()->showMessage(QString::fromUtf8("已撤销该条决策并恢复原貌"), 2500);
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
    if (ok) {
        showIssueCard(issues_[idx]);
        statusBar()->showMessage(
            QString::fromUtf8("已加入用户词典：%1（%2）").arg(term,
                service_.userDictPath()), 4000);
    } else {
        statusBar()->showMessage(QString::fromUtf8("加入词典失败"), 3000);
    }
}

void MainWindow::onShortcutHelp() {
    QMessageBox::information(
        this,
        QString::fromUtf8("快捷键与操作指南"),
        QString::fromUtf8(
            "<h3>常用快捷键</h3>"
            "<ul>"
            "<li><b>Ctrl + O</b>：打开本地 DOCX / TXT 文档（支持文件直接拖放）</li>"
            "<li><b>F5</b>：快速校审（13 类本地规则 + 错字漏字 + 专名词典 + 全文一致性）</li>"
            "<li><b>Shift + F5</b>：全面校审（已安装本地离线模型包时启用）</li>"
            "<li><b>Alt + ↓</b>：定位下一条待处理问题</li>"
            "<li><b>Alt + A</b>：接受当前选中建议（可先在“建议”输入框内自定义改写）</li>"
            "<li><b>Ctrl + Shift + A</b>：一键全部接受当前列表待处理建议</li>"
            "<li><b>Alt + I</b>：忽略当前问题</li>"
            "<li><b>Alt + Z</b>：撤销/重置当前问题决策</li>"
            "<li><b>Ctrl + S</b>：导出 HTML / JSON 校审报告</li>"
            "<li><b>Ctrl + Shift + S</b>：导出修订后的新 DOCX 副本（原件只读不改动）</li>"
            "<li><b>Ctrl + B</b>：打开文件夹/多文档批量校审</li>"
            "</ul>"));
}

void MainWindow::onAbout() {
    QMessageBox::about(
        this,
        QString::fromUtf8("关于%1").arg(QString::fromUtf8(PROOFREADER_APP_NAME)),
        QString::fromUtf8(
            "<h3 style='margin-bottom:4px;'>%1</h3>"
            "<p style='margin-top:0;color:#475569;'>版本：<b>v%2</b>（构建日期：%3 · 架构：%4）</p>"
            "<p>面向政企与机关公文场景的轻量级、高可靠<b>纯离线智能校审工作台</b>。</p>"
            "<ul>"
            "<li><b>智能本地引擎</b>：内置 13 类规则检测器（涵盖错别字、漏字、否定失当、语义赘余、标点配对、编号连续、文种要素、机构专名与全文一致性）。</li>"
            "<li><b>所见即所得审阅</b>：支持单条编辑改写、一键全部接受及窗口内实时预览修改结果。</li>"
            "<li><b>严格安全红线</b>：100% 本地离线运行，零网络外发；只读解析源文档，仅在确认后写出全新 DOCX 副本。</li>"
            "</ul>"
            "<p style='color:#64748B;font-size:12px;'>开源组件致谢：Qt 5、libzip、Hunspell（详见随附 LICENSES.md）。<br/>"
            "<b>%5</b></p>")
            .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
                 QString::fromUtf8(PROOFREADER_VERSION),
                 QString::fromUtf8(PROOFREADER_BUILD_DATE),
                 QSysInfo::currentCpuArchitecture(),
                 QString::fromUtf8(PROOFREADER_COPYRIGHT)));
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
    previewStyles_ = result.snapshot.styles;
    issues_ = result.issues;
    originalIssues_ = result.issues;
    decisions_.clear();
    decisionMap_.clear();
    sessionNotice_.clear();
    populateIssues(issues_);
    const int restored = loadSession();
    if (restored > 0) {
        applyFilters();
    }
    populatePreview(blocks_, false);
    refreshPreviewHighlights(-1);
    updateNoticeSummary();
    clearCard();
    currentIndex_ = -1;
    statusMode_->setText(QString::fromUtf8("模式：%1 · %2")
        .arg(lastFullMode_ ? QString::fromUtf8("全面") : QString::fromUtf8("快速"),
             QString::fromStdString(result.kind)));
    statusElapsed_->setText(QString::fromUtf8("耗时：%1 ms · 问题 %2").arg(result.elapsedMs)
        .arg(static_cast<qulonglong>(issues_.size())));
    progressBar_->setValue(100);
    statusBar()->showMessage(
        restored > 0
            ? QString::fromUtf8("校审完成，已恢复 %1 条历史决策并同步实时预览").arg(restored)
            : QString::fromUtf8("校审完成，共发现 %1 条候选问题").arg(issues_.size()),
        3500);
    updateActions();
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
