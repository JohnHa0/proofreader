#pragma once
// ReviewService（implement.md §P3.1 / T5）：把工作线程校审与 GUI 解耦。
// 工作对象 ReviewWorker 运行在独立 QThread，绝不触碰 QWidget；
// 结果/进度/取消均经信号-槽（跨线程 QueuedConnection）传回主线程。
// 完全离线；不修改原始文档。
#include "proofreader/api/types.h"
#include "document/documentSnapshot.h"
#include "inference/modelConfig.h"
#include "rules/blockCheckCache.h"
#include <memory>

#include <QObject>
#include <QString>
#include <QThread>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace proofreader {

struct ModelSession {
    std::string fingerprint;
    std::unique_ptr<ICscBackend> backend;
    std::string contextFingerprint;
    std::unique_ptr<ICscBackend> contextBackend;
};

// 校审产物（可跨线程按值传递，全为可拷贝类型）。
struct ReviewResult {
    DocumentSnapshot snapshot;
    std::string sourceSha256;
    std::string rulesPackVersion;
    bool ok = false;
    std::string error;      // 失败原因（ok=false 时）
    std::string file;
    std::string kind;       // docx / txt
    std::string partHint;   // word/document.xml 或 document
    std::vector<TextBlock> blocks;
    std::vector<Issue> issues;
    std::vector<std::string> warnings;
    std::vector<std::pair<std::string, std::string>> rules;  // (rule_id, version)
    bool modelUsed = false;
    std::string modelId;
    std::string modelVersion;
    int cacheHits = 0;
    int cacheMisses = 0;
    int64_t elapsedMs = 0;
    bool cancelled = false; // 是否被用户取消（结果不完整）
};

// 审阅决定（用户对待处理问题的处置，随会话保存在内存，不落盘）。
struct ReviewDecision {
    enum class Action { Accepted, Ignored, AddedToDict };
    std::string issueId;
    Action action = Action::Ignored;
};

// 工作线程对象：只做解析与规则校审，不含任何 GUI 依赖。
class ReviewWorker : public QObject {
    Q_OBJECT
public:
    ReviewWorker(const QString& path, bool fullMode, const QString& userDictPath,
                 std::atomic<bool>* cancelFlag, QObject* parent = nullptr,
                 const QString& userTermDictPath = QString(),
                 const QString& docTypeOverride = QString(),
                 const QString& userRulesOverridePath = QString(),
                 const QString& userRulesPackPath = QString(),
                 const QString& modelPackDir = QString(),
                 const QString& userModelConfigPath = QString(),
                 std::shared_ptr<rules::BlockCheckCache> cache = {},
                 std::shared_ptr<ModelSession> modelSession = {},
                 std::optional<DocumentSnapshot> inMemorySnapshot = std::nullopt)
        : QObject(parent), path_(path), fullMode_(fullMode),
          userDictPath_(userDictPath), userTermDictPath_(userTermDictPath),
          docTypeOverride_(docTypeOverride),
          userRulesOverridePath_(userRulesOverridePath),
          userRulesPackPath_(userRulesPackPath),
          modelPackDir_(modelPackDir),
          userModelConfigPath_(userModelConfigPath),
          cancelFlag_(cancelFlag), cache_(std::move(cache)),
          modelSession_(std::move(modelSession)),
          inMemorySnapshot_(std::move(inMemorySnapshot)) {}

public slots:
    void run();

signals:
    void progress(int percent, const QString& stage);
    void finished(ReviewResult result);
    void failed(const QString& error);
    void cancelled();

private:
    bool cancelled_() const { return cancelFlag_ && cancelFlag_->load(); }
    QString path_;
    bool fullMode_ = false;
    QString userDictPath_;
    QString userTermDictPath_;
    QString docTypeOverride_;
    QString userRulesOverridePath_;
    QString userRulesPackPath_;
    QString modelPackDir_;
    QString userModelConfigPath_;
    std::atomic<bool>* cancelFlag_ = nullptr;
    std::shared_ptr<rules::BlockCheckCache> cache_;
    std::shared_ptr<ModelSession> modelSession_;
    std::optional<DocumentSnapshot> inMemorySnapshot_;
};

class ReviewService : public QObject {
    Q_OBJECT
public:
    explicit ReviewService(QObject* parent = nullptr);
    ~ReviewService() override;

    // 启动一次校审（快速=规则；全面=规则+模型，无模型时模型部分降级为说明）。
    void startReview(const QString& path, bool fullMode,
                     const QString& docTypeOverride = QString());
    // 启动内存文本草稿校审（剪贴板“粘贴即审”，零临时磁盘文件落盘）。
    void startSnapshotReview(const DocumentSnapshot& snapshot, bool fullMode,
                             const QString& docTypeOverride = QString());
    // 请求取消当前校审（尽快生效，结果标记 cancelled）。
    void cancel();
    bool isRunning() const { return running_; }

    // 用户词典（加入词典）：默认位于用户目录，可显式覆盖（便于测试），不动系统文件。
    void setUserDictPath(const QString& path);
    QString userDictPath() const { return userDictPath_; }
    // 追加一个词到用户词典（去重、建目录）；成功返回 true。
    bool addToUserDict(const QString& term);

    // 用户自定义中文专名词典（GUI 可视化管理，持久化于用户目录）。
    void setUserTermDictPath(const QString& path);
    QString userTermDictPath() const;

    // 用户自定义规则启停与严重度覆盖配置（持久化于用户目录）。
    void setUserRulesOverridePath(const QString& path);
    QString userRulesOverridePath() const;

    // 用户导入/更新的外部规则包（持久化于用户目录，优先于内置规则包）。
    void setUserRulesPackPath(const QString& path);
    QString userRulesPackPath() const;

    // 离线模型配置（持久化于用户目录）。
    void setUserModelConfigPath(const QString& path);
    QString userModelConfigPath() const;
    ModelRuntimeConfig activeModelConfig() const;
    QString activeModelPackDir() const;

signals:
    void progress(int percent, const QString& stage);
    void reviewFinished(ReviewResult result);
    void reviewFailed(const QString& error);
    void reviewCancelled();
    void dictUpdated(const QString& path);

private:
    QString defaultUserDictPath() const;
    QString defaultUserTermDictPath() const;
    QString defaultUserRulesOverridePath() const;
    QString defaultUserRulesPackPath() const;
    QString defaultUserModelConfigPath() const;

    std::shared_ptr<rules::BlockCheckCache> cache_ = std::make_shared<rules::BlockCheckCache>();
    std::shared_ptr<ModelSession> modelSession_ = std::make_shared<ModelSession>();
    QThread* thread_ = nullptr;
    ReviewWorker* worker_ = nullptr;
    std::atomic<bool> cancelFlag_{false};
    bool running_ = false;
    QString userDictPath_;  // 空 = 使用默认用户目录路径
    QString userTermDictPath_;  // 空 = 使用默认用户目录路径
    QString userRulesOverridePath_;  // 空 = 使用默认用户目录路径
    QString userRulesPackPath_;  // 空 = 使用默认用户目录路径
    QString userModelConfigPath_;  // 空 = 使用默认用户目录路径
};

}  // namespace proofreader

// 跨线程按值传递信号参数（reviewFinished(ReviewResult)）需要注册元类型；
// Q_DECLARE_METATYPE 必须位于全局作用域并使用限定名。
Q_DECLARE_METATYPE(proofreader::ReviewResult)
