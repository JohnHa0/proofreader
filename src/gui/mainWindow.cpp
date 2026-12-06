// 五区商业化审阅工作台实现（v0.5.0）。
// 核心业务准则：
//   1. 严格分离“自动更正项（Replace / Delete）”与“人工核阅提示项（ReviewOnly）”，
//      绝不将提示说明文字（如“建议统一为…”“删除多余空格”“请补充文号”）写入正文或导出副本；
//   2. 接受建议后在窗口定稿视图中直接完成自动更正（干净正文呈现，可选开启修改留痕或对照原稿）；
//   3. 支持处理后自动跳至下一条待办，DOCX 与 TXT 均可导出干净修订副本，原文件 100% 零改动。
#include "gui/mainWindow.h"
#include "gui/batchAcceptDialog.h"
#include "gui/batchReviewDialog.h"
#include "gui/modelConfigDialog.h"
#include "gui/ruleSettingsDialog.h"
#include "gui/termDictDialog.h"
#include "gui/wordPreviewEdit.h"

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
#include <QFontDatabase>
#include <QFontInfo>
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
#include <QScrollArea>
#include <QSettings>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QToolButton>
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
#include <QTextCodec>
#include <QTextTable>
#include <QTextTableCell>
#include <QTextTableFormat>
#include <QToolBar>
#include <QToolTip>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>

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

QString resolvePreviewFontFamily(const std::string& requestedUtf8, bool preferSans = false) {
    static bool initialized = false;
    static QSet<QString> installedSet;
    static QString cjkSerifFallback;
    static QString cjkSansFallback;
    if (!initialized) {
        initialized = true;
        QFontDatabase db;
        const QStringList fams = db.families();
        for (const QString& f : fams) installedSet.insert(f);
        const QStringList serifCandidates = {
            QString::fromUtf8("Noto Serif CJK SC"),
            QString::fromUtf8("Source Han Serif SC"),
            QString::fromUtf8("Source Han Serif CN"),
            QString::fromUtf8("Songti SC"),
            QString::fromUtf8("SimSun"),
            QString::fromUtf8("AR PL UMing CN"),
            QString::fromUtf8("AR PL UKai CN")
        };
        for (const QString& c : serifCandidates) {
            if (installedSet.contains(c)) { cjkSerifFallback = c; break; }
        }
        const QStringList sansCandidates = {
            QString::fromUtf8("Noto Sans CJK SC"),
            QString::fromUtf8("Source Han Sans SC"),
            QString::fromUtf8("WenQuanYi Micro Hei"),
            QString::fromUtf8("Droid Sans Fallback")
        };
        for (const QString& c : sansCandidates) {
            if (installedSet.contains(c)) { cjkSansFallback = c; break; }
        }
    }

    if (!requestedUtf8.empty()) {
        const QString req = QString::fromStdString(requestedUtf8).trimmed();
        if (installedSet.contains(req)) return req;
        if (req.contains(QString::fromUtf8("黑")) ||
            req.contains(QString::fromUtf8("等线")) ||
            req.contains(QStringLiteral("Sans"), Qt::CaseInsensitive)) {
            if (!cjkSansFallback.isEmpty()) return cjkSansFallback;
        }
        if (req.contains(QString::fromUtf8("宋")) ||
            req.contains(QString::fromUtf8("楷")) ||
            req.contains(QStringLiteral("Serif"), Qt::CaseInsensitive)) {
            if (!cjkSerifFallback.isEmpty()) return cjkSerifFallback;
        }
    }
    if (preferSans && !cjkSansFallback.isEmpty()) return cjkSansFallback;
    if (!cjkSerifFallback.isEmpty()) return cjkSerifFallback;
    if (!cjkSansFallback.isEmpty()) return cjkSansFallback;
    return QApplication::font().family();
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
    resize(1360, 850);
    statusArch_->setText(QString::fromUtf8("架构：%1").arg(
        QSysInfo::currentCpuArchitecture()));
    statusElapsed_->setText(QString::fromUtf8("耗时：-"));
}

QString MainWindow::categoryLabel(const std::string& cat) {
    if (cat == "punctuation") return QString::fromUtf8("标点符号");
    if (cat == "word") return QString::fromUtf8("重复字词");
    if (cat == "typo") return QString::fromUtf8("字词与语病");
    if (cat == "grammar") return QString::fromUtf8("用词与句式");
    if (cat == "format") return QString::fromUtf8("版式与文号");
    if (cat == "date") return QString::fromUtf8("日期表达");
    if (cat == "structure") return QString::fromUtf8("标题结构");
    if (cat == "terminology") return QString::fromUtf8("专名词典");
    if (cat == "spell") return QString::fromUtf8("英文拼写");
    if (cat == "consistency") return QString::fromUtf8("全文一致");
    return QString::fromStdString(cat);
}

QString MainWindow::formatSuggestionColumn(const Issue& iss) {
    if (iss.fixKind == FixKind::Delete && iss.suggestion.empty()) {
        return QString::fromUtf8("[删除该处]");
    }
    if (iss.fixKind == FixKind::ReviewOnly && iss.suggestion.empty()) {
        const QString hint = iss.advisoryHint.empty()
            ? QString::fromUtf8("请人工核对")
            : QString::fromStdString(iss.advisoryHint);
        return QString::fromUtf8("[人工核阅] ") + hint;
    }
    return iss.suggestion.empty()
        ? QString::fromUtf8("[人工核阅]")
        : QString::fromStdString(iss.suggestion);
}

bool MainWindow::isIssueLocationEditable(const Issue& iss) const {
    if (!hasResult_) return false;
    if (result_->kind == "docx") {
        return exporter::isPatchLocationSafe(result_->snapshot, iss);
    }
    return iss.anchor.span.endCp > iss.anchor.span.startCp;
}

bool MainWindow::isIssueAutoApplicable(const Issue& iss) const {
    if (!hasResult_) return false;
    if (iss.fixKind == FixKind::ReviewOnly) return false;
    if (iss.fixKind == FixKind::Replace && iss.suggestion.empty()) return false;
    if (!iss.safeToOfferApply) return false;
    if (result_->kind == "docx") {
        return exporter::isApplySupported(result_->snapshot, iss);
    }
    return iss.anchor.span.endCp > iss.anchor.span.startCp;
}

