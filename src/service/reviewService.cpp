// ReviewService（implement.md §P3.1 / T5）：
// 工作线程执行加载+规则+（可选）模型校审，通过 signals/slots 回报进度/完成/失败/取消；
// worker 运行于独立 QThread，不触碰任何 QWidget。完全离线，不修改原文。
#include "service/reviewService.h"

#include "document/documentReader.h"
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
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <sstream>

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

    DocumentReader reader;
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
    result.file = path_.toStdString();
    result.kind = snap.kind;
    result.blocks = snap.blocks;
    result.partHint = (snap.kind == "docx") ? "word/document.xml" : "document";

    // 规则包
    std::vector<std::string> loadWarns;
    const std::string rulesJson = rules::resolveRulesJson("", loadWarns);
    if (rulesJson.empty()) {
        result.warnings.insert(result.warnings.end(), loadWarns.begin(), loadWarns.end());
        result.error = "无法加载规则包";
        result.elapsedMs = timer.elapsed();
        emit failed(QString::fromStdString(result.error));
        return;
    }
    const auto pack = rules::loadRulePack(rulesJson);

    // 专名词典 + 用户词典 + Hunspell
    std::vector<std::string> resWarns;
    const std::string termsJson = rules::builtInTerminologyJson();
    const auto termDict = rules::TermDictionary::load(termsJson);
    for (const auto& w : termDict.warnings()) resWarns.push_back(w);
    std::vector<std::string> userWords = loadUserWords(userDictPath_, resWarns);

    rules::HunspellEngine hunspell;
    QString affPath, dicPath;
    std::string spellWarn;
    if (!resolveHunspellPaths(affPath, dicPath, spellWarn)) {
        resWarns.push_back(spellWarn);
    } else {
        const bool loaded = hunspell.load(affPath.toStdString(), dicPath.toStdString());
        if (loaded)
            resWarns.push_back(QString("Hunspell 英文词典已加载：%1").arg(affPath).toStdString());
        else {
            spellWarn = hunspell.unavailableReason();
            resWarns.push_back(spellWarn);
        }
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
    obs.onProgress = [this](int ruleIdx, int ruleTotal, int blockIdx, int blockTotal) {
        const int totalUnits = std::max(1, ruleTotal) * std::max(1, blockTotal);
        const int done = std::max(0, ruleIdx - 1) * std::max(1, blockTotal) + std::max(0, blockIdx);
        const int pct = 15 + static_cast<int>(
            (static_cast<long long>(done) * 80) / totalUnits);
        emit progress(pct, "规则校审中");
    };
    obs.shouldCancel = [this]() { return cancelled_(); };

    const std::string docType = snap.kind;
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
        const QByteArray envPack = qgetenv("PROOF_MODEL_PACK_DIR");
        auto backend = makeCscBackend(envPack.constData());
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
        if (!thread_->wait(5000)) thread_->terminate();
        thread_->deleteLater();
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

void ReviewService::setUserDictPath(const QString& path) {
    if (path.isEmpty()) {
        userDictPath_ = defaultUserDictPath();
    } else {
        userDictPath_ = path;
    }
}

bool ReviewService::addToUserDict(const QString& term) {
    const QString trimmed = term.trimmed();
    if (trimmed.isEmpty()) return false;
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
    f.write((trimmed + "\n").toUtf8());
    f.close();

    emit dictUpdated(path);
    return true;
}

void ReviewService::startReview(const QString& path, bool fullMode) {
    if (running_) return;  // 同一时刻仅一次校审
    cancelFlag_.store(false);

    thread_ = new QThread(this);
    const QString dictPath =
        userDictPath_.isEmpty() ? defaultUserDictPath() : userDictPath_;
    worker_ = new ReviewWorker(path, fullMode, dictPath, &cancelFlag_, nullptr);

    worker_->moveToThread(thread_);

    QObject::connect(thread_, &QThread::started, worker_, &ReviewWorker::run);
    QObject::connect(worker_, &ReviewWorker::progress,
                     this, &ReviewService::progress);
    QObject::connect(worker_, &ReviewWorker::finished,
                     this, &ReviewService::reviewFinished);
    QObject::connect(worker_, &ReviewWorker::failed,
                     this, &ReviewService::reviewFailed);
    QObject::connect(worker_, &ReviewWorker::cancelled,
                     this, &ReviewService::reviewCancelled);

    // 任一终态信号（完成/失败/取消）触发后，退出工作线程的事件循环。
    const auto quitThread = [this]() { if (thread_) thread_->quit(); };
    QObject::connect(worker_, &ReviewWorker::finished, worker_,
                     [quitThread](ReviewResult) { quitThread(); });
    QObject::connect(worker_, &ReviewWorker::failed, worker_, quitThread);
    QObject::connect(worker_, &ReviewWorker::cancelled, worker_, quitThread);

    // 线程结束（run() 已返回、事件循环已退出）：直接删除 worker 与线程，复位 running_。
    // 在 QThread::finished 后跨线程 delete 是 Qt 文档认可的安全用法。
    QObject::connect(thread_, &QThread::finished, this,
                     [this, w = worker_, t = thread_]() {
                         running_ = false;
                         delete w;
                         delete t;
                         worker_ = nullptr;
                         thread_ = nullptr;
                     });

    running_ = true;
    thread_->start();
}

void ReviewService::cancel() {
    cancelFlag_.store(true);
}

}  // namespace proofreader
