#pragma once
// 五区商业化审阅工作台（v0.5.0）：
//  (1) 菜单栏 + 工具栏  (2) 定稿级实时自动更正预览（支持留痕标记与原稿对照）
//  (3) 双轨问题列表（自动更正项 vs 人工核阅项）与一键全部更正
//  (4) 问题详情与更正操作卡片（支持删除、替换、自定义改写与自动跳下一条）
//  (5) 状态栏（含版本与版权信息）。
// 全部经 ReviewService（工作线程）校审；100% 离线，绝不修改源文档。
#include "service/reviewService.h"
#include "export/docxCopyWriter.h"
#include "service/reviewExportJob.h"

#include <QMainWindow>
#include <map>
#include <unordered_map>
#include <vector>

class QAction;
class QCheckBox;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTextEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace proofreader {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    bool openDocument(const QString& path);
    void requestOpenDocument(const QString& path, bool reviewAfter = false);
    bool isBusy() const { return busy_; }
    void requestExport(const QString& path, bool report);
    bool exportReport(const QString& path, QString& error) const;
    exporter::WriteResult exportCopy(const QString& path) const;
    bool exportTxtCopy(const QString& path, int* appliedOut = nullptr, QString* errorOut = nullptr) const;
    QString sessionFilePath() const;
    ReviewService& service() { return service_; }
    int acceptAll(bool visibleOnly = true);
    int acceptAllSafe();
    int resetAllDecisions();
    int ignoreVisibleGroup();
    int decisionCount() const { return static_cast<int>(decisions_.size()); }
    int liveAppliedCount() const { return liveAppliedCount_; }

private slots:
    void onOpen();
    void onQuickReview();
    void onFullReview();
    void onCancel();
    void onExportReport();
    void onExportCopy();
    void onOpenTermDict();
    void onOpenRuleSettings();
    void onOpenModelConfig();
    void onOpenBatchReview();
    void onAcceptAll();
    void onAcceptAllSafe();
    void onResetAllDecisions();
    void onNextPending();
    void onTogglePreviewRevised();
    void onToggleAppliedMarks();
    void onToggleBlockTags();
    void onOpenExternal();
    void onIssueSelectionChanged();
    void onFilterChanged();
    void onAccept();
    void onIgnore();
    void onResetIssue();
    void onAddToDict();
    void onShortcutHelp();
    void onAbout();
    void onProgress(int percent, const QString& stage);
    void onReviewFinished(const ReviewResult& result);
    void onReviewFailed(const QString& error);
    void onReviewCancelled();

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct IssueU16Span {
        int startU16 = 0;
        int endU16 = 0;
        int issueIndex = -1;
        bool isAppliedEdit = false;
    };

    ReviewExportJob exportJob() const;
    void adoptDocument(const QString& path, const DocumentSnapshot& snapshot);
    exporter::ReportMeta reportMeta() const;
    void updateActions();
    void updateModelStatus();
    void buildUi();
    void buildMenus();
    void setBusy(bool busy);
    void renderWelcomeGuide();
    void populatePreview(const std::vector<TextBlock>& blocks, bool preserveScroll = false);
    void populateIssues(const std::vector<Issue>& issues);
    void refreshPreviewHighlights(int focusedIssueIndex);
    void selectIssueByIndex(int issueIndex);
    void applyFilters();
    void populateGroups();
    void showIssueCard(const Issue& iss);
    void clearCard();
    void highlightIssue(int issueIndex);
    void recordDecision(const Issue& iss, ReviewDecision::Action action, bool save = true);
    void advanceIfEnabled();
    void updateNoticeSummary();
    bool saveSession() const;
    void persistSession();
    int loadSession();
    int currentIndex() const;
    bool isIssueLocationEditable(const Issue& iss) const;
    bool isIssueAutoApplicable(const Issue& iss) const;
    static QString roleLabel(const std::string& role);
    static QString categoryLabel(const std::string& cat);
    static QString formatSuggestionColumn(const Issue& iss);

    ReviewService service_;