void MainWindow::buildUi() {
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
        "QTextEdit#wordPreviewEdit { background: transparent; border: 1px solid #CBD5E1; "
        "  border-radius: 8px; padding: 0px; selection-background-color: #BFDBFE; color: #1E293B; }"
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
    actOpen_->setToolTip(QString::fromUtf8("打开本地 .docx 或 .txt 文档（Ctrl+O，支持直接拖入窗口）"));
    bar->addWidget(new QLabel(QString::fromUtf8(" 文种：")));
    docTypeCombo_ = new QComboBox;
    docTypeCombo_->addItem(QString::fromUtf8("通用 (自动)"), "all");
    docTypeCombo_->addItem(QString::fromUtf8("通知"), "notice");
    docTypeCombo_->addItem(QString::fromUtf8("请示"), "request");
    docTypeCombo_->addItem(QString::fromUtf8("报告"), "report");
    docTypeCombo_->addItem(QString::fromUtf8("函"), "letter");
    docTypeCombo_->setToolTip(QString::fromUtf8("选择公文文种以启用对应格式要素检查（R08）"));
    bar->addWidget(docTypeCombo_);

    actQuick_ = bar->addAction(QString::fromUtf8("开始校审 (F5)"));
    actQuick_->setShortcut(QKeySequence(Qt::Key_F5));
    actQuick_->setToolTip(QString::fromUtf8("执行本地 19 类公文规则、错字漏字、文号规范、专名与一致性检查（F5）"));
    actFull_ = bar->addAction(QString::fromUtf8("深度模型校审"));
    actFull_->setShortcut(QKeySequence(Qt::SHIFT + Qt::Key_F5));
    actFull_->setEnabled(false);
    actFull_->setToolTip(QString::fromUtf8("模型未安装（当前为增强规则模式）"));
    actCancel_ = bar->addAction(QString::fromUtf8("取消"));
    actCancel_->setShortcut(QKeySequence(Qt::Key_Escape));
    actCancel_->setEnabled(false);
    bar->addSeparator();
    actExportReport_ = bar->addAction(QString::fromUtf8("导出审阅报告"));
    actExportReport_->setShortcut(QKeySequence::Save);
    actExportReport_->setToolTip(QString::fromUtf8("导出离线 HTML 或 JSON 审阅报告（Ctrl+S）"));
    actExportCopy_ = bar->addAction(QString::fromUtf8("导出更正后文档"));
    actExportCopy_->setShortcut(QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_S));
    actExportCopy_->setToolTip(QString::fromUtf8("将已接受的自动更正写入全新干净文档副本，绝不修改原文件（Ctrl+Shift+S）"));
    bar->addSeparator();
    actTermDict_ = bar->addAction(QString::fromUtf8("专名词典…"));
    actTermDict_->setToolTip(QString::fromUtf8("管理自定义机构名、简称/历史旧称映射及保护词"));
    actRuleSettings_ = bar->addAction(QString::fromUtf8("规则管理…"));
    actRuleSettings_->setToolTip(QString::fromUtf8("查看 19 条内置规则、导入规则包、启停规则或调整严重度"));
    actModelConfig_ = bar->addAction(QString::fromUtf8("模型配置…"));
    actModelConfig_->setToolTip(QString::fromUtf8("安装、校验离线中文纠错（CSC）模型包以启用深度模型校审"));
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

    for (auto* action : {actTermDict_, actRuleSettings_, actModelConfig_}) bar->removeAction(action);
    auto* settingsButton = new QToolButton;
    settingsButton->setText("设置与词典");
    settingsButton->setPopupMode(QToolButton::InstantPopup);
    auto* settingsMenu = new QMenu(settingsButton);
    settingsMenu->addActions({actTermDict_, actRuleSettings_, actModelConfig_});
    settingsButton->setMenu(settingsMenu);
    bar->addWidget(settingsButton);

    // ---- 中央：左(定稿预览+操作卡片) / 右(问题清单) ----
    QSplitter* root = new QSplitter(Qt::Horizontal, this);
    root->setContentsMargins(10, 8, 10, 8);
    root->setHandleWidth(8);

    // (2) 类 Word 多页 A4 仿真预览区与三态工具栏
    QWidget* previewToolbar = new QWidget;
    QVBoxLayout* ptOuter = new QVBoxLayout(previewToolbar);
    ptOuter->setContentsMargins(2, 0, 2, 0);
    ptOuter->setSpacing(4);

    QHBoxLayout* ptTop = new QHBoxLayout;
    ptTop->setContentsMargins(0, 0, 0, 0);
    ptTop->setSpacing(6);

    ptTop->addWidget(new QLabel(QString::fromUtf8("视图：")));
    viewModeCombo_ = new QComboBox;
    viewModeCombo_->setObjectName(QStringLiteral("previewModeCombo"));
    viewModeCombo_->addItem(QString::fromUtf8("审阅视图（显示留痕）"), static_cast<int>(PreviewMode::ReviewMarkup));
    viewModeCombo_->addItem(QString::fromUtf8("定稿净览（无标记）"), static_cast<int>(PreviewMode::CleanFinal));
    viewModeCombo_->addItem(QString::fromUtf8("原稿视图（未修改）"), static_cast<int>(PreviewMode::OriginalRaw));
    viewModeCombo_->setToolTip(QString::fromUtf8(
        "切换文档呈现模式：\n"
        "• 审阅视图：显示待审问题波浪线与已采纳修改留痕（默认推荐）\n"
        "• 定稿净览：隐藏所有标记，所见即导出的干净文档效果\n"
        "• 原稿视图：100% 展示未应用任何修改的原始文稿"));
    ptTop->addWidget(viewModeCombo_);

    inlineDiffChk_ = new QCheckBox(QString::fromUtf8("原词→新词对照"));
    inlineDiffChk_->setObjectName(QStringLiteral("inlineDiffChk"));
    inlineDiffChk_->setChecked(false);
    inlineDiffChk_->setToolTip(QString::fromUtf8(
        "开启后，在审阅视图内以“删除线原词 → 绿底新词”并排对照展示已采纳修改；关闭则直接显示更正后文字配柔和绿底留痕"));
    ptTop->addWidget(inlineDiffChk_);

    showAppliedMarksChk_ = new QCheckBox(QString::fromUtf8("标记已更正位置"));
    showAppliedMarksChk_->setChecked(true);
    showAppliedMarksChk_->setToolTip(QString::fromUtf8(
        "在审阅视图中以柔和浅绿底色与下划线标出已采纳更正之处，悬停可核对原词，点击可撤销"));
    ptTop->addWidget(showAppliedMarksChk_);

    ptTop->addStretch(1);

    prevPageBtn_ = new QPushButton(QString::fromUtf8("‹"));
    prevPageBtn_->setObjectName(QStringLiteral("prevPageBtn"));
    prevPageBtn_->setFixedWidth(28);
    prevPageBtn_->setToolTip(QString::fromUtf8("滚动至上一页"));
    pageInfoLabel_ = new QLabel(QString::fromUtf8("第 1 / 1 页"));
    pageInfoLabel_->setObjectName(QStringLiteral("pageInfoLabel"));
    pageInfoLabel_->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px; font-weight: 500; padding: 0 2px;"));
    nextPageBtn_ = new QPushButton(QString::fromUtf8("›"));
    nextPageBtn_->setObjectName(QStringLiteral("nextPageBtn"));
    nextPageBtn_->setFixedWidth(28);
    nextPageBtn_->setToolTip(QString::fromUtf8("滚动至下一页"));
    ptTop->addWidget(prevPageBtn_);
    ptTop->addWidget(pageInfoLabel_);
    ptTop->addWidget(nextPageBtn_);

    zoomCombo_ = new QComboBox;
    zoomCombo_->setObjectName(QStringLiteral("zoomCombo"));
    for (int pct : {85, 100, 115, 130, 150}) {
        zoomCombo_->addItem(QStringLiteral("%1%").arg(pct), pct);
    }
    zoomCombo_->setCurrentIndex(1);  // 100%
    zoomCombo_->setToolTip(QString::fromUtf8("调整 A4 纸张页面缩放比例（亦支持按住 Ctrl 滚动鼠标滚轮缩放）"));
    ptTop->addWidget(zoomCombo_);
    ptOuter->addLayout(ptTop);

    QHBoxLayout* ptSub = new QHBoxLayout;
    ptSub->setContentsMargins(0, 0, 0, 0);
    ptSub->setSpacing(8);

    previewRevisedChk_ = new QCheckBox(QString::fromUtf8("实时显示修改后结果"));
    previewRevisedChk_->setChecked(true);
    previewRevisedChk_->setStyleSheet(QString::fromUtf8("color: #0F766E; font-size: 12px;"));
    previewRevisedChk_->setToolTip(QString::fromUtf8(
        "开启后实时呈现已采纳修改；取消勾选可一键对照未修改原稿"));
    ptSub->addWidget(previewRevisedChk_);

    showBlockTagsChk_ = new QCheckBox(QString::fromUtf8("显示段落标记"));
    showBlockTagsChk_->setChecked(false);
    showBlockTagsChk_->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 12px;"));
    showBlockTagsChk_->setToolTip(QString::fromUtf8("查看底层段落角色与 XML 块 ID"));
    ptSub->addWidget(showBlockTagsChk_);

    previewAppliedBadge_ = new QLabel;
    previewAppliedBadge_->setVisible(false);
    ptSub->addWidget(previewAppliedBadge_);
    ptSub->addStretch(1);

    openExternalBtn_ = new QPushButton(QString::fromUtf8("用办公软件打开原件"));
    openExternalBtn_->setToolTip(QString::fromUtf8("调用系统默认 WPS / LibreOffice 打开原文档对照版式"));
    openExternalBtn_->setEnabled(false);
    ptSub->addWidget(openExternalBtn_);
    ptOuter->addLayout(ptSub);

    previewToolbar->setToolTip(QString::fromUtf8("点击纸面高亮问题可反向定位右侧卡片；按住 Ctrl + 滚轮可缩放页面"));
    connect(viewModeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onViewModeComboChanged);
    connect(previewRevisedChk_, &QCheckBox::toggled, this, &MainWindow::onTogglePreviewRevised);
    connect(showAppliedMarksChk_, &QCheckBox::toggled, this, &MainWindow::onToggleAppliedMarks);
    connect(inlineDiffChk_, &QCheckBox::toggled, this, &MainWindow::onToggleInlineDiff);
    connect(showBlockTagsChk_, &QCheckBox::toggled, this, &MainWindow::onToggleBlockTags);
    connect(zoomCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onZoomComboChanged);
    connect(prevPageBtn_, &QPushButton::clicked, this, &MainWindow::onPrevPage);
    connect(nextPageBtn_, &QPushButton::clicked, this, &MainWindow::onNextPage);
    connect(openExternalBtn_, &QPushButton::clicked, this, &MainWindow::onOpenExternal);

    previewEdit_ = new WordPreviewEdit;
    QFont previewFont = previewEdit_->font();
    previewFont.setFamily(resolvePreviewFontFamily(std::string(), false));
    previewFont.setPointSize(11);
    previewEdit_->setFont(previewFont);
    previewEdit_->viewport()->setMouseTracking(true);
    previewEdit_->viewport()->installEventFilter(this);
    connect(previewEdit_, &WordPreviewEdit::pageStatsChanged,
            this, &MainWindow::onPageStatsChanged);
    connect(previewEdit_, &WordPreviewEdit::zoomPercentChanged, this, [this](int pct) {
        if (zoomCombo_) {
            QSignalBlocker b(zoomCombo_);
            int bestIdx = -1;
            for (int i = 0; i < zoomCombo_->count(); ++i) {
                if (zoomCombo_->itemData(i).toInt() == pct) { bestIdx = i; break; }
            }
            if (bestIdx >= 0) zoomCombo_->setCurrentIndex(bestIdx);
            else zoomCombo_->setEditText(QStringLiteral("%1%").arg(pct));
        }
        if (!blocks_.empty()) {
            populatePreview(blocks_, true);
            refreshPreviewHighlights(currentIndex_);
        } else {
            previewEdit_->rebuildPages();
        }
    });

    // (4) 问题详情与更正操作卡片
    QGroupBox* card = new QGroupBox(QString::fromUtf8("问题详情与更正操作"));
    QGridLayout* cg = new QGridLayout(card);
    cg->setSpacing(8);
    originalEdit_ = new QLineEdit;
    originalEdit_->setAccessibleName("问题原文");
    originalEdit_->setReadOnly(true);
    originalEdit_->setPlaceholderText(QString::fromUtf8("原文片段（点击文档高亮或右侧列表定位）"));
    originalEdit_->setStyleSheet(QString::fromUtf8("background: #FEF2F2; color: #991B1B;"));
    suggestionEdit_ = new QLineEdit;
    suggestionEdit_->setAccessibleName("编辑更正文字");
    suggestionEdit_->setReadOnly(true);
    suggestionEdit_->setPlaceholderText(QString::fromUtf8("修改建议（自动更正目标文字，可直接编辑后点接受）"));
    suggestionEdit_->setStyleSheet(QString::fromUtf8("background: #F0FDF4; color: #166534; font-weight: 500;"));
    explainLabel_ = new QLabel;
    explainLabel_->setTextFormat(Qt::PlainText);
    explainLabel_->setWordWrap(true);
    explainLabel_->setStyleSheet("color:#334155;");
    sourceLabel_ = new QLabel;
    sourceLabel_->setTextFormat(Qt::PlainText);
    sourceLabel_->setWordWrap(true);
    sourceLabel_->setStyleSheet("color:#64748B; font-size:12px;");

    acceptBtn_ = new QPushButton(QString::fromUtf8("接受更正 (Alt+A)"));
    acceptBtn_->setObjectName(QStringLiteral("primaryBtn"));
    acceptBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_A));

    cardAcceptAllBtn_ = new QPushButton(QString::fromUtf8("一键全部更正"));
    cardAcceptAllBtn_->setObjectName(QStringLiteral("successBtn"));
    cardAcceptAllBtn_->setToolTip(QString::fromUtf8(
        "自动更正当前列表全部可替换/可删除问题，正文中直接呈现干净修改后结果（人工核阅提示项保留待核，绝不误写入说明词）"));

    ignoreBtn_ = new QPushButton(QString::fromUtf8("忽略 (Alt+I)"));
    ignoreBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_I));

    resetIssueBtn_ = new QPushButton(QString::fromUtf8("撤销更正 (Alt+Z)"));
    resetIssueBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_Z));
    resetIssueBtn_->setToolTip(QString::fromUtf8("撤销本条更正或忽略操作，恢复原文片段"));

    addDictBtn_ = new QPushButton(QString::fromUtf8("加入白名单"));

    autoNextChk_ = new QCheckBox(QString::fromUtf8("处理后自动下一条"));
    autoNextChk_->setChecked(true);
    autoNextChk_->setStyleSheet(QString::fromUtf8("color: #475569; font-size: 12px;"));
    autoNextChk_->setToolTip(QString::fromUtf8("点击“接受”或“忽略”后自动选中并定位下一条待处理问题"));

    acceptBtn_->setEnabled(false);
    cardAcceptAllBtn_->setEnabled(false);
    ignoreBtn_->setEnabled(false);
    resetIssueBtn_->setEnabled(false);
    addDictBtn_->setEnabled(false);

    cg->addWidget(new QLabel(QString::fromUtf8("问题原文")), 0, 0);
    cg->addWidget(originalEdit_, 0, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("更正为")), 1, 0);
    cg->addWidget(suggestionEdit_, 1, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("规则说明")), 2, 0);
    cg->addWidget(explainLabel_, 2, 1);
    cg->addWidget(new QLabel(QString::fromUtf8("规则来源")), 3, 0);
    cg->addWidget(sourceLabel_, 3, 1);
    QWidget* btnRow = new QWidget;
    QGridLayout* bl = new QGridLayout(btnRow);
    bl->setContentsMargins(0, 2, 0, 0);
    bl->setSpacing(8);
    bl->addWidget(acceptBtn_, 0, 0);
    bl->addWidget(ignoreBtn_, 0, 1);
    bl->addWidget(resetIssueBtn_, 0, 2);
    // Bulk actions live beside the list; keep the detail card focused on one issue.
    cardAcceptAllBtn_->hide();
    bl->addWidget(addDictBtn_, 1, 0);
    bl->addWidget(autoNextChk_, 1, 1, 1, 2);
    contextLabel_ = new QLabel;
    contextLabel_->setTextFormat(Qt::PlainText);
    contextLabel_->setWordWrap(true);
    contextLabel_->setStyleSheet("color:#475569; padding:3px; background:#F8FAFC;");
    contextLabel_->setAccessibleName("问题所在上下文");
    cg->addWidget(contextLabel_, 4, 0, 1, 2);
    cg->addWidget(btnRow, 5, 0, 1, 2);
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

    // (3) 右侧双轨问题清单与批量操作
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
    searchEdit_->setPlaceholderText(QString::fromUtf8("搜索原文、更正词或说明…"));
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setObjectName("issueSearch");
    searchEdit_->setAccessibleName("搜索校审问题");
    auto* focusSearch = new QAction(this);
    focusSearch->setShortcut(QKeySequence::Find);
    addAction(focusSearch);
    connect(focusSearch, &QAction::triggered, searchEdit_, QOverload<>::of(&QLineEdit::setFocus));
    auto* searchRow = new QHBoxLayout;
    searchRow->addWidget(searchEdit_, 1);
    auto* clearFilters = new QPushButton("清除筛选");
    clearFilters->setObjectName("clearFilters");
    searchRow->addWidget(clearFilters);
    rv->addLayout(searchRow);
    auto* groupRow = new QHBoxLayout;
    groupFilter_ = new QComboBox;
    groupFilter_->setObjectName("issueGroup");
    groupFilter_->setMinimumContentsLength(8);
    groupFilter_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    groupFilter_->addItem("全部建议", "all");
    groupFilter_->setToolTip("按同一规则、原文和修改建议聚合；逐条定位查看上下文后，可处理本组");
    groupRow->addWidget(groupFilter_, 1);
    acceptGroupBtn_ = new QPushButton("接受本组");
    ignoreGroupBtn_ = new QPushButton("忽略本组");
    groupRow->addWidget(acceptGroupBtn_);
    groupRow->addWidget(ignoreGroupBtn_);
    rv->addLayout(groupRow);
    connect(groupFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onFilterChanged);
    connect(acceptGroupBtn_, &QPushButton::clicked, this, [this]() {
        if (groupFilter_->currentIndex() > 0) {
            const int accepted = acceptAll(true);
            statusBar()->showMessage(QString("本组已接受 %1 处；人工核阅与重叠项保留待处理").arg(accepted), 6000);
        }
    });
    connect(ignoreGroupBtn_, &QPushButton::clicked, this, [this]() { ignoreVisibleGroup(); });
    connect(clearFilters, &QPushButton::clicked, this, [this]() {
        QSignalBlocker severity(sevFilter_), category(catFilter_), state(stateFilter_), query(searchEdit_), group(groupFilter_);
        sevFilter_->setCurrentIndex(0);
        catFilter_->setCurrentIndex(0);
        stateFilter_->setCurrentIndex(0);
        searchEdit_->clear();
        groupFilter_->setCurrentIndex(0);
        applyFilters();
    });

    QWidget* batchRow = new QWidget;
    QGridLayout* batchLay = new QGridLayout(batchRow);
    batchLay->setContentsMargins(0, 0, 0, 0);
    batchLay->setSpacing(6);
    acceptAllBtn_ = new QPushButton(QString::fromUtf8("批量采纳建议…"));
    acceptAllBtn_->setObjectName(QStringLiteral("successBtn"));
    acceptAllBtn_->setToolTip(QString::fromUtf8(
        "打开人在环路分级预览清单（Ctrl+Shift+A）：默认仅勾选高确定性规则，模型与表达建议可逐项核对勾选后再应用"));
    acceptAllBtn_->setEnabled(false);

    acceptAllSafeBtn_ = new QPushButton(QString::fromUtf8("采纳高置信项"));
    acceptAllSafeBtn_->setToolTip(QString::fromUtf8(
        "仅批量采纳高确定性规则（重复标点字词、发文字号、多余空格、计量单位、专名映射与高频确定错字），不动模型猜测项"));
    acceptAllSafeBtn_->setEnabled(false);

    resetAllBtn_ = new QPushButton(QString::fromUtf8("全部撤销"));
    resetAllBtn_->setToolTip(QString::fromUtf8("撤销当前文档全部更正与审阅状态，100% 恢复原始文稿"));
    resetAllBtn_->setEnabled(false);

    nextPendingBtn_ = new QPushButton(QString::fromUtf8("下一待办 (Alt+↓)"));
    nextPendingBtn_->setShortcut(QKeySequence(Qt::ALT + Qt::Key_Down));
    nextPendingBtn_->setEnabled(false);

    batchLay->addWidget(acceptAllBtn_, 0, 0);
    batchLay->addWidget(acceptAllSafeBtn_, 0, 1);
    batchLay->addWidget(resetAllBtn_, 1, 0);
    batchLay->addWidget(nextPendingBtn_, 1, 1);
    rv->addWidget(batchRow);
    connect(acceptAllBtn_, &QPushButton::clicked, this, &MainWindow::onOpenBatchAcceptDialog);
    connect(acceptAllSafeBtn_, &QPushButton::clicked, this, &MainWindow::onAcceptAllSafe);
    connect(resetAllBtn_, &QPushButton::clicked, this, &MainWindow::onResetAllDecisions);
    connect(nextPendingBtn_, &QPushButton::clicked, this, &MainWindow::onNextPending);

    // 历史会话显式询问恢复条（人在环路：绝不未经确认静默改写原稿）
    sessionBanner_ = new QWidget;
    sessionBanner_->setObjectName(QStringLiteral("sessionRestoreBanner"));
    sessionBanner_->setStyleSheet(QStringLiteral(
        "QWidget#sessionRestoreBanner { background: #FFFBEB; border: 1px solid #FCD34D; border-radius: 6px; }"));
    QHBoxLayout* sbLay = new QHBoxLayout(sessionBanner_);
    sbLay->setContentsMargins(8, 5, 8, 5);
    sbLay->setSpacing(6);
    sessionBannerLabel_ = new QLabel;
    sessionBannerLabel_->setWordWrap(true);
    sessionBannerLabel_->setStyleSheet(QStringLiteral("color: #92400E; font-size: 12px; background: transparent; border: none;"));
    restoreSessionBtn_ = new QPushButton(QString::fromUtf8("恢复上次进度"));
    restoreSessionBtn_->setObjectName(QStringLiteral("restoreSessionBtn"));
    restoreSessionBtn_->setToolTip(QString::fromUtf8("恢复同一文档上次保存的已接受/已忽略审阅记录"));
    dismissSessionBtn_ = new QPushButton(QString::fromUtf8("全新审阅"));
    dismissSessionBtn_->setObjectName(QStringLiteral("dismissSessionBtn"));
    dismissSessionBtn_->setToolTip(QString::fromUtf8("保持当前原稿不变，从头开始人工审阅"));
    sbLay->addWidget(sessionBannerLabel_, 1);
    sbLay->addWidget(restoreSessionBtn_);
    sbLay->addWidget(dismissSessionBtn_);
    sessionBanner_->setVisible(false);
    rv->addWidget(sessionBanner_);
    connect(restoreSessionBtn_, &QPushButton::clicked, this, &MainWindow::restoreSavedSession);
    connect(dismissSessionBtn_, &QPushButton::clicked, this, &MainWindow::dismissSavedSession);

    noticeLabel_ = new QLabel(QString::fromUtf8("请打开或拖入公文开始智能校审。"));
    noticeLabel_->setWordWrap(true);
    noticeLabel_->setTextFormat(Qt::PlainText);
    noticeLabel_->setStyleSheet(QString::fromUtf8(
        "background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 6px; "
        "padding: 6px 10px; color: #334155; font-size: 12px;"));
    auto* noticeScroll = new QScrollArea;
    noticeScroll->setWidgetResizable(true);
    noticeScroll->setFrameShape(QFrame::NoFrame);
    noticeScroll->setMaximumHeight(110);
    noticeScroll->setWidget(noticeLabel_);
    rv->addWidget(noticeScroll);
    connect(stateFilter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onFilterChanged);
    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::onFilterChanged);

    issueTree_ = new QTreeWidget;
    issueTree_->setAlternatingRowColors(true);
    issueTree_->setAccessibleName("校审问题列表");
    issueTree_->setTextElideMode(Qt::ElideRight);
    issueTree_->setHeaderLabels(QStringList()
        << QString::fromUtf8("级别") << QString::fromUtf8("类别")
        << QString::fromUtf8("问题原文") << QString::fromUtf8("更正结果 / 核阅提示")
        << QString::fromUtf8("状态"));
    issueTree_->setRootIsDecorated(false);
    issueTree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    issueTree_->setSelectionMode(QAbstractItemView::SingleSelection);
    issueTree_->header()->setStretchLastSection(true);
    issueTree_->setColumnWidth(0, 52);
    issueTree_->setColumnWidth(1, 82);
    issueTree_->setColumnWidth(2, 110);
    issueTree_->setColumnWidth(3, 145);
    resultCount_ = new QLabel("问题清单 · 等待校审");
    rv->addWidget(resultCount_);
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
    root->setSizes({720, 540});
    setCentralWidget(root);

    // ---- (5) 状态栏 ----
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
    statusVersion_->setToolTip(statusVersion_->toolTip() + "\n" + statusArch_->text());
    statusArch_->hide();
    statusBar()->addPermanentWidget(statusVersion_);
}

