#pragma once
// 五区审阅工作区（implement.md §P3.1 / T5 / v0.4.0 增强版）：
//  (1) 菜单栏 + 工具栏  (2) Word 风格实时修改预览  (3) 可筛选问题列表与批量操作
//  (4) 可直接改写的问题详情卡片  (5) 状态栏（含版本与版权信息）。
// 全部经 ReviewService（工作线程）校审；worker 不触碰 QWidget；100% 离线。
#include "service/reviewService.h"
#include "export/docxCopyWriter.h"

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
    bool exportReport(const QString& path, QString& error) const;
    exporter::WriteResult exportCopy(const QString& path) const;
    QString sessionFilePath() const;
    ReviewService& service() { return service_; }
    int acceptAll(bool visibleOnly = true);
    int acceptAllSafe();
    int resetAllDecisions();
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
    void showIssueCard(const Issue& iss);
    void clearCard();
    void highlightIssue(int issueIndex);
    void recordDecision(const Issue& iss, ReviewDecision::Action action, bool save = true);
    void updateNoticeSummary();
    bool saveSession() const;
    int loadSession();
    int currentIndex() const;
    static QString roleLabel(const std::string& role);
    static QString categoryLabel(const std::string& cat);
    static bool isLiteralReplacementSuggestion(const Issue& iss);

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
    QAction* actViewTags_ = nullptr;
    QComboBox* docTypeCombo_ = nullptr;

    QTextEdit* previewEdit_ = nullptr;
    QCheckBox* previewRevisedChk_ = nullptr;
    QCheckBox* showBlockTagsChk_ = nullptr;
    QLabel* previewAppliedBadge_ = nullptr;
    QPushButton* openExternalBtn_ = nullptr;
    QTreeWidget* issueTree_ = nullptr;
    QComboBox* sevFilter_ = nullptr;
    QComboBox* catFilter_ = nullptr;
    QComboBox* stateFilter_ = nullptr;
    QLineEdit* searchEdit_ = nullptr;
    QLabel* noticeLabel_ = nullptr;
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

    QLabel* statusArch_ = nullptr;
    QLabel* statusMode_ = nullptr;
    QLabel* statusModel_ = nullptr;
    QLabel* statusElapsed_ = nullptr;
    QLabel* statusVersion_ = nullptr;
    QProgressBar* progressBar_ = nullptr;

    ReviewResult result_;
    bool hasResult_ = false;
    bool busy_ = false;
    bool modelAvailable_ = false;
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
};

}  // namespace proofreader
