// ReviewService（implement.md §P3.1 / T5）：
// 工作线程执行加载+规则+（可选）模型校审，通过 signals/slots 回报进度/完成/失败/取消；
// worker 运行于独立 QThread，不触碰任何 QWidget。完全离线，不修改原文。
#include "service/reviewService.h"

#include "common/config.h"
#include "document/documentReader.h"
#include "export/exportCommon.h"
#include "inference/cscBackend.h"
#include "rules/detectors.h"
#include "rules/hunspellEngine.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"
#include "rules/termDictionary.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <sstream>
#include <memory>

namespace proofreader {

namespace {

// Hunspell 词典解析：$PROOF_HUNSPELL_DIR > 可执行目录/../share/proofreader/dictionaries >
// 可执行目录/share/... > /usr/share/hunspell。找不到返回 false（R10 缺功能，不崩溃）。
bool resolveHunspellPaths(QString& affPath, QString& dicPath, std::string& warn) {
    QStringList dirs;
    const QByteArray envDir = qgetenv("PROOF_HUNSPELL_DIR");
    if (!envDir.isEmpty()) dirs << QString::fromUtf8(envDir);
    const QString appDir = QCoreApplication::applicationDirPath();
    dirs << QDir(appDir).filePath("../share/proofreader/dictionaries")
         << appDir + "/share/proofreader/dictionaries"
         << "/usr/share/hunspell";
    for (const QString& d : dirs) {
        const QString a = d + "/en_US.aff";
        const QString c = d + "/en_US.dic";
        if (QFileInfo::exists(a) && QFileInfo::exists(c)) {
            affPath = a;
            dicPath = c;
            return true;
        }
    }
    warn = std::string(
        "R10 英文拼写检查缺功能：未找到 en_US Hunspell 词典"
        "（可设置 PROOF_HUNSPELL_DIR 指向包含 en_US.aff/en_US.dic 的目录）");
    return false;
}

// 用户词典：每行一个词，# 注释，忽略空行（与 CLI 一致）。
std::vector<std::string> loadUserWords(const QString& path,
                                       std::vector<std::string>& warnings) {
    std::vector<std::string> words;
    if (path.isEmpty()) return words;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return words;
    const QByteArray data = f.readAll();
    std::istringstream iss(data.toStdString());
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        words.push_back(line);
    }
    return words;
}

}  // namespace