void MainWindow::buildMenus() {
    QMenu* fileMenu = menuBar()->addMenu(QString::fromUtf8("文件(&F)"));
    fileMenu->addAction(actOpen_);
    fileMenu->addAction(actBatchReview_);
    fileMenu->addAction(QString::fromUtf8("用默认办公软件打开原件(&E)"), this, &MainWindow::onOpenExternal);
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
    actMenuAcceptAll_ = reviewMenu->addAction(QString::fromUtf8("批量采纳建议（分级预览）(&A)…"),
                                              this, &MainWindow::onOpenBatchAcceptDialog);
    actMenuAcceptAll_->setShortcut(QKeySequence(Qt::CTRL + Qt::SHIFT + Qt::Key_A));
    actMenuAcceptSafe_ = reviewMenu->addAction(QString::fromUtf8("仅采纳高置信规则项(&S)"),
                                               this, &MainWindow::onAcceptAllSafe);
    actMenuResetAll_ = reviewMenu->addAction(QString::fromUtf8("全部撤销更正(&R)"),
                                             this, &MainWindow::onResetAllDecisions);

    QMenu* cfgMenu = menuBar()->addMenu(QString::fromUtf8("词典与规则(&C)"));
    cfgMenu->addAction(actTermDict_);
    cfgMenu->addAction(actRuleSettings_);
    cfgMenu->addAction(actModelConfig_);

    QMenu* viewMenu = menuBar()->addMenu(QString::fromUtf8("视图(&V)"));
    actViewRevised_ = viewMenu->addAction(QString::fromUtf8("实时显示更正后正文"));
    actViewRevised_->setCheckable(true);
    actViewRevised_->setChecked(true);
    connect(actViewRevised_, &QAction::toggled, previewRevisedChk_, &QCheckBox::setChecked);
    connect(previewRevisedChk_, &QCheckBox::toggled, actViewRevised_, &QAction::setChecked);

    actViewMarks_ = viewMenu->addAction(QString::fromUtf8("标记已更正位置（柔和绿底留痕）"));
    actViewMarks_->setCheckable(true);
    actViewMarks_->setChecked(true);
    connect(actViewMarks_, &QAction::toggled, showAppliedMarksChk_, &QCheckBox::setChecked);
    connect(showAppliedMarksChk_, &QCheckBox::toggled, actViewMarks_, &QAction::setChecked);

    actViewInlineDiff_ = viewMenu->addAction(QString::fromUtf8("行内显示“原词→新词”修订对照"));
    actViewInlineDiff_->setCheckable(true);
    actViewInlineDiff_->setChecked(false);
    connect(actViewInlineDiff_, &QAction::toggled, inlineDiffChk_, &QCheckBox::setChecked);
    connect(inlineDiffChk_, &QCheckBox::toggled, actViewInlineDiff_, &QAction::setChecked);

    actViewTags_ = viewMenu->addAction(QString::fromUtf8("显示段落/ID 结构标记"));
    actViewTags_->setCheckable(true);
    actViewTags_->setChecked(false);
    connect(actViewTags_, &QAction::toggled, showBlockTagsChk_, &QCheckBox::setChecked);
    connect(showBlockTagsChk_, &QCheckBox::toggled, actViewTags_, &QAction::setChecked);

    QMenu* helpMenu = menuBar()->addMenu(QString::fromUtf8("帮助(&H)"));
    QAction* actHelp = helpMenu->addAction(QString::fromUtf8("快捷键与业务说明(&K)"), this, &MainWindow::onShortcutHelp);
    actHelp->setShortcut(QKeySequence::HelpContents);
    helpMenu->addSeparator();
    helpMenu->addAction(QString::fromUtf8("关于公文智能校审系统(&A)…"), this, &MainWindow::onAbout);
}

void MainWindow::renderWelcomeGuide() {
    previewEdit_->clear();
    previewEdit_->setPageChrome(QString(), QString(), true);
    previewEdit_->setLayoutMarkers({}, {});
    previewAppliedBadge_->setVisible(false);
    previewEdit_->setHtml(QString::fromUtf8(
        "<div style='margin: 18px 12px; color: #1E293B; line-height: 1.75;'>"
        "<h2 style='color: #1E3A8A; margin-bottom: 4px;'>%1 <span style='font-size: 13px; color: #2563EB;'>v%2</span></h2>"
        "<p style='color: #64748B; margin-top: 0;'>人在环路分级审阅 · 类 Word 多页 A4 纸张视图 · 100% 离线零外发 · 原件零改动</p>"
        "<hr style='border: none; border-top: 1px solid #E2E8F0; margin: 14px 0;'/>"
        "<h3 style='color: #0F172A; margin-bottom: 6px;'>人在环路标准校审流程</h3>"
        "<ol style='margin-top: 4px; padding-left: 20px;'>"
        "<li><b>导入文稿</b>：点击<b>“打开文档…”</b>（<code>Ctrl+O</code>），或直接把 <code>.docx</code> / <code>.txt</code> 文件拖入窗口，即可以类 Word 多页 A4 纸张视图浏览版面。</li>"
        "<li><b>运行校审（零自动改写）</b>：按 <code>F5</code> 执行快速规则校审，按 <code>Shift+F5</code> 执行规则 + 轻量模型联合校审。校审结束正文<b>100% 保持原稿</b>并标出问题下划线，您可逐条核对接受（<code>Alt+A</code>），或通过<b>“批量采纳建议…”</b>按置信度分级勾选确认。</li>"
        "<li><b>灵活视图对照与导出定稿</b>：支持在<b>审阅留痕视图</b>（含柔和绿底与“原词→新词”行内对照两种样式）、<b>定稿净览</b>与<b>原稿视图</b>间自由切换，确认无误后点击<b>“导出更正后文档”</b>生成干净副本。</li>"
        "</ol>"
        "<h3 style='color: #0F172A; margin-bottom: 6px;'>内置 19 类精悍本地校审规则 + 轻量 INT8 模型协同</h3>"
        "<ul style='margin-top: 4px; padding-left: 20px; color: #334155;'>"
        "<li><b>字词错漏与公文语病（R03/R13/R17 + ONNX INT8）</b>：同音形近错别字与成语、核心专名/四字格漏字、双重否定失当、句式杂糅，配合 5～36MB 离线模型与混淆集守卫。</li>"
        "<li><b>用词与句式（R19＋上下文复核）</b>：动宾搭配、关联词关系、语义重复、主语结构及夹入字符核查。</li>"
        "<li><b>公文文号、数值与单位规范（R04/R05/R14/R15/R18）</b>：发文字号六角括号<code>〔〕</code>归一、百分数区间补齐、法定计量单位与常见缩写大小写规范。</li>"
        "<li><b>标点、层级与全文一致性（R01/R02/R06–R12/R16）</b>：重复标点、错配括号修复、多级标题跳号修正、专名词典及全文一致性核查。</li>"
        "</ul>"
        "<p style='margin-top: 18px; color: #94A3B8; font-size: 12px;'>%3</p>"
        "</div>")
        .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
             QString::fromUtf8(PROOFREADER_VERSION),
             QString::fromUtf8(PROOFREADER_COPYRIGHT)));
    previewEdit_->rebuildPages();
}

void MainWindow::onOpen() {
    const QString file = QFileDialog::getOpenFileName(
        this, QString::fromUtf8("打开文档"), QString(),
        QString::fromUtf8("文档 (*.docx *.txt);;DOCX (*.docx);;文本 (*.txt);;所有文件 (*)"));
    if (file.isEmpty()) return;
    requestOpenDocument(file);
}

bool MainWindow::openDocument(const QString& file) {
    if (busy_ || !QFileInfo(file).isFile()) return false;
    DocumentReader quickReader(AppConfig::resolve().securityLimits());
    if (!quickReader.load(file.toStdString())) {
        statusBar()->showMessage("无法打开文档：" + QString::fromStdString(quickReader.lastError()), 8000);
        return false;
    }
    adoptDocument(file, quickReader.snapshot());
    return true;
}

void MainWindow::requestOpenDocument(const QString& file, bool reviewAfter) {
    if (busy_) return;
    opening_ = true;
    openCancelled_ = false;
    setBusy(true);
    progressBar_->setRange(0, 0);
    statusBar()->showMessage("正在读取文档…");
    struct Load { DocumentSnapshot snapshot; QString error; };
    const auto limits = AppConfig::resolve().securityLimits();
    auto* watcher = new QFutureWatcher<Load>(this);
    connect(watcher, &QFutureWatcher<Load>::finished, this, [this, watcher, file, reviewAfter]() {
        const auto loaded = watcher->result();
        watcher->deleteLater();
        opening_ = false;
        progressBar_->setRange(0, 100);
        setBusy(false);
        if (openCancelled_) { statusBar()->showMessage("已取消打开，原审阅结果保留", 5000); return; }
        if (!loaded.error.isEmpty()) { statusBar()->showMessage("无法打开文档：" + loaded.error, 8000); return; }
        adoptDocument(file, loaded.snapshot);
        if (reviewAfter) onQuickReview();
    });
    watcher->setFuture(QtConcurrent::run([file, limits]() {
        DocumentReader reader(limits);
        Load loaded;
        if (!reader.load(file.toStdString())) loaded.error = QString::fromStdString(reader.lastError());
        else loaded.snapshot = reader.snapshot();
        return loaded;
    }));
}

void MainWindow::adoptDocument(const QString& file, const DocumentSnapshot& snap) {
    QSignalBlocker searchReset(searchEdit_), severityReset(sevFilter_), stateReset(stateFilter_);
    searchEdit_->clear(); sevFilter_->setCurrentIndex(0); stateFilter_->setCurrentIndex(0);
    filePath_ = QFileInfo(file).absoluteFilePath();
    setWindowTitle(appWindowTitle(QFileInfo(file).fileName()));
    hasResult_ = false;
    result_ = std::make_shared<ReviewResult>();
    noticeLabel_->setText(QString::fromUtf8("文档已加载，点击工具栏“开始校审 (F5)”执行智能检查。"));
    blocks_.clear();
    previewStyles_.clear();
    issues_.clear();
    originalIssues_.clear();
    decisions_.clear();
    decisionMap_.clear();
    pendingSessionCount_ = 0;
    updateSessionBanner();
    sessionNotice_.clear();
    blockTextStartU16_.clear();
    blockIndexById_.clear();
    issueU16Spans_.clear();
    currentIndex_ = -1;
    liveAppliedCount_ = 0;
    previewEdit_->clear();
    previewAppliedBadge_->setVisible(false);
    issueTree_->clear();
    populateGroups();
    catFilter_->clear();
    catFilter_->addItem(QString::fromUtf8("全部"), "all");
    clearCard();

    {
        blocks_ = snap.blocks;
        previewStyles_ = snap.styles;
        populatePreview(blocks_, false);
        statusMode_->setText(QString::fromUtf8("已加载：%1").arg(QFileInfo(file).fileName()));
        statusBar()->showMessage(QString::fromUtf8("文档已预览，点击“开始校审”或按 F5 开始检查"), 4000);
    }
    updateActions();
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
    if (opening_) { openCancelled_ = true; statusBar()->showMessage("正在结束读取，原审阅结果将保留…"); return; }
    if (!service_.isRunning()) return;
    service_.cancel();
    statusBar()->showMessage(QString::fromUtf8("正在取消…"), 2000);
}

exporter::ReportMeta MainWindow::reportMeta() const {
    exporter::ReportMeta meta;
    meta.sourcePath = result_->file;
    meta.fileSha256 = result_->sourceSha256;
    meta.kind = result_->kind;
    meta.hasModel = result_->modelUsed;
    meta.runMode = result_->modelUsed ? "rules+model" : "rules";
    meta.modelPackVersion = result_->modelUsed
        ? (result_->modelId + (result_->modelVersion.empty() ? "" : ("-" + result_->modelVersion)))
        : "";
    meta.rulesPackVersion = result_->rulesPackVersion;
    meta.softwareVersion = PROOFREADER_VERSION;
    meta.platformArch = QSysInfo::currentCpuArchitecture().toStdString();
    meta.generatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    meta.checkScope = "正文/标题/表格文本（按各规则范围检查）";
    meta.uncheckedStructures = exporter::collectUncheckedStructures(result_->snapshot);
    meta.warnings = result_->warnings;
    for (const auto& d : decisions_)
        meta.reviewStates[d.issueId] = d.action == ReviewDecision::Action::Accepted ? "accepted" :
            d.action == ReviewDecision::Action::Ignored ? "ignored" : "added_to_dict";
    return meta;
}

ReviewExportJob MainWindow::exportJob() const {
    return {result_, issues_, decisionMap_, reportMeta()};
}

bool MainWindow::exportReport(const QString& path, QString& error) const {
    if (!hasResult_ || busy_) { error = "请先完成校审"; return false; }
    return exportJob().saveReport(path, error);
}

exporter::WriteResult MainWindow::exportCopy(const QString& path) const {
    if (!hasResult_ || busy_) { exporter::WriteResult r; r.error = "请先完成校审"; return r; }
    return exportJob().saveDocx(path);
}

