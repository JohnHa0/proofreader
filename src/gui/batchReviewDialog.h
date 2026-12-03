#pragma once
// 目录级批量校审队列对话框（GUI）。
// 在独立工作线程顺序扫描文档并复用规则引擎/词典，支持取消、进度汇报、
// 双击跳转主窗口精审、以及导出汇总报告（HTML/JSON）。完全离线，绝不修改源文档。
#include "proofreader/api/types.h"

#include <QDialog>
#include <QString>
#include <QStringList>
#include <atomic>
#include <cstdint>
#include <vector>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QThread;

namespace proofreader {

struct BatchFileResult {
    int row = -1;
    QString filePath;
    bool ok = false;
    std::string error;
    std::string kind;
    int totalIssues = 0;
    int errorCount = 0;
    int warningCount = 0;
    int suggestionCount = 0;
    bool modelUsed = false;
    std::string modelId;
    int64_t elapsedMs = 0;
    std::vector<Issue> issues;
    std::vector<std::string> warnings;
};

class BatchReviewDialog : public QDialog {
    Q_OBJECT
public:
    explicit BatchReviewDialog(const QString& userDictPath,
                               const QString& userTermDictPath,
                               const QString& userRulesOverridePath,
                               const QString& docTypeOverride = QString(),
                               QWidget* parent = nullptr,
                               const QString& userRulesPackPath = QString(),
                               const QString& userModelConfigPath = QString());
    ~BatchReviewDialog() override;

    void addFiles(const QStringList& paths);
    int addDirectory(const QString& dirPath, bool recursive = true);
    void setFullModeEnabled(bool enabled);
    bool isFullModeEnabled() const;
    void startBatch();
    bool exportSummaryReport(const QString& outPath, QString* errorOut = nullptr) const;
    int completedCount() const;
    bool isRunning() const { return running_; }

signals:
    void openFileRequested(const QString& path);

private slots:
    void onAddFolder();
    void onAddFiles();
    void onClearList();
    void onStart();
    void onCancel();
    void onExportSummary();
    void onRowDoubleClicked(int row, int col);
    void onItemStarted(int row);
    void onItemFinished(const BatchFileResult& res);
    void onBatchFinished(bool cancelled);

private:
    void setRunningState(bool running);
    void updateSummaryLabel();

    QString userDictPath_;
    QString userTermDictPath_;
    QString userRulesOverridePath_;
    QString docTypeOverride_;
    QString userRulesPackPath_;
    QString userModelConfigPath_;

    QPushButton* addFolderBtn_ = nullptr;
    QPushButton* addFilesBtn_ = nullptr;
    QPushButton* clearBtn_ = nullptr;
    QCheckBox* recursiveChk_ = nullptr;
    QCheckBox* useModelChk_ = nullptr;
    QPushButton* startBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
    QPushButton* exportBtn_ = nullptr;

    QTableWidget* table_ = nullptr;
    QProgressBar* progressBar_ = nullptr;
    QLabel* summaryLabel_ = nullptr;

    QStringList filePaths_;
    std::vector<BatchFileResult> results_;
    QThread* thread_ = nullptr;
    std::atomic<bool> cancelFlag_{false};
    bool running_ = false;
};

}  // namespace proofreader

Q_DECLARE_METATYPE(proofreader::BatchFileResult)