// ---------------------------------------------------------------------------
// ReviewWorker
// ---------------------------------------------------------------------------
void ReviewWorker::run() {
    QElapsedTimer timer;
    timer.start();

    emit progress(5, "加载文档");
    if (cancelled_()) {
        emit cancelled();
        return;
    }

    const auto sourceHash = exporter::fileSha256Hex(path_.toStdString());
    const AppConfig cfg = AppConfig::resolve();
    DocumentReader reader(cfg.securityLimits());
    if (!reader.load(path_.toStdString())) {
        emit failed(QString::fromStdString(reader.lastError()));
        return;
    }
    const DocumentSnapshot& snap = reader.snapshot();

    emit progress(12, "准备规则引擎");
    if (cancelled_()) {
        emit cancelled();
        return;
    }

    ReviewResult result;
    result.sourceSha256 = sourceHash;
    if (sourceHash.empty() || sourceHash != exporter::fileSha256Hex(path_.toStdString())) {
        emit failed("文档在读取期间发生变化，请重新校审");
        return;
    }
    result.snapshot = snap;
    result.warnings = snap.warnings;
    result.file = path_.toStdString();
    result.kind = snap.kind;
    result.blocks = snap.blocks;
    result.partHint = (snap.kind == "docx") ? "word/document.xml" : "document";

    // 规则包（用户导入更新包优先，否则走标准规则解析）
    std::vector<std::string> loadWarns;
    std::string rulesJson;
    if (!userRulesPackPath_.isEmpty() && QFileInfo::exists(userRulesPackPath_)) {
        QFile upf(userRulesPackPath_);
        if (upf.open(QIODevice::ReadOnly)) {
            rulesJson = upf.readAll().toStdString();
            loadWarns.push_back(QString("规则包来源：用户自定义规则包（%1）").arg(userRulesPackPath_).toStdString());
        }
    }
    if (rulesJson.empty()) {
        rulesJson = rules::resolveRulesJson("", loadWarns);
    }
    if (rulesJson.empty()) {
        result.warnings.insert(result.warnings.end(), loadWarns.begin(), loadWarns.end());
        result.error = "无法加载规则包";
        result.elapsedMs = timer.elapsed();
        emit failed(QString::fromStdString(result.error));
        return;
    }
    auto pack = rules::loadRulePack(rulesJson);
    if (!userRulesOverridePath_.isEmpty() && QFileInfo::exists(userRulesOverridePath_)) {
        QFile rof(userRulesOverridePath_);
        if (rof.open(QIODevice::ReadOnly)) {
            const auto overrides = rules::loadRuleOverrides(rof.readAll().toStdString(), loadWarns);
            rules::applyRuleOverrides(pack, overrides);
        } else {
            loadWarns.push_back(QString("无法读取用户规则配置：%1").arg(userRulesOverridePath_).toStdString());
        }
    }
    result.rulesPackVersion = pack.packageVersion;

    // 专名词典（内置 + 用户自定义合并） + 用户英文词典 + Hunspell
    std::vector<std::string> resWarns;
    const std::string termsJson = rules::builtInTerminologyJson();
    auto termDict = rules::TermDictionary::load(termsJson);
    if (!userTermDictPath_.isEmpty() && QFileInfo::exists(userTermDictPath_)) {
        QFile utf(userTermDictPath_);
        if (utf.open(QIODevice::ReadOnly)) {
            const auto userDict = rules::TermDictionary::load(utf.readAll().toStdString());
            termDict.merge(userDict);
        } else {
            resWarns.push_back(QString("无法读取用户专名词典：%1").arg(userTermDictPath_).toStdString());
        }
    }
    for (const auto& w : termDict.warnings()) resWarns.push_back(w);
    std::vector<std::string> userWords = loadUserWords(userDictPath_, resWarns);

    rules::HunspellEngine hunspell;
    QString affPath, dicPath;
    std::string spellWarn;
    if (cfg.hunspellEnabled) {
        if (!resolveHunspellPaths(affPath, dicPath, spellWarn)) {
            resWarns.push_back(spellWarn);
        } else {
            const bool loaded = hunspell.load(affPath.toStdString(), dicPath.toStdString());
            if (!loaded) {
                spellWarn = hunspell.unavailableReason();
                resWarns.push_back(spellWarn);
            }
        }
    } else {
        resWarns.push_back("配置已显式关闭 Hunspell 英文拼写检测");
    }

    rules::RuleEngine engine;
    for (auto& det : rules::makeBuiltInDetectors()) engine.registerDetector(std::move(det));
    engine.registerDetector(rules::makeTermDetector(termDict));
    engine.registerDetector(rules::makeEnglishTypoDetector(hunspell, userWords));
    engine.loadRules(pack);

    for (const auto& w : loadWarns) result.warnings.push_back(w);
    for (const auto& w : resWarns) result.warnings.push_back(w);
    for (const auto& w : engine.warnings()) result.warnings.push_back(w);

    for (const auto& r : engine.rules())
        result.rules.emplace_back(r.ruleId, r.version);

    // 规则校审（带进度 + 取消）
    emit progress(15, "规则校审中");
    rules::CheckObserver obs;
    int lastPercent = -1;
    obs.onProgress = [this, &lastPercent](int ruleIdx, int ruleTotal, int blockIdx, int blockTotal) {
        const int totalUnits = std::max(1, ruleTotal) * std::max(1, blockTotal);
        const int done = std::max(0, ruleIdx) * std::max(1, blockTotal) + std::max(0, blockIdx);
        const int pct = 15 + static_cast<int>(
            (static_cast<long long>(done) * 80) / totalUnits);
        if (pct != lastPercent) {
            lastPercent = pct;
            emit progress(pct, "规则校审中");
        }
    };
    obs.shouldCancel = [this]() { return cancelled_(); };

    std::string docType = snap.kind;
    if (!docTypeOverride_.isEmpty() && docTypeOverride_ != QStringLiteral("all"))
        docType = docTypeOverride_.toStdString();
    else if (!cfg.docType.empty() && cfg.docType != "all")
        docType = cfg.docType;
    const auto issues = engine.check(snap.blocks, docType, result.partHint, obs);
    result.issues = issues;

    if (cancelled_()) {
        result.cancelled = true;
        result.elapsedMs = timer.elapsed();
        emit cancelled();
        return;
    }

    // 模型校审（可选增强）：通过工厂选择后端（未配置模型包 → NullCscBackend；
    // 配置了模型包 → OnnxCscBackend，manifest 校验/哈希/兼容失败自动回退规则模式）。
    // 后端不可用时仅追加诚实告警，绝不伪造错字结果（implement.md 红线 / §P5.1 / T8）。
    if (fullMode_) {
        QString packDir = modelPackDir_;
        if (packDir.isEmpty()) {
            const QByteArray envPack = qgetenv("PROOF_MODEL_PACK_DIR");
            if (!envPack.isEmpty()) packDir = QString::fromUtf8(envPack);
        }
        auto backend = makeCscBackend(packDir.toStdString());
        if (!backend->available()) {
            result.warnings.push_back(
                QString("模型模式不可用（后端 %1）：%2（当前为规则模式，模型为可选增强）")
                    .arg(QString::fromStdString(backend->backendName()))
                    .arg(QString::fromStdString(backend->unavailableReason()))
                    .toStdString());
        } else {
            for (const auto& b : snap.blocks) {
                for (auto iss : backend->suggest(b)) {
                    if (iss.sourceKind.empty()) iss.sourceKind = "model";
                    result.issues.push_back(std::move(iss));
                }
            }
        }
    }

    result.ok = true;
    result.elapsedMs = timer.elapsed();
    emit progress(100, "完成");
    emit finished(std::move(result));
}