bool MainWindow::exportTxtCopy(const QString& path, int* applied, QString* error) const {
    if (!hasResult_ || busy_) { if (error) *error = "请先完成校审"; return false; }
    return exportJob().saveTxt(path, applied, error);
}

void MainWindow::onExportReport() {
    QString filter = "HTML 报告 (*.html)";
    QString path = QFileDialog::getSaveFileName(this, "导出审阅报告", filePath_ + ".report.html",
        "HTML 报告 (*.html);;JSON 报告 (*.json)", &filter);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += filter.startsWith("JSON") ? ".json" : ".html";
    requestExport(path, true);
}

void MainWindow::onExportCopy() {
    if (result_->kind == "txt") {
        QString path = QFileDialog::getSaveFileName(
            this, QString::fromUtf8("导出更正后文本副本"),
            QFileInfo(filePath_).absolutePath() + "/" + QFileInfo(filePath_).completeBaseName() + "_校订.txt",
            QString::fromUtf8("文本文件 (*.txt)"), nullptr, QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty()) return;
        if (!path.endsWith(".txt", Qt::CaseInsensitive)) path += ".txt";
        requestExport(path, false);
        return;
    }

    QString path = QFileDialog::getSaveFileName(this, "导出更正后 Word 副本",
        QFileInfo(filePath_).absolutePath() + "/" + QFileInfo(filePath_).completeBaseName() + "_校订.docx",
        "Word 文档 (*.docx)", nullptr, QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) return;
    if (!path.endsWith(".docx", Qt::CaseInsensitive)) path += ".docx";
    requestExport(path, false);
}

void MainWindow::requestExport(const QString& path, bool report) {
    if (!hasResult_ || busy_) return;
    auto job = std::make_shared<ReviewExportJob>(exportJob());
    exporting_ = true;
    setBusy(true);
    actCancel_->setEnabled(false);
    progressBar_->setRange(0, 0);
    statusBar()->showMessage("正在保存" + QString(report ? "审阅报告…" : "修订副本…"));
    auto* watcher = new QFutureWatcher<exporter::WriteResult>(this);
    connect(watcher, &QFutureWatcher<exporter::WriteResult>::finished, this, [this, watcher, path, report]() {
        const auto result = watcher->result();
        watcher->deleteLater();
        exporting_ = false;
        progressBar_->setRange(0, 100);
        setBusy(false);
        onIssueSelectionChanged();
        if (!result.ok) { statusBar()->showMessage("保存失败：" + QString::fromStdString(result.error), 10000); return; }
        progressBar_->setValue(100);
        statusBar()->showMessage(report ? ("审阅报告已保存：" + path) :
            QString("修订副本已保存：应用 %1 处，跳过 %2 处 · %3").arg(result.applied).arg(result.skipped).arg(path), 10000);
    });
    watcher->setFuture(QtConcurrent::run([job, path, report]() {
        exporter::WriteResult result;
        if (report) {
            QString error;
            result.ok = job->saveReport(path, error);
            result.error = error.toStdString();
        } else if (job->result_->kind == "txt") {
            QString error;
            result.ok = job->saveTxt(path, &result.applied, &error);
            result.error = error.toStdString();
        } else result = job->saveDocx(path);
        return result;
    }));
}