    QAction* actOpen_ = nullptr;
    QAction* actQuick_ = nullptr;
    QAction* actFull_ = nullptr;
    QAction* actCancel_ = nullptr;
    QAction* actExportReport_ = nullptr;
    QAction* actExportCopy_ = nullptr;
    QAction* actTermDict_ = nullptr;
    QAction* actRuleSettings_ = nullptr;
    QAction* actModelConfig_ = nullptr;
    QAction* actBatchReview_ = nullptr;
    QAction* actMenuAcceptAll_ = nullptr;
    QAction* actMenuAcceptSafe_ = nullptr;
    QAction* actMenuResetAll_ = nullptr;
    QAction* actViewRevised_ = nullptr;
    QAction* actViewMarks_ = nullptr;
    QAction* actViewTags_ = nullptr;
    QComboBox* docTypeCombo_ = nullptr;

    QTextEdit* previewEdit_ = nullptr;
    QCheckBox* previewRevisedChk_ = nullptr;
    QCheckBox* showAppliedMarksChk_ = nullptr;
    QCheckBox* showBlockTagsChk_ = nullptr;
    QLabel* previewAppliedBadge_ = nullptr;
    QPushButton* openExternalBtn_ = nullptr;
    QTreeWidget* issueTree_ = nullptr;
    QComboBox* sevFilter_ = nullptr;
    QComboBox* catFilter_ = nullptr;
    QComboBox* stateFilter_ = nullptr;
    QLineEdit* searchEdit_ = nullptr;
    QComboBox* groupFilter_ = nullptr;
    QPushButton* acceptGroupBtn_ = nullptr;
    QPushButton* ignoreGroupBtn_ = nullptr;
    std::vector<QString> issueGroups_;
    QLabel* contextLabel_ = nullptr;
    QLabel* noticeLabel_ = nullptr;
    QLabel* resultCount_ = nullptr;
    QPushButton* acceptAllBtn_ = nullptr;
    QPushButton* acceptAllSafeBtn_ = nullptr;
    QPushButton* resetAllBtn_ = nullptr;
    QPushButton* nextPendingBtn_ = nullptr;

    QLineEdit* originalEdit_ = nullptr;
    QLineEdit* suggestionEdit_ = nullptr;
    QLabel* explainLabel_ = nullptr;
    QLabel* sourceLabel_ = nullptr;
    QPushButton* acceptBtn_ = nullptr;
    QPushButton* cardAcceptAllBtn_ = nullptr;
    QPushButton* ignoreBtn_ = nullptr;
    QPushButton* resetIssueBtn_ = nullptr;
    QPushButton* addDictBtn_ = nullptr;
    QCheckBox* autoNextChk_ = nullptr;

    QLabel* statusArch_ = nullptr;
    QLabel* statusMode_ = nullptr;
    QLabel* statusModel_ = nullptr;
    QLabel* statusElapsed_ = nullptr;
    QLabel* statusVersion_ = nullptr;
    QProgressBar* progressBar_ = nullptr;

    std::shared_ptr<ReviewResult> result_ = std::make_shared<ReviewResult>();
    bool hasResult_ = false;
    bool busy_ = false;
    bool opening_ = false;
    bool exporting_ = false;
    bool openCancelled_ = false;
    bool modelAvailable_ = false;
    unsigned modelProbeGeneration_ = 0;
    QString filePath_;
    bool lastFullMode_ = false;
    std::vector<TextBlock> blocks_;
    std::map<std::string, BlockStyle> previewStyles_;
    std::vector<Issue> issues_;
    std::vector<Issue> originalIssues_;
    std::vector<ReviewDecision> decisions_;
    std::unordered_map<std::string, ReviewDecision::Action> decisionMap_;
    QString sessionNotice_;
    std::vector<int> blockTextStartU16_;
    std::map<std::string, int> blockIndexById_;
    std::vector<IssueU16Span> issueU16Spans_;
    int currentIndex_ = -1;
    int liveAppliedCount_ = 0;
    std::vector<QString> renderedTexts_;
    bool renderedTags_ = false;
};

}  // namespace proofreader