// ---------------------------------------------------------------------------
// ReviewService
// ---------------------------------------------------------------------------
ReviewService::ReviewService(QObject* parent) : QObject(parent) {
    qRegisterMetaType<ReviewResult>("ReviewResult");
}

ReviewService::~ReviewService() {
    if (thread_) {
        cancel();
        thread_->quit();
        thread_->wait();
        delete thread_;
        thread_ = nullptr;
    }
}

QString ReviewService::defaultUserDictPath() const {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString base = cfg.isEmpty()
                             ? QDir(QDir::homePath()).filePath(".proofreader")
                             : cfg;
    return base + "/user-dict.txt";
}

QString ReviewService::defaultUserTermDictPath() const {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString base = cfg.isEmpty()
                             ? QDir(QDir::homePath()).filePath(".proofreader")
                             : cfg;
    return base + "/user-terminology.json";
}

void ReviewService::setUserDictPath(const QString& path) {
    if (path.isEmpty()) {
        userDictPath_ = defaultUserDictPath();
    } else {
        userDictPath_ = path;
    }
}

void ReviewService::setUserTermDictPath(const QString& path) {
    if (path.isEmpty()) {
        userTermDictPath_ = defaultUserTermDictPath();
    } else {
        userTermDictPath_ = path;
    }
}

QString ReviewService::userTermDictPath() const {
    return userTermDictPath_.isEmpty() ? defaultUserTermDictPath() : userTermDictPath_;
}

QString ReviewService::defaultUserRulesOverridePath() const {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString base = cfg.isEmpty()
                             ? QDir(QDir::homePath()).filePath(".proofreader")
                             : cfg;
    return base + "/user-rules-override.json";
}

void ReviewService::setUserRulesOverridePath(const QString& path) {
    if (path.isEmpty()) {
        userRulesOverridePath_ = defaultUserRulesOverridePath();
    } else {
        userRulesOverridePath_ = path;
    }
}

QString ReviewService::userRulesOverridePath() const {
    return userRulesOverridePath_.isEmpty() ? defaultUserRulesOverridePath() : userRulesOverridePath_;
}

QString ReviewService::defaultUserRulesPackPath() const {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString base = cfg.isEmpty()
                             ? QDir(QDir::homePath()).filePath(".proofreader")
                             : cfg;
    return base + "/user-rules-pack.json";
}

void ReviewService::setUserRulesPackPath(const QString& path) {
    if (path.isEmpty()) {
        userRulesPackPath_ = defaultUserRulesPackPath();
    } else {
        userRulesPackPath_ = path;
    }
}

QString ReviewService::userRulesPackPath() const {
    return userRulesPackPath_.isEmpty() ? defaultUserRulesPackPath() : userRulesPackPath_;
}

QString ReviewService::defaultUserModelConfigPath() const {
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString base = cfg.isEmpty()
                             ? QDir(QDir::homePath()).filePath(".proofreader")
                             : cfg;
    return base + "/user-model-config.json";
}

void ReviewService::setUserModelConfigPath(const QString& path) {
    if (path.isEmpty()) {
        userModelConfigPath_ = defaultUserModelConfigPath();
    } else {
        userModelConfigPath_ = path;
    }
}

QString ReviewService::userModelConfigPath() const {
    return userModelConfigPath_.isEmpty() ? defaultUserModelConfigPath() : userModelConfigPath_;
}