void MainWindow::updateModelStatus() {
    const auto config = service_.activeModelConfig();
    const auto generation = ++modelProbeGeneration_;
    modelAvailable_ = false;
    statusModel_->setText("引擎：规则可用 · 正在检查模型");
    updateActions();
    struct Status {
        bool available = false;
        std::string id;
        std::string reason;
        bool hasContext = false;
        bool contextOk = false;
        std::string contextId;
    };
    auto* watcher = new QFutureWatcher<Status>(this);
    connect(watcher, &QFutureWatcher<Status>::finished, this, [this, watcher, generation]() {
        const auto status = watcher->result();
        watcher->deleteLater();
        if (generation != modelProbeGeneration_) return;
        modelAvailable_ = status.available;
        statusModel_->setText(status.available ? ("引擎：规则 + " + QString::fromStdString(status.id)) : "引擎：19类本地增强规则");
        if (status.available) {
            QString ctxTip;
            if (status.hasContext) {
                ctxTip = status.contextOk
                    ? QString::fromUtf8(" + 上下文复核 (%1)").arg(QString::fromStdString(status.contextId))
                    : QString::fromUtf8("（注：配套上下文模型未就绪，表达规则仍生效）");
            }
            actFull_->setToolTip(QString::fromUtf8("执行规则与本地模型校审（Shift+F5） · %1%2")
                .arg(QString::fromStdString(status.id), ctxTip));
        } else {
            actFull_->setToolTip("模型未就绪：" + QString::fromStdString(status.reason) + "；可在设置与词典中配置");
        }
        updateActions();
    });
    watcher->setFuture(QtConcurrent::run([config]() {
        Status st;
        auto backend = makeConfiguredModelBackend(config);
        st.available = backend->available();
        st.id = backend->modelId();
        st.reason = backend->unavailableReason();
        const auto ctxPath = resolveContextModelPack(config);
        if (st.available && !ctxPath.empty()) {
            st.hasContext = true;
            auto ctx = makeCscBackend(ctxPath, OnnxRuntimeOptions{config.threads});
            st.contextOk = ctx->available();
            st.contextId = ctx->modelId();
        }
        return st;
    }));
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
    bool hasCorrectablePending = false;
    bool hasPending = false;
    if (hasResult_) {
        for (const auto& i : issues_) {
            const auto it = decisionMap_.find(i.id);
            const bool isPending = (it == decisionMap_.end());
            if (isPending) {
                hasPending = true;
                if (i.fixKind != FixKind::ReviewOnly && isIssueLocationEditable(i) &&
                    (i.fixKind == FixKind::Delete || !i.suggestion.empty())) {
                    hasCorrectablePending = true;
                }
                if (isIssueAutoApplicable(i)) {
                    hasSafePending = true;
                }
            } else if (it->second == ReviewDecision::Action::Accepted && isIssueAutoApplicable(i)) {
                canCopy = true;
            }
        }
    }
    const bool hasDecisions = hasResult_ && !decisions_.empty();
    actExportCopy_->setEnabled(!busy_ && canCopy);
    if (acceptAllBtn_) acceptAllBtn_->setEnabled(!busy_ && hasCorrectablePending);
    if (cardAcceptAllBtn_) cardAcceptAllBtn_->setEnabled(!busy_ && hasCorrectablePending);
    if (acceptAllSafeBtn_) acceptAllSafeBtn_->setEnabled(!busy_ && hasSafePending);
    if (resetAllBtn_) resetAllBtn_->setEnabled(!busy_ && hasDecisions);
    if (actMenuAcceptAll_) actMenuAcceptAll_->setEnabled(!busy_ && hasCorrectablePending);
    if (actMenuAcceptSafe_) actMenuAcceptSafe_->setEnabled(!busy_ && hasSafePending);
    if (actMenuResetAll_) actMenuResetAll_->setEnabled(!busy_ && hasDecisions);
    if (nextPendingBtn_) nextPendingBtn_->setEnabled(!busy_ && hasPending);
    if (groupFilter_) groupFilter_->setEnabled(!busy_ && hasResult_);
    if (acceptGroupBtn_) acceptGroupBtn_->setEnabled(!busy_ && hasResult_ && groupFilter_->currentIndex() > 0);
    if (ignoreGroupBtn_) ignoreGroupBtn_->setEnabled(!busy_ && hasResult_ && groupFilter_->currentIndex() > 0);
    actCancel_->setEnabled(busy_ && !exporting_);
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

    const double zScale = previewEdit_ ? (previewEdit_->zoomPercent() / 100.0) : 1.0;
    const auto previousTexts = renderedTexts_;
    const bool showTags = showBlockTagsChk_ && showBlockTagsChk_->isChecked();
    const bool showRevised = hasResult_ && (previewMode_ != PreviewMode::OriginalRaw) &&
                             (!previewRevisedChk_ || previewRevisedChk_->isChecked());
    const bool inlineDiff = showRevised &&
                            (previewMode_ == PreviewMode::ReviewMarkup) &&
                            inlineDiffChk_ && inlineDiffChk_->isChecked();

    std::unordered_map<std::string, std::vector<int>> issuesByBlock;
    if (hasResult_) {
        issuesByBlock.reserve(blocks.size());
        for (int idx = 0; idx < static_cast<int>(issues_.size()); ++idx) {
            issuesByBlock[issues_[idx].anchor.blockId].push_back(idx);
        }
    }

    // 收集页眉/页脚文本，供每一页 A4 纸顶部/底部原生渲染；并判断是否包含表格/隐藏页眉页脚块
    QStringList headerParts;
    QStringList footerParts;
    bool hasStructured = false;
    for (const auto& b : blocks) {
        if (b.role == "header") {
            const QString t = QString::fromStdString(b.textUtf8).trimmed();
            if (!t.isEmpty() && !headerParts.contains(t)) headerParts << t;
            if (!showTags && issuesByBlock.find(b.id) == issuesByBlock.end()) hasStructured = true;
        } else if (b.role == "footer") {
            const QString t = QString::fromStdString(b.textUtf8).trimmed();
            if (!t.isEmpty() && !footerParts.contains(t)) footerParts << t;
            if (!showTags && issuesByBlock.find(b.id) == issuesByBlock.end()) hasStructured = true;
        } else if (b.role == "table") {
            const auto stIt = previewStyles_.find(b.id);
            if (stIt != previewStyles_.end() && stIt->second.tableId > 0) hasStructured = true;
        }
    }
    previewEdit_->setPageChrome(headerParts.join(QString::fromUtf8("  ")),
                                footerParts.join(QString::fromUtf8("  ")),
                                false);

    const bool incremental = preserveScroll && !showTags && !renderedTags_ &&
                             !inlineDiff && !hasStructured && !renderedStructured_ &&
                             previousTexts.size() == blocks.size();
    if (!incremental) previewEdit_->clear();
    renderedTexts_.clear();
    renderedTexts_.reserve(blocks.size());
    blockTextStartU16_.reserve(blocks.size());
    renderedTags_ = showTags;
    renderedStructured_ = hasStructured || inlineDiff;

    previewEdit_->setUpdatesEnabled(false);
    QTextCursor cur(previewEdit_->document());
    cur.beginEditBlock();

    const QString defaultSerif = resolvePreviewFontFamily(std::string(), false);
    const QString defaultSans = resolvePreviewFontFamily(std::string(), true);

    QTextCharFormat tagFmt;
    tagFmt.setFontFamily(defaultSans);
    tagFmt.setForeground(QBrush(QColor(100, 116, 139)));
    tagFmt.setFontPointSize(std::max(8.5, 9.0 * zScale));

    struct AppliedEdit {
        int origStartU16 = 0;
        int origEndU16 = 0;
        int dispStartU16 = 0;
        int dispEndU16 = 0;
        int issueIdx = -1;
    };

    auto makeBlockFormat = [&](const TextBlock& b, const BlockStyle* bs, bool inTableCell) {
        QTextBlockFormat bfmt;
        const double linePct = (bs && bs->lineSpacingMult > 0.0)
                                   ? std::clamp(bs->lineSpacingMult * 100.0, 115.0, 220.0)
                                   : (inTableCell ? 132.0 : 152.0);
        bfmt.setLineHeight(linePct, QTextBlockFormat::ProportionalHeight);

        if (bs && bs->align == "center") {
            bfmt.setAlignment(Qt::AlignHCenter);
        } else if (bs && bs->align == "right") {
            bfmt.setAlignment(Qt::AlignRight);
        } else if (bs && (bs->align == "both" || bs->align == "justify")) {
            bfmt.setAlignment(Qt::AlignJustify);
        } else if (b.role == "title") {
            bfmt.setAlignment(Qt::AlignHCenter);
        }

        if (inTableCell) {
            bfmt.setTopMargin(std::round(2.0 * zScale));
            bfmt.setBottomMargin(std::round(2.0 * zScale));
        } else if (b.role == "title") {
            const double topPt = (bs && bs->spaceBeforePt > 0.0) ? bs->spaceBeforePt : 10.0;
            const double botPt = (bs && bs->spaceAfterPt > 0.0) ? bs->spaceAfterPt : 12.0;
            bfmt.setTopMargin(std::round(topPt * zScale));
            bfmt.setBottomMargin(std::round(botPt * zScale));
        } else if (b.role == "header" || b.role == "footer" || b.role == "footnote") {
            bfmt.setBackground(QBrush(QColor(248, 250, 252)));
            bfmt.setLeftMargin(std::round(8.0 * zScale));
            bfmt.setTopMargin(std::round(3.0 * zScale));
            bfmt.setBottomMargin(std::round(3.0 * zScale));
        } else {
            const double topPt = (bs && bs->spaceBeforePt > 0.0) ? bs->spaceBeforePt : 4.0;
            const double botPt = (bs && bs->spaceAfterPt > 0.0) ? bs->spaceAfterPt : 6.0;
            bfmt.setTopMargin(std::round(topPt * zScale));
            bfmt.setBottomMargin(std::round(botPt * zScale));
            if (bs && bs->firstLineIndent &&
                bfmt.alignment() != Qt::AlignHCenter &&
                bfmt.alignment() != Qt::AlignRight) {
                const double basePt = (bs->fontSizePt > 0.0 ? std::clamp(bs->fontSizePt, 9.5, 22.0) : 12.0) * zScale;
                const double chars = bs->firstLineChars > 0.0 ? bs->firstLineChars : 2.0;
                bfmt.setTextIndent(std::round(chars * basePt * 1.32));
            }
        }
        return bfmt;
    };

    auto makeCharFormat = [&](const TextBlock& b, const BlockStyle* bs) {
        QTextCharFormat cf;
        cf.setFontFamily(resolvePreviewFontFamily(bs ? bs->fontFamily : std::string(), false));
        double pt = 12.0;
        if (b.role == "title") pt = 16.0;
        else if (b.role == "table") pt = 10.5;
        else if (b.role == "header" || b.role == "footer" || b.role == "footnote") pt = 9.5;
        if (bs && bs->fontSizePt > 0.0) {
            pt = std::clamp(bs->fontSizePt, 9.5, 22.0);
        }
        cf.setFontPointSize(pt * zScale);

        if ((bs && bs->bold) || b.role == "title") cf.setFontWeight(QFont::Bold);
        if (bs && bs->italic) cf.setFontItalic(true);

        QColor fg = (b.role == "title") ? QColor(15, 23, 42)
                  : (b.role == "header" || b.role == "footer" || b.role == "footnote") ? QColor(100, 116, 139)
                  : QColor(30, 41, 59);
        if (bs && !bs->colorHex.empty()) {
            const QColor customColor(QString::fromStdString(bs->colorHex));
            if (customColor.isValid()) fg = customColor;
        }
        cf.setForeground(QBrush(fg));
        return cf;
    };

    auto writeBlockTextAndSpans = [&](QTextCursor& wcur, size_t blockIdx,
                                      const TextBlock& b, const QTextCharFormat& cf) {
        if (showTags) {
            const QString header = QString("[%1] (id=%2)\n")
                .arg(roleLabel(b.role))
                .arg(QString::fromStdString(b.id));
            wcur.insertText(header, tagFmt);
        } else if (b.role == "header" || b.role == "footer" || b.role == "footnote") {
            const QString prefix = QString("[%1] ").arg(roleLabel(b.role));
            if (!incremental) wcur.insertText(prefix, tagFmt);
        }

        const int base = incremental ? blockTextStartU16_[blockIdx] : wcur.position();
        if (!incremental) blockTextStartU16_.push_back(base);

        const QString origQ = QString::fromStdString(b.textUtf8);
        QString displayTxt = origQ;

        std::vector<AppliedEdit> appliedEdits;
        std::unordered_map<int, size_t> appliedIdxMap;
        const auto bit = issuesByBlock.find(b.id);
        if (bit != issuesByBlock.end()) {
            const auto& blkIssues = bit->second;
            if (showRevised) {
                std::vector<AppliedEdit> cands;
                for (int idx : blkIssues) {
                    const Issue& iss = issues_[idx];
                    const auto dit = decisionMap_.find(iss.id);
                    if (dit == decisionMap_.end() || dit->second != ReviewDecision::Action::Accepted)
                        continue;
                    if (!isIssueAutoApplicable(iss)) continue;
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
        }

        if (appliedEdits.empty()) {
            if (incremental) {
                if (previousTexts[blockIdx] != displayTxt) {
                    wcur.setPosition(base);
                    wcur.setPosition(base + previousTexts[blockIdx].size(), QTextCursor::KeepAnchor);
                    wcur.insertText(displayTxt, cf);
                }
            } else {
                wcur.insertText(displayTxt, cf);
            }
            if (bit != issuesByBlock.end()) {
                for (int idx : bit->second) {
                    const Issue& iss = issues_[idx];
                    const int sU16 = cpToU16(b.textUtf8, iss.anchor.span.startCp);
                    const int eU16 = cpToU16(b.textUtf8, iss.anchor.span.endCp);
                    if (eU16 > sU16) {
                        issueU16Spans_.push_back(IssueU16Span{base + sU16, base + eU16, idx, false});
                    }
                }
            }
        } else if (!inlineDiff) {
            // 模式 A（默认）：直接写入更正后洁净文字，由 refreshPreviewHighlights 按视图模式叠加柔和绿底留痕
            displayTxt.clear();
            displayTxt.reserve(origQ.size() + 16);
            int origCur = 0;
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

            if (incremental) {
                if (previousTexts[blockIdx] != displayTxt) {
                    wcur.setPosition(base);
                    wcur.setPosition(base + previousTexts[blockIdx].size(), QTextCursor::KeepAnchor);
                    wcur.insertText(displayTxt, cf);
                }
            } else {
                wcur.insertText(displayTxt, cf);
            }
        } else {
            // 模式 B（原词→新词对照）：在行内同时绘制删除线原词与绿底新词
            QTextCharFormat delFmt = cf;
            delFmt.setFontStrikeOut(true);
            delFmt.setForeground(QBrush(QColor(185, 28, 28)));
            delFmt.setBackground(QBrush(QColor(254, 226, 226)));

            QTextCharFormat arrowFmt = cf;
            arrowFmt.setFontPointSize(std::max(8.5, cf.fontPointSize() * 0.85));
            arrowFmt.setForeground(QBrush(QColor(100, 116, 139)));

            QTextCharFormat insFmt = cf;
            insFmt.setForeground(QBrush(QColor(22, 101, 52)));
            insFmt.setBackground(QBrush(QColor(220, 252, 231)));
            insFmt.setUnderlineStyle(QTextCharFormat::SingleUnderline);
            insFmt.setUnderlineColor(QColor(22, 163, 74));

            displayTxt.clear();
            int origCur = 0;
            for (size_t k = 0; k < appliedEdits.size(); ++k) {
                auto& ed = appliedEdits[k];
                const QString unchanged = origQ.mid(origCur, ed.origStartU16 - origCur);
                if (!unchanged.isEmpty()) {
                    wcur.insertText(unchanged, cf);
                    displayTxt.append(unchanged);
                }
                ed.dispStartU16 = wcur.position() - base;
                const QString oldWord = origQ.mid(ed.origStartU16, ed.origEndU16 - ed.origStartU16);
                wcur.insertText(oldWord, delFmt);
                displayTxt.append(oldWord);

                const QString newWord = QString::fromStdString(issues_[ed.issueIdx].suggestion);
                if (!newWord.isEmpty()) {
                    const QString arr = QString::fromUtf8("→");
                    wcur.insertText(arr, arrowFmt);
                    wcur.insertText(newWord, insFmt);
                    displayTxt.append(arr + newWord);
                }
                ed.dispEndU16 = wcur.position() - base;
                origCur = ed.origEndU16;
                appliedIdxMap[ed.issueIdx] = k;
                ++liveAppliedCount_;
            }
            const QString tail = origQ.mid(origCur);
            if (!tail.isEmpty()) {
                wcur.insertText(tail, cf);
                displayTxt.append(tail);
            }
        }

        if (!appliedEdits.empty() && bit != issuesByBlock.end()) {
            auto mapOrigToDisp = [&](int u) -> int {
                int delta = 0;
                for (const auto& ed : appliedEdits) {
                    if (u <= ed.origStartU16) return u + delta;
                    if (u < ed.origEndU16) return ed.dispStartU16;
                    delta += (ed.dispEndU16 - ed.dispStartU16) - (ed.origEndU16 - ed.origStartU16);
                }
                return u + delta;
            };
            for (int idx : bit->second) {
                const auto ait = appliedIdxMap.find(idx);
                if (ait != appliedIdxMap.end()) {
                    const auto& ed = appliedEdits[ait->second];
                    issueU16Spans_.push_back(
                        IssueU16Span{base + ed.dispStartU16, base + ed.dispEndU16, idx, true});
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
        renderedTexts_.push_back(displayTxt);
    };

    if (incremental) {
        // 快速增量路径：先按原有段落长度还原每个块的起始偏移
        int running = 0;
        for (size_t i = 0; i < blocks.size(); ++i) {
            if (i > 0) ++running;
            const TextBlock& b = blocks[i];
            if (b.role == "header" || b.role == "footer" || b.role == "footnote") {
                running += QString("[%1] ").arg(roleLabel(b.role)).size();
            }
            blockTextStartU16_.push_back(running);
            running += previousTexts[i].size();
        }
        for (size_t i = 0; i < blocks.size(); ++i) {
            const TextBlock& b = blocks[i];
            blockIndexById_[b.id] = static_cast<int>(i);
            const auto stIt = previewStyles_.find(b.id);
            const BlockStyle* bs = (stIt == previewStyles_.end()) ? nullptr : &stIt->second;
            writeBlockTextAndSpans(cur, i, b, makeCharFormat(b, bs));
            // 若当前块文本长度发生变化，修正后续块的基准偏移
            const int delta = renderedTexts_[i].size() - previousTexts[i].size();
            if (delta != 0) {
                for (size_t k = i + 1; k < blockTextStartU16_.size(); ++k) {
                    blockTextStartU16_[k] += delta;
                }
            }
        }
        cur.endEditBlock();
    } else {
        std::vector<int> explicitBreaks;
        std::vector<int> redRules;
        bool hasFreshBlock = true;  // QTextDocument 初始自带第 0 个空块；insertTable 后亦自带尾随空块

        for (size_t i = 0; i < blocks.size(); ++i) {
            const TextBlock& b = blocks[i];
            blockIndexById_[b.id] = static_cast<int>(i);
            const auto stIt = previewStyles_.find(b.id);
            const BlockStyle* bs = (stIt == previewStyles_.end()) ? nullptr : &stIt->second;

            // 无校审问题且未开启块标记的页眉/页脚，已由每页纸张页眉页脚区域原生绘制，正文末尾不再重复堆放
            if ((b.role == "header" || b.role == "footer") && !showTags &&
                issuesByBlock.find(b.id) == issuesByBlock.end()) {
                blockTextStartU16_.push_back(-1);
                renderedTexts_.push_back(QString());
                continue;
            }

            // 原生 QTextTable 表格渲染（还原边框网格、横向合并单元格与单元格内段落）
            if (b.role == "table" && bs && bs->tableId > 0) {
                const int tblId = bs->tableId;
                size_t endTbl = i + 1;
                int maxRow = bs->tableRow + 1;
                int maxCol = bs->tableCol + std::max(1, bs->gridSpan);
                while (endTbl < blocks.size()) {
                    const auto nextSt = previewStyles_.find(blocks[endTbl].id);
                    if (blocks[endTbl].role != "table" || nextSt == previewStyles_.end() ||
                        nextSt->second.tableId != tblId) {
                        break;
                    }
                    maxRow = std::max(maxRow, nextSt->second.tableRow + 1);
                    maxCol = std::max(maxCol, nextSt->second.tableCol + std::max(1, nextSt->second.gridSpan));
                    ++endTbl;
                }

                QTextTableFormat tblFmt;
                tblFmt.setBorder(1.0);
                tblFmt.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                tblFmt.setBorderBrush(QBrush(QColor(148, 163, 184)));
                tblFmt.setCellPadding(std::round(6.0 * zScale));
                tblFmt.setCellSpacing(0.0);
                tblFmt.setTopMargin(std::round(8.0 * zScale));
                tblFmt.setBottomMargin(std::round(10.0 * zScale));
                QVector<QTextLength> colWidths;
                colWidths.reserve(maxCol);
                for (int c = 0; c < maxCol; ++c) {
                    colWidths.push_back(QTextLength(QTextLength::PercentageLength, 100.0 / maxCol));
                }
                tblFmt.setColumnWidthConstraints(colWidths);

                QTextTable* tbl = cur.insertTable(std::max(1, maxRow), std::max(1, maxCol), tblFmt);
                std::set<std::pair<int, int>> mergedAnchors;
                for (size_t k = i; k < endTbl; ++k) {
                    const auto kSt = previewStyles_.find(blocks[k].id);
                    if (kSt != previewStyles_.end() && kSt->second.gridSpan > 1) {
                        const int r = kSt->second.tableRow;
                        const int c = kSt->second.tableCol;
                        const int span = std::min(kSt->second.gridSpan, maxCol - c);
                        if (span > 1 && mergedAnchors.insert({r, c}).second) {
                            tbl->mergeCells(r, c, 1, span);
                        }
                    }
                }

                std::set<std::pair<int, int>> initializedCells;
                for (size_t k = i; k < endTbl; ++k) {
                    const TextBlock& tb = blocks[k];
                    blockIndexById_[tb.id] = static_cast<int>(k);
                    const auto kSt = previewStyles_.find(tb.id);
                    const BlockStyle* tbs = (kSt == previewStyles_.end()) ? nullptr : &kSt->second;
                    const int r = tbs ? std::clamp(tbs->tableRow, 0, maxRow - 1) : 0;
                    const int c = tbs ? std::clamp(tbs->tableCol, 0, maxCol - 1) : 0;
                    QTextTableCell cell = tbl->cellAt(r, c);
                    if (r == 0 && maxRow > 1) {
                        QTextCharFormat cellFmt = cell.format();
                        cellFmt.setBackground(QBrush(QColor(248, 250, 252)));
                        cell.setFormat(cellFmt);
                    }
                    const QTextBlockFormat cellBfmt = makeBlockFormat(tb, tbs, true);
                    QTextCursor cellCur;
                    if (initializedCells.insert({r, c}).second) {
                        cellCur = cell.firstCursorPosition();
                        cellCur.setBlockFormat(cellBfmt);
                    } else {
                        cellCur = cell.lastCursorPosition();
                        cellCur.insertBlock(cellBfmt);
                    }
                    writeBlockTextAndSpans(cellCur, k, tb, makeCharFormat(tb, tbs));
                }

                cur = tbl->lastCursorPosition();
                cur.movePosition(QTextCursor::NextCharacter);
                hasFreshBlock = true;
                i = endTbl - 1;
                continue;
            }

            const QTextBlockFormat bfmt = makeBlockFormat(b, bs, false);
            if (hasFreshBlock) {
                cur.setBlockFormat(bfmt);
                hasFreshBlock = false;
            } else {
                cur.insertBlock(bfmt);
            }

            const int blockDocPos = cur.block().position();
            if (bs && bs->pageBreakBefore && blockDocPos > 0) {
                explicitBreaks.push_back(blockDocPos);
            }
            if (bs && bs->bottomRuleRed) {
                redRules.push_back(blockDocPos);
            }

            writeBlockTextAndSpans(cur, i, b, makeCharFormat(b, bs));
        }
        cur.endEditBlock();
        previewEdit_->setLayoutMarkers(std::move(explicitBreaks), std::move(redRules));
    }

    previewEdit_->rebuildPages();
    previewEdit_->setUpdatesEnabled(true);

    if (previewAppliedBadge_) {
        if (hasResult_ && previewMode_ == PreviewMode::ReviewMarkup && liveAppliedCount_ > 0) {
            previewAppliedBadge_->setText(
                inlineDiff
                    ? QString::fromUtf8("审阅对照：已采纳 %1 处").arg(liveAppliedCount_)
                    : QString::fromUtf8("审阅留痕：已采纳 %1 处").arg(liveAppliedCount_));
            previewAppliedBadge_->setStyleSheet(QString::fromUtf8(
                "background: #DCFCE7; color: #166534; border: 1px solid #86EFAC; "
                "border-radius: 10px; padding: 1px 10px; font-size: 12px; font-weight: 600;"));
            previewAppliedBadge_->setVisible(true);
        } else if (hasResult_ && previewMode_ == PreviewMode::CleanFinal && liveAppliedCount_ > 0) {
            previewAppliedBadge_->setText(
                QString::fromUtf8("定稿净览：已更正 %1 处").arg(liveAppliedCount_));
            previewAppliedBadge_->setStyleSheet(QString::fromUtf8(
                "background: #DBEAFE; color: #1E40AF; border: 1px solid #93C5FD; "
                "border-radius: 10px; padding: 1px 10px; font-size: 12px; font-weight: 600;"));
            previewAppliedBadge_->setVisible(true);
        } else if (hasResult_ && !showRevised && !decisions_.empty()) {
            previewAppliedBadge_->setText(QString::fromUtf8("原稿视图（未套用修改）"));
            previewAppliedBadge_->setStyleSheet(QString::fromUtf8(
                "background: #F1F5F9; color: #475569; border: 1px solid #CBD5E1; "
                "border-radius: 10px; padding: 1px 10px; font-size: 12px;"));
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

void MainWindow::setPreviewMode(PreviewMode mode) {
    if (syncingViewControls_) return;
    syncingViewControls_ = true;
    previewMode_ = mode;
    if (viewModeCombo_) viewModeCombo_->setCurrentIndex(static_cast<int>(mode));
    if (previewRevisedChk_) previewRevisedChk_->setChecked(mode != PreviewMode::OriginalRaw);
    if (inlineDiffChk_) inlineDiffChk_->setEnabled(mode == PreviewMode::ReviewMarkup);
    if (showAppliedMarksChk_) showAppliedMarksChk_->setEnabled(mode == PreviewMode::ReviewMarkup);
    syncingViewControls_ = false;

    if (!blocks_.empty()) {
        populatePreview(blocks_, true);
        refreshPreviewHighlights(currentIndex_);
    }
}

void MainWindow::setInlineDiffEnabled(bool enabled) {
    if (inlineDiffChk_) inlineDiffChk_->setChecked(enabled);
}

bool MainWindow::isInlineDiffEnabled() const {
    return inlineDiffChk_ && inlineDiffChk_->isChecked();
}

void MainWindow::onViewModeComboChanged(int index) {
    if (syncingViewControls_ || !viewModeCombo_) return;
    const int val = viewModeCombo_->itemData(index).toInt();
    setPreviewMode(static_cast<PreviewMode>(val));
}

void MainWindow::onTogglePreviewRevised() {
    if (syncingViewControls_) return;
    const bool checked = !previewRevisedChk_ || previewRevisedChk_->isChecked();
    setPreviewMode(checked ? PreviewMode::ReviewMarkup : PreviewMode::OriginalRaw);
}

void MainWindow::onToggleAppliedMarks() {
    if (blocks_.empty()) return;
    refreshPreviewHighlights(currentIndex_);
}

void MainWindow::onToggleInlineDiff() {
    if (blocks_.empty()) return;
    populatePreview(blocks_, true);
    refreshPreviewHighlights(currentIndex_);
}

void MainWindow::onToggleBlockTags() {
    if (blocks_.empty()) return;
    populatePreview(blocks_, true);
    refreshPreviewHighlights(currentIndex_);
}

void MainWindow::onZoomComboChanged(int index) {
    if (!zoomCombo_ || !previewEdit_ || index < 0) return;
    const int pct = zoomCombo_->itemData(index).toInt();
    if (pct > 0) previewEdit_->setZoomPercent(pct);
}

void MainWindow::onPrevPage() {
    if (previewEdit_) previewEdit_->scrollToPage(previewEdit_->currentPage() - 1);
}

void MainWindow::onNextPage() {
    if (previewEdit_) previewEdit_->scrollToPage(previewEdit_->currentPage() + 1);
}

void MainWindow::onPageStatsChanged(int currentPage, int totalPages) {
    if (pageInfoLabel_) {
        pageInfoLabel_->setText(QString::fromUtf8("第 %1 / %2 页").arg(currentPage).arg(totalPages));
    }
    if (prevPageBtn_) prevPageBtn_->setEnabled(currentPage > 1);
    if (nextPageBtn_) nextPageBtn_->setEnabled(currentPage < totalPages);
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
        item->setText(3, formatSuggestionColumn(iss));
        item->setToolTip(2, QString::fromStdString(iss.original));
        item->setToolTip(3, formatSuggestionColumn(iss));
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
    int errCnt = 0, warnCnt = 0, sugCnt = 0, pendingCnt = 0, autoFixedCnt = 0, reviewedCnt = 0;
    for (const auto& iss : issues_) {
        if (iss.severity == "error") ++errCnt;
        else if (iss.severity == "warning") ++warnCnt;
        else ++sugCnt;
        const auto dit = decisionMap_.find(iss.id);
        if (dit == decisionMap_.end()) {
            ++pendingCnt;
        } else if (dit->second == ReviewDecision::Action::Accepted) {
            if (isIssueAutoApplicable(iss)) ++autoFixedCnt;
            else ++reviewedCnt;
        }
    }
    QStringList lines;
    if (issues_.empty()) {
        lines << QString::fromUtf8("在本次检查范围内未发现问题，请结合检查提示完成复核。");
    } else {
        QString stat = QString::fromUtf8("共 %1 条：错误 %2 / 警告 %3 / 建议 %4 ｜ 待处理 %5")
                           .arg(issues_.size()).arg(errCnt).arg(warnCnt).arg(sugCnt).arg(pendingCnt);
        if (autoFixedCnt > 0)
            stat += QString::fromUtf8(" ｜ 已自动更正 %1").arg(autoFixedCnt);
        if (reviewedCnt > 0)
            stat += QString::fromUtf8(" ｜ 已人工核阅 %1").arg(reviewedCnt);
        lines << stat;
    }
    if (!sessionNotice_.isEmpty())
        lines << sessionNotice_;
    for (const auto& w : result_->warnings)
        lines << QString::fromStdString(w);
    noticeLabel_->setText(lines.join("\n"));
}

void MainWindow::populateGroups() {
    QSignalBlocker blocker(groupFilter_);
    groupFilter_->clear(); groupFilter_->addItem("全部建议", "all");
    issueGroups_.clear();
    std::map<QString, std::pair<QString, int>> groups;
    for (const auto& issue : issues_) {
        const QJsonArray fields{QString::fromStdString(issue.sourceId), QString::fromStdString(issue.original),
            QString::fromStdString(issue.suggestion), static_cast<int>(issue.fixKind)};
        const auto key = QString::fromUtf8(QJsonDocument(fields).toJson(QJsonDocument::Compact));
        issueGroups_.push_back(key);
        auto& group = groups[key];
        group.first = QString::fromStdString(issue.original).left(14) + " → " + formatSuggestionColumn(issue).left(14);
        ++group.second;
    }
    for (const auto& group : groups)
        groupFilter_->addItem(QString("%1 · %2处").arg(group.second.first).arg(group.second.second), group.first);
}

int MainWindow::ignoreVisibleGroup() {
    if (busy_ || !hasResult_ || groupFilter_->currentIndex() <= 0) return 0;
    int count = 0;
    for (int row = 0; row < issueTree_->topLevelItemCount(); ++row) {
        auto* item = issueTree_->topLevelItem(row);
        const auto& issue = issues_[item->data(0, Qt::UserRole).toInt()];
        if (item->isHidden() || decisionMap_.count(issue.id)) continue;
        decisionMap_[issue.id] = ReviewDecision::Action::Ignored;
        decisions_.push_back({issue.id, ReviewDecision::Action::Ignored});
        item->setText(4, "已忽略"); ++count;
    }
    applyFilters(); refreshPreviewHighlights(currentIndex_); updateNoticeSummary(); updateActions(); persistSession();
    statusBar()->showMessage(QString("已忽略本组 %1 处，可单条或全部撤销").arg(count), 5000);
    return count;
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
                issue.original + " " + issue.suggestion + " " + issue.advisoryHint + " " +
                issue.explanation + " " + issue.sourceId);
            matchQuery = hay.contains(query, Qt::CaseInsensitive);
        }
        const bool ok = (sev == "all" || sev == isev) && (cat == "all" || cat == icat) &&
            (targetState == "all" || targetState == state) && matchQuery &&
            (groupFilter_->currentIndex() == 0 || (idx < static_cast<int>(issueGroups_.size()) && groupFilter_->currentData().toString() == issueGroups_[idx]));
        it->setHidden(!ok);
    }
    int visible = 0;
    for (int i = 0; i < n; ++i) if (!issueTree_->topLevelItem(i)->isHidden()) ++visible;
    if (resultCount_) resultCount_->setText(hasResult_
        ? QString("问题清单 · 显示 %1 / %2 条%3").arg(visible).arg(n).arg(visible == 0 && n > 0 ? " · 请调整筛选条件" : "")
        : QString("问题清单 · 等待校审"));
    if (acceptGroupBtn_) acceptGroupBtn_->setEnabled(!busy_ && hasResult_ && groupFilter_->currentIndex() > 0 && visible > 0);
    if (ignoreGroupBtn_) ignoreGroupBtn_->setEnabled(!busy_ && hasResult_ && groupFilter_->currentIndex() > 0 && visible > 0);
    if (issueTree_->currentItem() && issueTree_->currentItem()->isHidden()) {
        issueTree_->clearSelection();
        currentIndex_ = -1;
        clearCard();
        previewEdit_->setExtraSelections({});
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
    const bool locSafe = isIssueLocationEditable(iss);
    suggestionEdit_->setReadOnly(busy_ || !locSafe);

    if (iss.fixKind == FixKind::Delete && iss.suggestion.empty()) {
        suggestionEdit_->clear();
        suggestionEdit_->setPlaceholderText(
            locSafe
                ? QString::fromUtf8("【自动删除上方多余字符】（如欲改为替换词，可直接在此输入修改建议）")
                : QString::fromUtf8("跨节点/只读保护区不支持自动删除，请在原软件核改"));
        acceptBtn_->setText(locSafe ? QString::fromUtf8("接受删除 (Alt+A)")
                                    : QString::fromUtf8("标记已核阅 (Alt+A)"));
    } else if (iss.fixKind == FixKind::ReviewOnly && iss.suggestion.empty()) {
        suggestionEdit_->clear();
        suggestionEdit_->setPlaceholderText(
            locSafe
                ? QString::fromUtf8("【人工核阅项】默认不改动正文；如需直接替换上方原文，可在此输入修改建议")
                : QString::fromUtf8("【人工核阅项】结构或跨节点提示，请在办公软件中核对处理"));
        acceptBtn_->setText(QString::fromUtf8("标记已核阅 / 采纳输入 (Alt+A)"));
    } else {
        suggestionEdit_->setText(QString::fromStdString(iss.suggestion));
        suggestionEdit_->setPlaceholderText(
            QString::fromUtf8("修改建议（可直接微调更正文字后点击接受）"));
        acceptBtn_->setText(locSafe ? QString::fromUtf8("接受更正 (Alt+A)")
                                    : QString::fromUtf8("标记已核阅 (Alt+A)"));
    }

    QString expText = QString::fromStdString(iss.explanation);
    if (!iss.advisoryHint.empty()) {
        expText += QString::fromUtf8("\n处理提示：%1").arg(QString::fromStdString(iss.advisoryHint));
    }
    explainLabel_->setText(expText);

    const QString modeTag = (iss.fixKind == FixKind::Delete) ? QString::fromUtf8("自动删除")
                          : (iss.fixKind == FixKind::ReviewOnly) ? QString::fromUtf8("人工核阅")
                          : QString::fromUtf8("自动替换");
    const auto foundBlock = blockIndexById_.find(iss.anchor.blockId);
    if (foundBlock != blockIndexById_.end()) {
        const auto& text = blocks_[foundBlock->second].textUtf8;
        const auto start = iss.anchor.span.startCp;
        contextLabel_->setText("上下文：…" + QString::fromStdString(unicode::sliceCp(text, start > 20 ? start - 20 : 0, iss.anchor.span.endCp + 20)) + "…");
    }
    sourceLabel_->setText(QString("%1 · %2 / %3 (v%4)")
        .arg(modeTag,
             categoryLabel(iss.category),
             QString::fromStdString(iss.sourceId),
             QString::fromStdString(iss.sourceVersion)));

    const bool hasDec = (decisionMap_.find(iss.id) != decisionMap_.end());
    acceptBtn_->setEnabled(!busy_);
    ignoreBtn_->setEnabled(!busy_);
    if (resetIssueBtn_) resetIssueBtn_->setEnabled(!busy_ && hasDec);
    addDictBtn_->setEnabled(!busy_ && iss.sourceId == "SPELL.ENGLISH");
    addDictBtn_->setToolTip(QString::fromUtf8("将当前英文词加入本地用户白名单，下次校审不再提示"));
}

void MainWindow::clearCard() {
    originalEdit_->clear();
    if (contextLabel_) contextLabel_->clear();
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
    // 定稿净览模式下隐藏所有背景色与波浪线标记，100% 还原最终导出成稿视觉
    if (previewMode_ == PreviewMode::CleanFinal) {
        previewEdit_->setExtraSelections({});
        return;
    }

    QList<QTextEdit::ExtraSelection> extra;
    constexpr int kMaxBackgroundHighlights = 1500;
    int bgCount = 0;
    const bool showMarks = (previewMode_ == PreviewMode::ReviewMarkup) &&
                           showAppliedMarksChk_ && showAppliedMarksChk_->isChecked();
    const bool inlineDiff = (previewMode_ == PreviewMode::ReviewMarkup) &&
                            inlineDiffChk_ && inlineDiffChk_->isChecked();

    for (const auto& sp : issueU16Spans_) {
        if (sp.issueIndex == focusedIssueIndex) continue;
        if (bgCount >= kMaxBackgroundHighlights) break;
        if (sp.endU16 <= sp.startU16) continue;
        const Issue& iss = issues_[sp.issueIndex];
        const auto dit = decisionMap_.find(iss.id);

        if (dit != decisionMap_.end()) {
            // 模式 B（inlineDiff）已在字符格式层绘制删除线原词+绿底新词；模式 A 在此叠加柔和浅绿留痕
            if (showMarks && !inlineDiff && dit->second == ReviewDecision::Action::Accepted && sp.isAppliedEdit) {
                QTextEdit::ExtraSelection sel;
                sel.cursor = QTextCursor(previewEdit_->document());
                sel.cursor.setPosition(sp.startU16);
                sel.cursor.setPosition(sp.endU16, QTextCursor::KeepAnchor);
                sel.format.setBackground(QBrush(QColor(220, 252, 231)));
                sel.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
                sel.format.setUnderlineColor(QColor(22, 163, 74));
                extra.append(sel);
                ++bgCount;
            }
            continue;
        }

        // 待处理问题：按严重度铺设浅底纹与下划线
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
            if (sp.issueIndex == focusedIssueIndex && sp.endU16 > sp.startU16) {
                QTextEdit::ExtraSelection sel;
                sel.cursor = QTextCursor(previewEdit_->document());
                sel.cursor.setPosition(sp.startU16);
                sel.cursor.setPosition(sp.endU16, QTextCursor::KeepAnchor);
                if (sp.isAppliedEdit) {
                    sel.format.setBackground(QBrush(QColor(187, 247, 208)));
                    sel.format.setForeground(QBrush(QColor(20, 83, 45)));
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
        if (previewMode_ == PreviewMode::CleanFinal) {
            return QMainWindow::eventFilter(watched, event);
        }
        const bool allowResolvedInteract =
            (previewMode_ == PreviewMode::ReviewMarkup) &&
            ((showAppliedMarksChk_ && showAppliedMarksChk_->isChecked()) ||
             (inlineDiffChk_ && inlineDiffChk_->isChecked()));
        if (event->type() == QEvent::MouseButtonRelease) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && !previewEdit_->textCursor().hasSelection()) {
                const int pos = previewEdit_->cursorForPosition(me->pos()).position();
                for (const auto& sp : issueU16Spans_) {
                    if (sp.endU16 <= sp.startU16) continue;
                    const auto dit = decisionMap_.find(issues_[sp.issueIndex].id);
                    if (dit != decisionMap_.end() && !allowResolvedInteract) continue;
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
                if (sp.endU16 <= sp.startU16) continue;
                const Issue& iss = issues_[sp.issueIndex];
                const auto dit = decisionMap_.find(iss.id);
                if (dit != decisionMap_.end() && !allowResolvedInteract) continue;
                if (pos >= sp.startU16 && pos < sp.endU16) {
                    QString tip;
                    if (sp.isAppliedEdit) {
                        tip = QString::fromUtf8("【已采纳更正】原“%1” → 现“%2”\n（点击定位卡片，按 Alt+Z 可随时撤销恢复原词）")
                            .arg(QString::fromStdString(iss.original),
                                 iss.suggestion.empty()
                                     ? QString::fromUtf8("已删除")
                                     : QString::fromStdString(iss.suggestion));
                    } else {
                        tip = QString::fromUtf8("【%1 · %2】%3 → %4")
                            .arg(severityLabel(iss.severity),
                                 categoryLabel(iss.category),
                                 QString::fromStdString(iss.original),
                                 formatSuggestionColumn(iss));
                        if (!iss.explanation.empty())
                            tip += QString::fromUtf8("\n%1").arg(QString::fromStdString(iss.explanation));
                        tip += QString::fromUtf8("\n（点击定位右侧卡片人工核对）");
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
    pendingSessionCount_ = 0;
    updateSessionBanner();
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
    if (save) persistSession();
}

void MainWindow::advanceIfEnabled() {
    if (!autoNextChk_ || !autoNextChk_->isChecked()) return;
    const int total = issueTree_->topLevelItemCount();
    if (total <= 1) return;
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
}

QString MainWindow::sessionFilePath() const {
    if (filePath_.isEmpty()) return {};
    const QFileInfo fi(filePath_);
    return fi.absolutePath() + "/" + fi.fileName() + ".proofreader-session.json";
}

void MainWindow::persistSession() {
    if (!saveSession()) {
        sessionNotice_ = "会话未保存：无法写入审阅记录。当前操作仍保留在窗口中，关闭前请导出报告。";
        updateNoticeSummary();
    } else if (sessionNotice_.startsWith("会话未保存：")) {
        sessionNotice_.clear();
        updateNoticeSummary();
    }
}

bool MainWindow::saveSession() const {
    if (!hasResult_ || filePath_.isEmpty()) return false;
    const QString path = sessionFilePath();
    if (path.isEmpty()) return false;

    QJsonObject root;
    root.insert(QStringLiteral("schema"), QStringLiteral("proofreader-session-v2"));
    root.insert(QStringLiteral("source_file"), QFileInfo(filePath_).fileName());
    root.insert(QStringLiteral("source_sha256"), QString::fromStdString(result_->sourceSha256));
    root.insert("rules_pack_version", QString::fromStdString(result_->rulesPackVersion));
    root.insert(QStringLiteral("run_mode"),
                result_->modelUsed ? QStringLiteral("rules+model") : QStringLiteral("rules"));
    if (!result_->modelId.empty()) {
        root.insert(QStringLiteral("model_id"), QString::fromStdString(result_->modelId));
        root.insert(QStringLiteral("model_version"), QString::fromStdString(result_->modelVersion));
    }
    root.insert(QStringLiteral("updated_at"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QJsonArray arr;
    for (const auto& d : decisions_) {
        QJsonObject o;
        o.insert(QStringLiteral("issue_id"), QString::fromStdString(d.issueId));
        o.insert(QStringLiteral("action"),
                 d.action == ReviewDecision::Action::Accepted ? QStringLiteral("accepted") :
                 d.action == ReviewDecision::Action::Ignored ? QStringLiteral("ignored") :
                 QStringLiteral("added_to_dict"));
        for (const auto& iss : issues_) {
            if (iss.id == d.issueId) {
                o.insert(QStringLiteral("original"), QString::fromStdString(iss.original));
                o.insert(QStringLiteral("source_version"), QString::fromStdString(iss.sourceVersion));
                if (d.action == ReviewDecision::Action::Accepted) {
                    const QString fk = (iss.fixKind == FixKind::Delete) ? QStringLiteral("delete")
                                     : (iss.fixKind == FixKind::ReviewOnly) ? QStringLiteral("review_only")
                                     : QStringLiteral("replace");
                    o.insert(QStringLiteral("fix_kind"), fk);
                    o.insert(QStringLiteral("suggestion"), QString::fromStdString(iss.suggestion));
                    o.insert(QStringLiteral("safe_to_apply"), iss.safeToOfferApply);
                }
                break;
            }
        }
        arr.append(o);
    }
    root.insert(QStringLiteral("decisions"), arr);

    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
}

void MainWindow::updateSessionBanner() {
    if (!sessionBanner_ || !sessionBannerLabel_) return;
    if (pendingSessionCount_ > 0 && hasResult_) {
        sessionBannerLabel_->setText(
            QString::fromUtf8("发现上次保存的 %1 条审阅进度（正文保持原稿未自动改写）")
                .arg(pendingSessionCount_));
        if (restoreSessionBtn_) {
            restoreSessionBtn_->setText(
                QString::fromUtf8("恢复进度 (%1)").arg(pendingSessionCount_));
        }
        sessionBanner_->setVisible(true);
    } else {
        sessionBanner_->setVisible(false);
    }
}

int MainWindow::restoreSavedSession() {
    if (!hasResult_ || busy_) return 0;
    const int restored = loadSession();
    pendingSessionCount_ = 0;
    updateSessionBanner();
    if (restored > 0) {
        populatePreview(blocks_, true);
        applyFilters();
        if (currentIndex_ >= 0 && currentIndex_ < static_cast<int>(issues_.size()))
            showIssueCard(issues_[currentIndex_]);
        refreshPreviewHighlights(currentIndex_);
        updateNoticeSummary();
        updateActions();
        statusBar()->showMessage(
            QString::fromUtf8("已按您确认恢复 %1 条上次审阅记录").arg(restored), 4000);
    }
    return restored;
}

void MainWindow::dismissSavedSession() {
    pendingSessionCount_ = 0;
    updateSessionBanner();
    statusBar()->showMessage(QString::fromUtf8("已保持原稿开启全新审阅"), 2500);
}

int MainWindow::inspectOrApplySession(bool applyChanges) {
    QString path = sessionFilePath();
    if (!QFileInfo::exists(path)) {
        const QFileInfo source(filePath_);
        path = source.absolutePath() + "/" + source.completeBaseName() + ".proofreader-session.json";
    }
    if (path.isEmpty() || !QFileInfo::exists(path)) return 0;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return 0;

    const QJsonObject root = doc.object();
    // 严格要求 v2 会话格式，自动隔离旧版可能混有提示语的历史会话文件
    if (root.value(QStringLiteral("schema")).toString() != QStringLiteral("proofreader-session-v2"))
        return 0;
    const std::string savedHash = root.value(QStringLiteral("source_sha256")).toString().toStdString();
    if (savedHash.empty() || savedHash != result_->sourceSha256) {
        sessionNotice_ = QString::fromUtf8("提示：检测到源文档已变动，未恢复旧版审阅记录。");
        return 0;
    }

    if (root.contains("rules_pack_version") &&
        root.value("rules_pack_version").toString().toStdString() != result_->rulesPackVersion) {
        sessionNotice_ = "规则包版本已变化，请重新审阅本次建议；历史会话文件保留。";
        return 0;
    }
    struct LoadedDecision {
        ReviewDecision::Action action;
        bool hasOriginal = false;
        std::string original;
        bool hasFixMeta = false;
        FixKind fixKind = FixKind::Replace;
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
        if (o.contains(QStringLiteral("original"))) {
            ld.hasOriginal = true;
            ld.original = o.value(QStringLiteral("original")).toString().toStdString();
        }
        if (o.contains(QStringLiteral("fix_kind"))) {
            ld.hasFixMeta = true;
            const QString fk = o.value(QStringLiteral("fix_kind")).toString();
            ld.fixKind = (fk == QStringLiteral("delete")) ? FixKind::Delete
                       : (fk == QStringLiteral("review_only")) ? FixKind::ReviewOnly
                       : FixKind::Replace;
            ld.suggestion = o.value(QStringLiteral("suggestion")).toString().toStdString();
            ld.safeToApply = o.value(QStringLiteral("safe_to_apply")).toBool(false);
        }
        loaded[id] = std::move(ld);
    }

    int matched = 0;
    int skippedMismatch = 0;
    if (applyChanges) issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        const auto it = loaded.find(issues_[idx].id);
        if (it != loaded.end()) {
            if (it->second.hasOriginal && it->second.original != issues_[idx].original) {
                ++skippedMismatch;
                continue;
            }
            if (applyChanges) {
                if (it->second.hasFixMeta) {
                    issues_[idx].fixKind = it->second.fixKind;
                    issues_[idx].suggestion = it->second.suggestion;
                    if (it->second.safeToApply && it->second.fixKind != FixKind::ReviewOnly &&
                        isIssueLocationEditable(issues_[idx])) {
                        issues_[idx].safeToOfferApply = true;
                    }
                    item->setText(3, formatSuggestionColumn(issues_[idx]));
                }
                decisionMap_[issues_[idx].id] = it->second.action;
                decisions_.push_back({issues_[idx].id, it->second.action});
                const QString label = it->second.action == ReviewDecision::Action::Accepted ? QString::fromUtf8("已接受") :
                    it->second.action == ReviewDecision::Action::Ignored ? QString::fromUtf8("已忽略") :
                    QString::fromUtf8("已加入词典");
                item->setText(4, label);
            }
            ++matched;
        }
    }
    if (applyChanges) issueTree_->setUpdatesEnabled(true);

    const std::string savedModelId = root.value(QStringLiteral("model_id")).toString().toStdString();
    const std::string savedModelVer = root.value(QStringLiteral("model_version")).toString().toStdString();
    const bool modelChanged = !savedModelId.empty() &&
        (savedModelId != result_->modelId || savedModelVer != result_->modelVersion);
    if (applyChanges && matched > 0) {
        sessionNotice_ = QString::fromUtf8("已从会话恢复 %1 条审阅记录。").arg(matched);
        if (modelChanged || skippedMismatch > 0) {
            sessionNotice_ += QString::fromUtf8("（模型或模式已切换，仅恢复匹配的审阅项）");
        }
    } else if (matched == 0 && modelChanged && !loaded.empty()) {
        sessionNotice_ = QString::fromUtf8("提示：当前模型/模式与上次会话（%1）不同，未匹配的模型记录未套用。")
                             .arg(QString::fromStdString(savedModelId));
    }
    return matched;
}

int MainWindow::loadSession() {
    return inspectOrApplySession(true);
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
                ? QString::fromUtf8("模型包已配置就绪，可点击“深度模型校审”执行检查")
                : QString::fromUtf8("模型配置已保存（当前使用 19 类本地增强规则引擎）"),
            4000);
    }
}

void MainWindow::onOpenBatchReview() {
    const QString docType = docTypeCombo_ ? docTypeCombo_->currentData().toString() : QStringLiteral("all");
    BatchReviewDialog dlg(service_.userDictPath(), service_.userTermDictPath(),
                          service_.userRulesOverridePath(), docType, this,
                          service_.userRulesPackPath(), service_.userModelConfigPath());
    connect(&dlg, &BatchReviewDialog::openFileRequested, this, [this, &dlg](const QString& path) {
        dlg.accept();
        requestOpenDocument(path, true);
    });
    dlg.exec();
}

std::vector<int> MainWindow::collectVisibleCorrectableCandidates(int* reviewOnlyCountOut) const {
    std::vector<int> cands;
    int revOnly = 0;
    if (!hasResult_ || !issueTree_) {
        if (reviewOnlyCountOut) *reviewOnlyCountOut = 0;
        return cands;
    }
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        const auto* item = issueTree_->topLevelItem(i);
        if (item->isHidden()) continue;
        const int idx = item->data(0, Qt::UserRole).toInt();
        const Issue& iss = issues_[idx];
        if (decisionMap_.find(iss.id) != decisionMap_.end()) continue;
        if (iss.fixKind == FixKind::ReviewOnly ||
            (iss.fixKind == FixKind::Replace && iss.suggestion.empty()) ||
            !isIssueLocationEditable(iss)) {
            ++revOnly;
            continue;
        }
        cands.push_back(idx);
    }
    if (reviewOnlyCountOut) *reviewOnlyCountOut = revOnly;
    return cands;
}

int MainWindow::applyBatchAcceptedIds(const std::vector<std::string>& issueIds) {
    if (!hasResult_ || busy_ || issueIds.empty()) return 0;
    pendingSessionCount_ = 0;
    updateSessionBanner();

    std::set<std::string> wanted(issueIds.begin(), issueIds.end());
    std::unordered_map<std::string, std::vector<Span>> occupiedByBlock;
    for (const auto& iss : issues_) {
        const auto dit = decisionMap_.find(iss.id);
        if (dit != decisionMap_.end() && dit->second == ReviewDecision::Action::Accepted &&
            isIssueAutoApplicable(iss)) {
            occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
        }
    }
    auto overlaps = [&](const std::string& bid, const Span& sp) -> bool {
        const auto it = occupiedByBlock.find(bid);
        if (it == occupiedByBlock.end()) return false;
        for (const auto& ex : it->second) {
            if (sp.startCp < ex.endCp && ex.startCp < sp.endCp) return true;
        }
        return false;
    };

    int count = 0;
    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        Issue& iss = issues_[idx];
        if (!wanted.count(iss.id)) continue;
        if (decisionMap_.find(iss.id) != decisionMap_.end()) continue;
        if (iss.fixKind == FixKind::ReviewOnly) continue;
        if (iss.fixKind == FixKind::Replace && iss.suggestion.empty()) continue;
        if (!isIssueLocationEditable(iss)) continue;
        if (overlaps(iss.anchor.blockId, iss.anchor.span)) continue;

        iss.safeToOfferApply = true;
        occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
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
        persistSession();
    }
    return count;
}

void MainWindow::onOpenBatchAcceptDialog() {
    if (!hasResult_ || busy_) return;
    int revOnly = 0;
    const auto cands = collectVisibleCorrectableCandidates(&revOnly);
    if (cands.empty()) {
        statusBar()->showMessage(
            revOnly > 0
                ? QString::fromUtf8("当前列表剩余 %1 项均为人工核阅提示，请逐条核对").arg(revOnly)
                : QString::fromUtf8("当前筛选范围内没有待采纳的可更正建议"),
            3000);
        return;
    }

    std::vector<Span> occSpans;
    std::vector<std::string> occBlocks;
    for (const auto& iss : issues_) {
        const auto dit = decisionMap_.find(iss.id);
        if (dit != decisionMap_.end() && dit->second == ReviewDecision::Action::Accepted &&
            isIssueAutoApplicable(iss)) {
            occSpans.push_back(iss.anchor.span);
            occBlocks.push_back(iss.anchor.blockId);
        }
    }

    BatchAcceptDialog dlg(issues_, blocks_, cands, occSpans, occBlocks, revOnly, this);
    if (dlg.exec() == QDialog::Accepted) {
        const int n = applyBatchAcceptedIds(dlg.selectedIssueIds());
        statusBar()->showMessage(
            QString::fromUtf8("已按勾选确认采纳 %1 处修改建议（支持随时单条或全部撤销）").arg(n),
            4500);
    }
}

int MainWindow::acceptAll(bool visibleOnly) {
    if (!hasResult_ || busy_) return 0;
    pendingSessionCount_ = 0;
    updateSessionBanner();
    int count = 0;

    // 记录每个段落已占用的区间，防止不同规则同位置重叠修改
    std::unordered_map<std::string, std::vector<Span>> occupiedByBlock;
    for (const auto& iss : issues_) {
        const auto dit = decisionMap_.find(iss.id);
        if (dit != decisionMap_.end() && dit->second == ReviewDecision::Action::Accepted &&
            isIssueAutoApplicable(iss)) {
            occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
        }
    }

    auto overlaps = [&](const std::string& bid, const Span& sp) -> bool {
        const auto it = occupiedByBlock.find(bid);
        if (it == occupiedByBlock.end()) return false;
        for (const auto& ex : it->second) {
            if (sp.startCp < ex.endCp && ex.startCp < sp.endCp) return true;
        }
        return false;
    };

    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (visibleOnly && item->isHidden()) continue;
        const int idx = item->data(0, Qt::UserRole).toInt();
        Issue& iss = issues_[idx];
        if (decisionMap_.find(iss.id) != decisionMap_.end()) continue;

        // 严格商业化准则：人工核阅提示项（如缺文号/缺附件/无效日期）绝不参与批量自动改写，保留待人工核对
        if (iss.fixKind == FixKind::ReviewOnly) continue;
        if (iss.fixKind == FixKind::Replace && iss.suggestion.empty()) continue;
        if (!isIssueLocationEditable(iss)) continue;
        if (overlaps(iss.anchor.blockId, iss.anchor.span)) continue;

        iss.safeToOfferApply = true;
        occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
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
        persistSession();
    }
    return count;
}

void MainWindow::onAcceptAll() {
    const int n = acceptAll(true);
    int manualLeft = 0;
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (item->isHidden()) continue;
        const int idx = item->data(0, Qt::UserRole).toInt();
        if (decisionMap_.find(issues_[idx].id) == decisionMap_.end()) ++manualLeft;
    }
    if (n > 0) {
        const QString msg = (manualLeft > 0)
            ? QString::fromUtf8("已一键自动更正 %1 处问题；另有 %2 处人工核阅提示保留待查").arg(n).arg(manualLeft)
            : QString::fromUtf8("已一键自动更正全部 %1 处问题，定稿预览已同步就绪").arg(n);
        statusBar()->showMessage(msg, 4500);
    } else {
        statusBar()->showMessage(
            manualLeft > 0
                ? QString::fromUtf8("剩余 %1 项均为人工核阅提示，请逐条核实").arg(manualLeft)
                : QString::fromUtf8("当前列表没有待更正的问题"),
            3000);
    }
}

int MainWindow::acceptAllSafe() {
    if (!hasResult_ || busy_) return 0;
    pendingSessionCount_ = 0;
    updateSessionBanner();
    int count = 0;
    std::unordered_map<std::string, std::vector<Span>> occupiedByBlock;
    for (const auto& iss : issues_) {
        const auto dit = decisionMap_.find(iss.id);
        if (dit != decisionMap_.end() && dit->second == ReviewDecision::Action::Accepted &&
            isIssueAutoApplicable(iss)) {
            occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
        }
    }
    auto overlaps = [&](const std::string& bid, const Span& sp) -> bool {
        const auto it = occupiedByBlock.find(bid);
        if (it == occupiedByBlock.end()) return false;
        for (const auto& ex : it->second) {
            if (sp.startCp < ex.endCp && ex.startCp < sp.endCp) return true;
        }
        return false;
    };

    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        const Issue& iss = issues_[idx];
        if (decisionMap_.find(iss.id) == decisionMap_.end() &&
            isIssueAutoApplicable(iss) &&
            !overlaps(iss.anchor.blockId, iss.anchor.span)) {
            occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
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
        persistSession();
    }
    return count;
}

void MainWindow::onAcceptAllSafe() {
    const int n = acceptAllSafe();
    if (n > 0) {
        statusBar()->showMessage(
            QString::fromUtf8("已自动更正 %1 处高置信问题").arg(n), 3500);
    } else {
        statusBar()->showMessage(QString::fromUtf8("没有待处理的高置信自动更正建议"), 2500);
    }
}

int MainWindow::resetAllDecisions() {
    if (!hasResult_ || busy_ || decisions_.empty()) return 0;
    const int count = static_cast<int>(decisions_.size());
    decisions_.clear();
    decisionMap_.clear();
    pendingSessionCount_ = 0;
    updateSessionBanner();
    sessionNotice_.clear();
    if (originalIssues_.size() == issues_.size()) {
        issues_ = originalIssues_;
    }
    issueTree_->setUpdatesEnabled(false);
    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        const int idx = item->data(0, Qt::UserRole).toInt();
        item->setText(3, formatSuggestionColumn(issues_[idx]));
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
    persistSession();
    return count;
}

void MainWindow::onResetAllDecisions() {
    const int n = resetAllDecisions();
    if (n > 0) {
        statusBar()->showMessage(QString::fromUtf8("已撤销全部 %1 条更正与审阅状态，文稿已恢复原貌").arg(n), 3500);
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
    if (idx < 0 || idx >= static_cast<int>(issues_.size())) return;

    Issue& iss = issues_[idx];
    const bool willEdit = iss.fixKind != FixKind::ReviewOnly || !suggestionEdit_->text().isEmpty();
    if (willEdit && isIssueLocationEditable(iss)) {
        for (const auto& other : issues_) {
            const auto decision = decisionMap_.find(other.id);
            if (other.id != iss.id && other.anchor.blockId == iss.anchor.blockId &&
                decision != decisionMap_.end() && decision->second == ReviewDecision::Action::Accepted &&
                isIssueAutoApplicable(other) && iss.anchor.span.startCp < other.anchor.span.endCp &&
                other.anchor.span.startCp < iss.anchor.span.endCp) {
                statusBar()->showMessage("此处已有已接受的修改，请先撤销重叠项后再接受", 6000);
                return;
            }
        }
    }
    const bool locSafe = isIssueLocationEditable(iss);
    const QString input = suggestionEdit_->text();

    if (iss.fixKind == FixKind::Replace) {
        if (!input.isEmpty()) {
            iss.suggestion = input.toStdString();
        } else {
            // 用户主动清空替换框 → 转为删除该原文片段
            iss.fixKind = FixKind::Delete;
            iss.suggestion.clear();
        }
        if (locSafe) iss.safeToOfferApply = true;
    } else if (iss.fixKind == FixKind::Delete) {
        if (!input.isEmpty()) {
            // 用户在删除项中输入了文字 → 转为替换为该文字
            iss.fixKind = FixKind::Replace;
            iss.suggestion = input.toStdString();
        } else {
            iss.suggestion.clear();
        }
        if (locSafe) iss.safeToOfferApply = true;
    } else {
        // ReviewOnly（人工核阅提示项）：输入框初始为空！
        // 仅当用户在输入框内显式键入了目标替换词时才执行替换，否则只标记“已核阅”，绝不改动正文！
        if (!input.isEmpty() && locSafe) {
            iss.fixKind = FixKind::Replace;
            iss.suggestion = input.toStdString();
            iss.safeToOfferApply = true;
        } else {
            iss.suggestion.clear();
            iss.safeToOfferApply = false;
        }
    }

    for (int i = 0; i < issueTree_->topLevelItemCount(); ++i) {
        auto* item = issueTree_->topLevelItem(i);
        if (item->data(0, Qt::UserRole).toInt() == idx) {
            item->setText(3, formatSuggestionColumn(iss));
            break;
        }
    }

    recordDecision(iss, ReviewDecision::Action::Accepted);
    if (currentIndex() == idx) showIssueCard(iss);
    const bool autoFixed = isIssueAutoApplicable(iss);
    statusBar()->showMessage(
        autoFixed
            ? QString::fromUtf8("已在正文中自动更正（点击“导出更正后文档”可保存干净副本）")
            : QString::fromUtf8("已标记为人工核阅完成（未改动原文正文）"),
        3500);
    advanceIfEnabled();
}

void MainWindow::onIgnore() {
    const int idx = currentIndex();
    if (idx < 0) return;
    recordDecision(issues_[idx], ReviewDecision::Action::Ignored);
    if (currentIndex() == idx) showIssueCard(issues_[idx]);
    statusBar()->showMessage(QString::fromUtf8("已忽略该问题"), 2500);
    advanceIfEnabled();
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
            item->setText(3, formatSuggestionColumn(issues_[idx]));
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
    persistSession();
    statusBar()->showMessage(QString::fromUtf8("已撤销该条更正并恢复原文"), 2500);
}

void MainWindow::onAddToDict() {
    const int idx = currentIndex();
    if (idx < 0) return;
    const QString term = QString::fromStdString(issues_[idx].original).trimmed();
    if (term.isEmpty()) {
        statusBar()->showMessage(QString::fromUtf8("无可加入白名单的原文"), 3000);
        return;
    }
    const bool ok = service_.addToUserDict(term);
    if (ok) recordDecision(issues_[idx], ReviewDecision::Action::AddedToDict);
    if (ok) {
        showIssueCard(issues_[idx]);
        statusBar()->showMessage(
            QString::fromUtf8("已加入英文白名单：%1（%2）").arg(term,
                service_.userDictPath()), 4000);
        advanceIfEnabled();
    } else {
        statusBar()->showMessage(QString::fromUtf8("加入白名单失败"), 3000);
    }
}

void MainWindow::onShortcutHelp() {
    QMessageBox::information(
        this,
        QString::fromUtf8("快捷键与双轨校审业务指南"),
        QString::fromUtf8(
            "<h3>商业化双轨校审逻辑</h3>"
            "<ul>"
            "<li><b>自动更正项（替换 / 删除）</b>：错别字、漏字、标点、多余空格、发文字号、百分数区间、单位大小写、标题跳号、专名映射等，点击<b>接受更正</b>或<b>一键全部更正</b>后直接在正文中完成干净更正。</li>"
            "<li><b>人工核阅项（安全提示）</b>：缺少公文要素（文号/落款/成文日期）、缺少附件清单、不存在的日期、前后数值矛盾等，系统仅提供核阅提示，<b>绝不把说明文字写入文档</b>。</li>"
            "</ul>"
            "<h3>常用快捷键</h3>"
            "<ul>"
            "<li><b>Ctrl + O</b>：打开 DOCX / TXT 文档（支持直接拖放文件）</li>"
            "<li><b>F5</b>：开始校审（19 类内置规则引擎）</li>"
            "<li><b>Alt + A</b>：接受当前更正 / 标记已核阅（默认自动跳至下一条）</li>"
            "<li><b>Ctrl + Shift + A</b>：一键全部自动更正</li>"
            "<li><b>Alt + I</b>：忽略当前问题</li>"
            "<li><b>Alt + Z</b>：撤销当前问题更正并恢复原文</li>"
            "<li><b>Alt + ↓</b>：定位下一条待处理问题</li>"
            "<li><b>Ctrl + S</b>：导出审阅报告（HTML / JSON）</li>"
            "<li><b>Ctrl + Shift + S</b>：导出更正后的干净文档副本（DOCX / TXT）</li>"
            "</ul>"));
}

void MainWindow::onAbout() {
    QMessageBox::about(
        this,
        QString::fromUtf8("关于%1").arg(QString::fromUtf8(PROOFREADER_APP_NAME)),
        QString::fromUtf8(
            "<h3 style='margin-bottom:4px;'>%1</h3>"
            "<p style='margin-top:0;color:#475569;'>版本：<b>v%2</b>（构建日期：%3 · 架构：%4）</p>"
            "<p>面向党政机关与政企办公场景的轻量级、商业化<b>纯离线公文智能校审工作台</b>。</p>"
            "<ul>"
            "<li><b>19 类精悍内置规则引擎 + ONNX INT8 轻量中文纠错模型</b>：支持 hfl/rbt3（~36MB）与 albert-tiny-chinese（~5MB）本地离线推理，叠加同音/形近混淆集守卫，覆盖错别字、漏字、否定失当、句式杂糅、发文字号六角括号规范、百分数/概数/倍数规范、法定计量单位大小写及全文一致性检查，并预留 ELECTRA/KenLM/GGUF 扩展管理槽位。</li>"
            "<li><b>定稿级自动更正工作流</b>：严格分离自动更正与人工核阅提示，接受即在窗口生成干净定稿并自动推进下一条。</li>"
            "<li><b>安全红线承诺</b>：100% 本地离线运行，零网络外发；原文档严格只读，仅输出全新修订副本。</li>"
            "</ul>"
            "<p style='color:#64748B;font-size:12px;'>开源组件致谢：Qt 5、libzip、Hunspell（详见 LICENSES.md）。<br/>"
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
    result_ = std::make_shared<ReviewResult>(result);
    hasResult_ = true;
    setBusy(false);
    blocks_ = result.blocks;
    previewStyles_ = result.snapshot.styles;
    issues_ = result.issues;
    originalIssues_ = result.issues;
    decisions_.clear();
    decisionMap_.clear();
    sessionNotice_.clear();
    populateGroups();
    populateIssues(issues_);

    // 人在环路核心原则：校审完成 100% 保持原稿不静默改写；
    // 若检测到同文档历史会话记录，仅统计匹配数并在顶部显示显式恢复提示条供用户自主决定。
    pendingSessionCount_ = inspectOrApplySession(false);
    updateSessionBanner();

    populatePreview(blocks_, false);
    refreshPreviewHighlights(-1);
    updateNoticeSummary();
    clearCard();
    currentIndex_ = -1;
    statusMode_->setText(QString::fromUtf8("模式：%1 · %2")
        .arg(lastFullMode_ ? QString::fromUtf8("深度") : QString::fromUtf8("标准"),
             QString::fromStdString(result.kind)));
    statusElapsed_->setText(QString::fromUtf8("耗时：%1 ms · 问题 %2").arg(result.elapsedMs)
        .arg(static_cast<qulonglong>(issues_.size())));
    statusElapsed_->setToolTip(QString("增量复用 %1 项，重新计算 %2 项；全文规则每次重新核对").arg(result.cacheHits).arg(result.cacheMisses));
    progressBar_->setValue(100);
    statusBar()->showMessage(
        pendingSessionCount_ > 0
            ? QString::fromUtf8("校审完成（检出 %1 项，正文保持原稿；发现 %2 条上次进度可点击恢复）")
                  .arg(issues_.size())
                  .arg(pendingSessionCount_)
            : QString::fromUtf8("校审完成，共检出 %1 项待审建议（正文保持原稿，请逐条核对或批量采纳）")
                  .arg(issues_.size()),
        4500);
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
                    if (!busy_) { requestOpenDocument(path); event->acceptProposedAction(); }
                    return;
                }
            }
        }
    }
}

}  // namespace proofreader