QString ReviewService::activeModelPackDir() const {
    const QString cfgPath = userModelConfigPath();
    if (!cfgPath.isEmpty() && QFileInfo::exists(cfgPath)) {
        QFile f(cfgPath);
        if (f.open(QIODevice::ReadOnly)) {
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error == QJsonParseError::NoError && doc.isObject()) {
                const QJsonObject o = doc.object();
                if (o.value(QStringLiteral("enabled")).toBool(true)) {
                    const QString dir = o.value(QStringLiteral("model_pack_path")).toString().trimmed();
                    if (!dir.isEmpty()) return dir;
                } else {
                    return QString();  // 用户已主动禁用模型
                }
            }
        }
    }
    const QByteArray envPack = qgetenv("PROOF_MODEL_PACK_DIR");
    return envPack.isEmpty() ? QString() : QString::fromUtf8(envPack);
}

bool ReviewService::addToUserDict(const QString& term) {
    const QString trimmed = term.trimmed();
    if (trimmed.isEmpty() || trimmed.contains('\n') || trimmed.contains('\r') || trimmed.startsWith('#')) return false;
    const QString path = userDictPath_.isEmpty() ? defaultUserDictPath() : userDictPath_;

    // 幂等：已存在则不重复追加。
    QStringList existing;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QByteArray data = f.readAll();
        std::istringstream iss(data.toStdString());
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            if (line == trimmed.toStdString()) {
                emit dictUpdated(path);
                return true;  // 已存在
            }
            existing << QString::fromStdString(line);
        }
        f.close();
    }

    // 仅写入用户目录，绝不改动系统文件。
    const QDir dir = QFileInfo(path).absoluteDir();
    if (!dir.mkpath(".")) {
        return false;
    }
    if (!f.open(QIODevice::Append | QIODevice::Text)) return false;
    const auto bytes = (trimmed + "\n").toUtf8();
    if (f.write(bytes) != bytes.size() || !f.flush()) return false;
    f.close();

    emit dictUpdated(path);
    return true;
}

void ReviewService::startReview(const QString& path, bool fullMode,
                                const QString& docTypeOverride) {
    if (running_) return;  // 同一时刻仅一次校审
    cancelFlag_.store(false);

    thread_ = new QThread(this);
    const QString dictPath =
        userDictPath_.isEmpty() ? defaultUserDictPath() : userDictPath_;
    const QString termDictPath = userTermDictPath();
    const QString rulesOverridePath = userRulesOverridePath();
    const QString rulesPackPath = userRulesPackPath();
    const QString modelPackDir = activeModelPackDir();
    worker_ = new ReviewWorker(path, fullMode, dictPath, &cancelFlag_, nullptr,
                               termDictPath, docTypeOverride, rulesOverridePath,
                               rulesPackPath, modelPackDir);

    worker_->moveToThread(thread_);

    QObject::connect(thread_, &QThread::started, worker_, &ReviewWorker::run);
    QObject::connect(worker_, &ReviewWorker::progress,
                     this, &ReviewService::progress);
    // Deliver the public terminal signal only after thread cleanup. A caller can
    // immediately start the next review from its finished/failed/cancelled slot.
    auto result = std::make_shared<ReviewResult>();
    auto error = std::make_shared<QString>();
    auto wasCancelled = std::make_shared<bool>(false);
    QThread* t = thread_;
    QObject::connect(worker_, &ReviewWorker::finished, worker_,
        [result, t](ReviewResult r) { *result = std::move(r); t->quit(); });
    QObject::connect(worker_, &ReviewWorker::failed, worker_,
        [error, t](const QString& e) { *error = e; t->quit(); });
    QObject::connect(worker_, &ReviewWorker::cancelled, worker_,
        [wasCancelled, t]() { *wasCancelled = true; t->quit(); });
    QObject::connect(t, &QThread::finished, worker_, &QObject::deleteLater);
    QObject::connect(t, &QThread::finished, this,
        [this, t, result, error, wasCancelled]() {
            t->wait();
            running_ = false;
            worker_ = nullptr;
            thread_ = nullptr;
            t->deleteLater();
            if (*wasCancelled) emit reviewCancelled();
            else if (!error->isEmpty()) emit reviewFailed(*error);
            else emit reviewFinished(std::move(*result));
        });

    running_ = true;
    thread_->start();
}

void ReviewService::cancel() {
    cancelFlag_.store(true);
}

}  // namespace proofreader
