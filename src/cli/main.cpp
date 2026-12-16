// proofreader-cli：无图形环境可运行的命令行工具（implement.md §P0.2/P1.4）
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <QElapsedTimer>
#include <QSaveFile>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#ifdef __GLIBC__
#include <gnu/libc-version.h>
#endif
#include "common/config.h"
#include "common/unicode.h"
#include "document/documentReader.h"
#include "inference/cscBackend.h"
#include "inference/reviewPolicy.h"
#include "service/reviewService.h"
#include "export/docxCopyWriter.h"
#include "export/exportCommon.h"
#include "export/reportHtml.h"
#include "export/reportJson.h"
#include "export/reportSarif.h"
#include "rules/detectors.h"
#include "rules/hunspellEngine.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"
#include "rules/termDictionary.h"
#include "version.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <fstream>
#include <sstream>
#include <unordered_map>

using namespace proofreader;
using namespace proofreader::rules;

static ModelRuntimeConfig cliModelConfig(const QString& configPath, const QString& packPath) {
    auto cfg = resolveActiveModelConfig(configPath.toStdString());
    if (!packPath.isEmpty()) {
        cfg.enabled = true;
        cfg.activeBackend = ModelBackendKind::OnnxCscEncoder;
        cfg.modelPackDir = packPath.toStdString();
    }
    return cfg;
}

static int cmdDoctor(const QString& modelConfig, const QString& modelPack) {
    std::printf("proofreader doctor\n");
    std::printf("  version      : %s\n", PROOFREADER_VERSION);
    std::printf("  build_date   : %s\n", PROOFREADER_BUILD_DATE);
    std::printf("  copyright    : %s\n", PROOFREADER_COPYRIGHT);
    std::printf("  arch         : %s\n", QSysInfo::currentCpuArchitecture().toStdString().c_str());
    std::printf("  os           : %s\n", QSysInfo::prettyProductName().toStdString().c_str());
#ifdef __GLIBC__
    std::printf("  glibc        : %s\n", gnu_get_libc_version());
#else
    std::printf("  glibc        : n/a\n");
#endif
    {
        AppConfig cfg = AppConfig::resolve();
        std::printf("  limits       : input=%zuMB, unzipped=%zuMB, members=%zu, ratio=%.1f\n",
                    cfg.maxInputBytes / (1024 * 1024),
                    cfg.maxUnzippedBytes / (1024 * 1024),
                    cfg.maxZipMembers,
                    cfg.maxCompressionRatio);
    }
#ifdef PROOF_HAVE_HUNSPELL
    std::printf("  hunspell     : built-in (enabled)\n");
#else
    std::printf("  hunspell     : NOT built (PROOF_WITH_HUNSPELL=OFF)\n");
#endif
#ifdef PROOF_HAVE_ONNX
    std::printf("  onnx_runtime : built-in CPU (PROOF_WITH_ONNX=ON)\n");
#else
    std::printf("  onnx_runtime : NOT built (PROOF_WITH_ONNX=OFF)\n");
#endif
    {
        const auto mcfg = cliModelConfig(modelConfig, modelPack);
        auto backend = makeConfiguredModelBackend(mcfg);
        const auto contextPath = resolveContextModelPack(mcfg);
        if (backend->available()) {
            std::printf("  model_backend: %s [%s v%s] (available, dir=%s)\n",
                        backend->backendName().c_str(),
                        backend->modelId().c_str(),
                        backend->modelVersion().c_str(),
                        mcfg.modelPackDir.c_str());
        } else {
            std::printf("  model_backend: %s (不可用：%s)\n",
                        backend->backendName().c_str(), backend->unavailableReason().c_str());
        }
        if (!contextPath.empty()) {
            auto context = makeCscBackend(contextPath, OnnxRuntimeOptions{mcfg.threads});
            std::printf("  expression_context: %s (%s)\n", contextPath.c_str(),
                context->available() ? "available" : context->unavailableReason().c_str());
        }
        for (const auto& slot : mcfg.extensionSlots) {
            if (slot.enabled || !slot.packDir.empty()) {
                const auto st = inspectExtensionSlotPack(slot.slotId, slot.packDir);
                std::printf("  ext_slot[%s]: %s\n", slot.slotId.c_str(), st.summary.c_str());
            }
        }
    }
    return 0;
}

// inspect：只读解析并打印文档结构（P1.4）。绝不产生修改后的 DOCX。
static int cmdInspect(const QStringList& rest, bool json) {
    QString file;
    for (int i = 0; i < rest.size(); ++i) {
        const QString a = rest.at(i);
        if (file.isEmpty()) file = a;
        else {
            std::fprintf(stderr, "inspect: 多余参数 %s\n", a.toUtf8().constData());
            return 2;
        }
    }
    if (file.isEmpty()) {
        std::fprintf(stderr, "usage: proofreader-cli inspect <file> [--json]\n");
        return 2;
    }
    AppConfig cfg = AppConfig::resolve();
    DocumentReader reader(cfg.securityLimits());
    if (!reader.load(file.toStdString())) {
        if (json) {
            QJsonObject o;
            o["file"] = file;
            o["ok"] = false;
            o["error"] = QString::fromStdString(reader.lastError());
            std::printf("%s\n", QJsonDocument(o).toJson(QJsonDocument::Compact).constData());
        } else {
            std::fprintf(stderr, "inspect 失败: %s\n", reader.lastError().c_str());
        }
        return 1;
    }
    const DocumentSnapshot& snap = reader.snapshot();
    if (json) {
        QJsonObject o;
        o["file"] = file;
        o["ok"] = true;
        o["kind"] = QString::fromStdString(snap.kind);
        QJsonArray warns;
        for (const auto& w : snap.warnings) warns.append(QString::fromStdString(w));
        o["warnings"] = warns;
        QJsonArray arr;
        for (const auto& b : snap.blocks) {
            QJsonObject bo;
            bo["id"] = QString::fromStdString(b.id);
            bo["role"] = QString::fromStdString(b.role);
            bo["cp"] = static_cast<double>(unicode::countCodePoints(b.textUtf8));
            bo["readOnly"] = b.readOnly;
            bo["unsupportedForPatch"] = b.unsupportedForPatch;
            QJsonArray notes;
            for (const auto& nt : b.notes) notes.append(QString::fromStdString(nt));
            bo["notes"] = notes;
            bo["text"] = QString::fromStdString(b.textUtf8);
            arr.append(bo);
        }
        o["blocks"] = arr;
        std::printf("%s\n", QJsonDocument(o).toJson(QJsonDocument::Indented).constData());
    } else {
        std::printf("文件     : %s\n", file.toUtf8().constData());
        std::printf("类型     : %s\n", snap.kind.c_str());
        for (const auto& w : snap.warnings)
            std::printf("警告     : %s\n", w.c_str());
        std::printf("文本块   : %zu\n", snap.blocks.size());
        for (const auto& b : snap.blocks) {
            const uint32_t cp = unicode::countCodePoints(b.textUtf8);
            std::string preview = unicode::sliceCp(b.textUtf8, 0, cp > 40 ? 40 : cp);
            std::printf("  [%s] role=%s cp=%u%s%s | %s\n",
                        b.id.c_str(), b.role.c_str(), cp,
                        b.readOnly ? " 只读" : "",
                        b.unsupportedForPatch ? " 不可回写" : "",
                        preview.c_str());
            for (const auto& nt : b.notes)
                std::printf("      注: %s\n", nt.c_str());
        }
    }
    return 0;
}

// 专名词典解析（T3）：显式路径 > $PROOFREADER_TERMS_DIR/terminology.json
// > 可执行目录/terminology.json > 内嵌词典。全程本地，不联网。
static std::string resolveTerminologyJson(const QString& explicitPath,
                                          std::vector<std::string>& warnings) {
    if (!explicitPath.isEmpty()) {
        QFile f(explicitPath);
        if (f.open(QIODevice::ReadOnly)) {
            warnings.push_back(QString("专名词典来自显式路径：%1").arg(explicitPath).toStdString());
            return QString::fromUtf8(f.readAll()).toStdString();
        }
        warnings.push_back(QString("无法读取 --terminology 指定的词典 %1，回退内嵌词典")
                               .arg(explicitPath)
                               .toStdString());
    }
    const QByteArray envDir = qgetenv("PROOFREADER_TERMS_DIR");
    if (!envDir.isEmpty()) {
        const QString p = QString::fromUtf8(envDir) + "/terminology.json";
        QFile f(p);
        if (f.open(QIODevice::ReadOnly)) {
            warnings.push_back(QString("专名词典来自环境变量目录：%1").arg(p).toStdString());
            return QString::fromUtf8(f.readAll()).toStdString();
        }
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString p2 = appDir + "/terminology.json";
    QFile f2(p2);
    if (f2.open(QIODevice::ReadOnly)) {
        warnings.push_back(QString("专名词典来自可执行目录：%1").arg(p2).toStdString());
        return QString::fromUtf8(f2.readAll()).toStdString();
    }
    warnings.push_back(std::string("专名词典使用内嵌版本（内置于二进制）"));
    return builtInTerminologyJson();
}

// Hunspell 词典解析（T3）：--dict-dir > $PROOF_HUNSPELL_DIR >
// 可执行目录/../share/proofreader/dictionaries > 可执行目录/share/...。
// 找不到时返回 false 并给出「缺功能」原因，不崩溃。
static bool resolveHunspellPaths(const QString& explicitDir,
                                 QString& affPath,
                                 QString& dicPath,
                                 std::string& warn) {
    QStringList dirs;
    if (!explicitDir.isEmpty()) {
        // 显式 --dict-dir 无效时不静默回退（诚实报告缺功能）
        dirs << explicitDir;
    } else {
        const QByteArray envDir = qgetenv("PROOF_HUNSPELL_DIR");
        if (!envDir.isEmpty()) dirs << QString::fromUtf8(envDir);
        const QString appDir = QCoreApplication::applicationDirPath();
        dirs << QDir(appDir).filePath("../share/proofreader/dictionaries")
             << appDir + "/share/proofreader/dictionaries"
             << "/usr/share/hunspell";
    }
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
        "（可用 --dict-dir 指定包含 en_US.aff/en_US.dic 的目录）");
    return false;
}

// 用户词典：每行一个词，# 开头为注释，忽略空行（T3）。
static std::vector<std::string> loadUserDict(const QString& path,
                                             std::vector<std::string>& warnings) {
    std::vector<std::string> words;
    if (path.isEmpty()) return words;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        warnings.push_back(QString("无法读取 --user-dict 文件 %1").arg(path).toStdString());
        return words;
    }
    const QByteArray data = f.readAll();
    std::istringstream iss(data.toStdString());
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        words.push_back(line);
    }
    warnings.push_back(QString("已加载用户词典 %1（%2 个词）")
                           .arg(path)
                           .arg(static_cast<qulonglong>(words.size()))
                           .toStdString());
    return words;
}

// 共享：读取文档 + 加载规则/词典 + 建引擎 + 运行校审。
// reader 由返回结构持有，snap() 在其生命周期内有效（回写需要 SourceMap）。
struct RulesRun {
    bool ok = false;
    std::string error;
    DocumentReader reader;
    std::vector<Issue> issues;
    std::vector<std::string> warnings;
    std::string rulesPackVersion;
    std::shared_ptr<rules::TermDictionary> modelProtection;
    std::vector<std::pair<std::string, std::string>> rules;  // (rule_id, version)
    const DocumentSnapshot& snap() const { return reader.snapshot(); }
};

static RulesRun runRules(const QString& file, const QString& rulesPath,
                         const QString& termsPath, const QString& dictDir,
                         const QString& userDict, const QString& configPath = QString()) {
    AppConfig cfg = AppConfig::resolve(configPath.toStdString());
    RulesRun run;
    run.reader = DocumentReader(cfg.securityLimits());
    if (!run.reader.load(file.toStdString())) {
        run.error = "读取失败: " + run.reader.lastError();
        return run;
    }
    const DocumentSnapshot& snap = run.reader.snapshot();

    std::vector<std::string> resWarns;
    QString effectiveRules = rulesPath;
    if (effectiveRules.isEmpty() && !cfg.rulesPath.empty())
        effectiveRules = QString::fromStdString(cfg.rulesPath);

    const std::string rulesJson = effectiveRules.isEmpty()
                                       ? resolveRulesJson("", resWarns)
                                       : resolveRulesJson(effectiveRules.toStdString(),
                                                          resWarns);
    if (rulesJson.empty()) {
        run.error = "无法加载规则包";
        for (const auto& w : resWarns) run.warnings.push_back(w);
        return run;
    }
    const auto pack = loadRulePack(rulesJson);
    run.rulesPackVersion = pack.packageVersion;
    for (const auto& r : pack.rules)
        run.rules.emplace_back(r.ruleId, r.version);

    // R09 专名词典、R10 英文 typo 检测器须在 loadRules 之前注册。
    const std::string termsJson = resolveTerminologyJson(termsPath, resWarns);
    const auto termDict = TermDictionary::load(termsJson);
    for (const auto& w : termDict.warnings()) resWarns.push_back(w);
    
    QString effectiveUserDict = userDict;
    if (effectiveUserDict.isEmpty() && !cfg.userDictionaryPath.empty())
        effectiveUserDict = QString::fromStdString(cfg.userDictionaryPath);
    const std::vector<std::string> userWords = loadUserDict(effectiveUserDict, resWarns);
    run.modelProtection = std::make_shared<rules::TermDictionary>(inference::modelProtectionDictionary(termDict, userWords));
    const auto explicitUserProtection = inference::explicitUserProtectionDictionary(termDict, userWords);

    HunspellEngine hunspell;
    QString affPath, dicPath;
    std::string spellWarn;
    if (cfg.hunspellEnabled) {
        if (!resolveHunspellPaths(dictDir, affPath, dicPath, spellWarn)) {
            resWarns.push_back(spellWarn);
        } else {
            const bool loaded = hunspell.load(affPath.toStdString(), dicPath.toStdString());
            if (loaded)
                resWarns.push_back(QString("Hunspell 英文词典已加载：%1")
                                       .arg(affPath)
                                       .toStdString());
            else {
                spellWarn = hunspell.unavailableReason();
                resWarns.push_back(spellWarn);
            }
        }
    } else {
        resWarns.push_back("配置已显式关闭 Hunspell 英文拼写检测");
    }

    rules::RuleEngine engine;
    for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
    engine.registerDetector(makeTermDetector(termDict));
    engine.registerDetector(makeEnglishTypoDetector(hunspell, std::move(userWords)));
    engine.loadRules(pack);

    run.warnings = resWarns;
    for (const auto& w : engine.warnings()) run.warnings.push_back(w);

    const std::string partHint = (snap.kind == "docx") ? "word/document.xml" : "document";
    const std::string docType = (!cfg.docType.empty() && cfg.docType != "all")
                                    ? cfg.docType
                                    : snap.kind;
    run.issues = engine.check(snap.blocks, docType, partHint);
    inference::protectExpressionIssues(snap.blocks, run.issues, *run.modelProtection, &explicitUserProtection);
    run.ok = true;
    return run;
}

struct CliModelOutcome {
    bool modelUsed = false;
    std::string modelPackVer;
};

static CliModelOutcome augmentRunWithModel(RulesRun& run,
                                           const ModelRuntimeConfig& mcfg,
                                           ModelSession* sharedSession = nullptr) {
    CliModelOutcome out;
    const DocumentSnapshot& snap = run.snap();
    const std::string partHint = (snap.kind == "docx") ? "word/document.xml" : "document";

    ModelSession localSession;
    ModelSession* session = sharedSession ? sharedSession : &localSession;
    const auto modelKey = modelResourceFingerprint(mcfg);
    if (!session->backend || session->fingerprint != modelKey || !session->backend->available()) {
        session->backend = makeConfiguredModelBackend(mcfg);
        session->fingerprint = modelKey;
    }
    auto* backend = session->backend.get();
    if (!backend->available()) {
        run.warnings.push_back("模型模式不可用（后端 " + backend->backendName() + "）：" +
                               backend->unavailableReason() + "（已回退规则结果）");
        return out;
    }

    out.modelPackVer = backend->modelId() + "-" + backend->modelVersion();
    const auto contextPath = resolveContextModelPack(mcfg);
    ICscBackend* activeContext = nullptr;
    if (!contextPath.empty()) {
        auto contextCfg = mcfg;
        contextCfg.modelPackDir = contextPath;
        const auto contextKey = modelResourceFingerprint(contextCfg);
        if (!session->contextBackend || session->contextFingerprint != contextKey || !session->contextBackend->available()) {
            session->contextBackend = makeCscBackend(contextPath, OnnxRuntimeOptions{mcfg.threads});
            session->contextFingerprint = contextKey;
        }
        if (session->contextBackend->available()) {
            activeContext = session->contextBackend.get();
        } else {
            run.warnings.push_back("上下文语言模型不可用，已使用主模型独立解码：" + session->contextBackend->unavailableReason());
        }
    }
    if (activeContext && std::any_of(run.issues.begin(), run.issues.end(), [](const auto& issue) {
        return issue.sourceId == "LANG.EXPRESSION" && issue.fixKind != FixKind::ReviewOnly;
    })) {
        inference::refineExpressionIssues(*activeContext, snap.blocks, run.issues, nullptr, "");
    }

    std::unordered_map<std::string, std::vector<Span>> occupiedByBlock;
    std::unordered_map<std::string, size_t> blockOrder;
    for (size_t bi = 0; bi < snap.blocks.size(); ++bi) blockOrder[snap.blocks[bi].id] = bi;
    for (const auto& rIss : run.issues) {
        if (rIss.fixKind != FixKind::ReviewOnly && rIss.anchor.span.endCp > rIss.anchor.span.startCp)
            occupiedByBlock[rIss.anchor.blockId].push_back(rIss.anchor.span);
    }
    const auto selected = inference::modelBlockSelection(snap.blocks, run.issues, mcfg.suspectOnly);
    if (mcfg.suspectOnly) run.warnings.push_back("模型仅复核规则疑点及相邻段落，可能漏检其他段落。");
    for (size_t bi = 0; bi < snap.blocks.size(); ++bi) {
        if (!selected[bi]) continue;
        out.modelUsed = true;
        const auto& b = snap.blocks[bi];
        const auto protectedTerms = run.modelProtection->match(b.textUtf8, false);
        const auto rawModelIssues = backend->suggest(b);
        for (auto iss : inference::verifyCscCandidatesWithContext(rawModelIssues, b, activeContext, mcfg.accuracyProfile)) {
            if (inference::overlapsProtectedTerm(iss, protectedTerms)) continue;
            bool ov = false;
            for (const auto& ex : occupiedByBlock[iss.anchor.blockId]) {
                if (iss.anchor.span.startCp < ex.endCp && ex.startCp < iss.anchor.span.endCp) {
                    ov = true;
                    break;
                }
            }
            if (ov) continue;
            if (iss.anchor.part.empty()) iss.anchor.part = partHint;
            if (iss.sourceKind.empty()) iss.sourceKind = "model";
            occupiedByBlock[iss.anchor.blockId].push_back(iss.anchor.span);
            run.issues.push_back(std::move(iss));
        }
        if (!backend->available()) {
            run.warnings.push_back("模型推理中断，模型校审未完成：" + backend->unavailableReason());
            break;
        }
    }
    std::stable_sort(run.issues.begin(), run.issues.end(),
                     [&](const Issue& a, const Issue& b) {
        const size_t oa = blockOrder.count(a.anchor.blockId) ? blockOrder[a.anchor.blockId] : 0;
        const size_t ob = blockOrder.count(b.anchor.blockId) ? blockOrder[b.anchor.blockId] : 0;
        if (oa != ob) return oa < ob;
        return a.anchor.span.startCp < b.anchor.span.startCp;
    });
    return out;
}

// check：规则与可选轻量模型校审。完全离线，不联网、不修改原文。
// usage: proofreader-cli check <file> [--mode rules|full] [--format json|html]
//                               [--output <path>] [--rules <path>]
//                               [--terminology <path>] [--dict-dir <path>]
//                               [--user-dict <path>] [--model-config <path>] [--model-pack <dir>]
static int cmdCheck(const QStringList& rest, const QString& mode,
                    const QString& format, const QString& output,
                    const QString& rulesPath, const QString& termsPath,
                    const QString& dictDir, const QString& userDict,
                    const QString& configPath, const QString& modelConfig, const QString& modelPack) {
    QString file;
    for (const QString& a : rest) {
        if (a.startsWith("-")) {
            std::fprintf(stderr, "check: 未知选项 %s\n", a.toUtf8().constData());
            return 2;
        } else if (file.isEmpty()) file = a;
        else {
            std::fprintf(stderr, "check: 多余参数 %s\n", a.toUtf8().constData());
            return 2;
        }
    }
    if (file.isEmpty()) {
        std::fprintf(stderr,
                     "usage: proofreader-cli check <file> [--mode rules|full] "
                     "[--format json|html|sarif|diff] [--output <path>] [--rules <path>] "
                     "[--terminology <path>] [--dict-dir <path>] [--user-dict <path>] "
                     "[--config <path>] [--model-config <path>] [--model-pack <dir>]\n");
        return 2;
    }
    if (mode != "rules" && mode != "full" && mode != "model") {
        std::fprintf(stderr, "check: --mode 仅支持 rules 或 full（规则+轻量模型）\n");
        return 2;
    }
    if (format != "json" && format != "html" && format != "sarif" && format != "diff") {
        std::fprintf(stderr, "check: --format 仅支持 json / html / sarif / diff\n");
        return 2;
    }

    if (!output.isEmpty() && QFileInfo(output).canonicalFilePath() == QFileInfo(file).canonicalFilePath()) {
        std::fprintf(stderr, "输出路径不能与源文档相同\n"); return 2;
    }
    RulesRun run = runRules(file, rulesPath, termsPath, dictDir, userDict, configPath);
    if (!run.ok) {
        std::fprintf(stderr, "check: %s\n", run.error.c_str());
        for (const auto& w : run.warnings) std::fprintf(stderr, "  %s\n", w.c_str());
        return 1;
    }
    const DocumentSnapshot& snap = run.snap();

    CliModelOutcome mOut;
    if (mode == "full" || mode == "model") {
        mOut = augmentRunWithModel(run, cliModelConfig(modelConfig, modelPack));
    }

    // 报告头元数据（issue-schema-v1）。完全离线。
    exporter::ReportMeta meta;
    meta.sourcePath = file.toStdString();
    meta.fileSha256 = exporter::fileSha256Hex(file.toStdString());
    meta.kind = snap.kind;
    meta.runMode = mOut.modelUsed ? "rules+model" : "rules";
    meta.rulesPackVersion = run.rulesPackVersion;
    meta.hasModel = mOut.modelUsed;
    meta.modelPackVersion = mOut.modelPackVer;
    meta.softwareVersion = PROOFREADER_VERSION;
    meta.platformArch = QSysInfo::currentCpuArchitecture().toStdString();
    meta.generatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    meta.warnings = run.warnings;
    meta.checkScope = "正文/标题/表格文本（按各规则范围检查）";  // V1：全文正文
    meta.uncheckedStructures = exporter::collectUncheckedStructures(snap);

    std::string report;
    if (format == "html") {
        // HTML 报告：文本全转义（防注入），无脚本、无外部资源（T3/T6）。
        report = exporter::renderHtmlReport(meta, snap, run.issues);
    } else if (format == "sarif") {
        report = exporter::renderSarifReport(meta, snap, run.issues);
    } else if (format == "diff") {
        report = exporter::renderUnifiedDiffReport(meta, snap, run.issues);
    } else {
        report = exporter::renderJsonReport(meta, snap, run.issues);
    }
    if (output.isEmpty()) {
        std::printf("%s\n", report.c_str());
    } else {
        if (format == "json") {
            if (!exporter::writeJsonReport(meta, snap, run.issues,
                                           output.toStdString())) {
                std::fprintf(stderr, "check: 无法写入 %s\n", output.toUtf8().constData());
                return 1;
            }
        } else {
            std::ofstream ofs(output.toStdString(), std::ios::binary | std::ios::trunc);
            if (!ofs) {
                std::fprintf(stderr, "check: 无法写入 %s\n", output.toUtf8().constData());
                return 1;
            }
            ofs.write(report.data(), report.size());
        }
    }
    return 0;
}

// apply：把接受的 issue 回写到【新副本】（绝不改原文）。
// usage: proofreader-cli apply <file> --output <new.docx> [--id <issue_id>]...
//        [--rules <path>] [--terminology <path>] [--dict-dir <path>] [--user-dict <path>]
// 默认：未指定 --id 时接受全部 safeToOfferApply 的 issue；指定则仅接受匹配的。
static int cmdApply(const QStringList& rest, const QString& mode, const QString& output,
                    const QStringList& ids, const QString& docxModeStr, const QString& rulesPath,
                    const QString& termsPath, const QString& dictDir,
                    const QString& userDict, const QString& configPath,
                    const QString& modelConfig, const QString& modelPack) {
    QString file;
    for (const QString& a : rest) {
        if (a.startsWith("-")) {
            std::fprintf(stderr, "apply: 未知选项 %s\n", a.toUtf8().constData());
            return 2;
        } else if (file.isEmpty()) file = a;
        else {
            std::fprintf(stderr, "apply: 多余参数 %s\n", a.toUtf8().constData());
            return 2;
        }
    }
    if (file.isEmpty() || output.isEmpty()) {
        std::fprintf(stderr,
                     "usage: proofreader-cli apply <file> --output <new.docx> "
                     "[--mode rules|full] [--docx-mode clean|track-changes|comments] "
                     "[--id <issue_id>]... [--config <path>] "
                     "[--model-config <path>] [--model-pack <dir>]\n");
        return 2;
    }
    if (mode != "rules" && mode != "full" && mode != "model") {
        std::fprintf(stderr, "apply: --mode 仅支持 rules 或 full\n");
        return 2;
    }
    exporter::DocxExportMode exportMode = exporter::DocxExportMode::CleanCopy;
    if (docxModeStr == "clean" || docxModeStr.isEmpty()) {
        exportMode = exporter::DocxExportMode::CleanCopy;
    } else if (docxModeStr == "track-changes") {
        exportMode = exporter::DocxExportMode::TrackChanges;
    } else if (docxModeStr == "comments") {
        exportMode = exporter::DocxExportMode::TrackChangesWithComments;
    } else {
        std::fprintf(stderr, "apply: --docx-mode 仅支持 clean / track-changes / comments\n");
        return 2;
    }
    if (!output.isEmpty() && QFileInfo(output).canonicalFilePath() == QFileInfo(file).canonicalFilePath()) {
        std::fprintf(stderr, "输出路径不能与源文档相同\n"); return 2;
    }
    RulesRun run = runRules(file, rulesPath, termsPath, dictDir, userDict, configPath);
    if (!run.ok) {
        std::fprintf(stderr, "apply: %s\n", run.error.c_str());
        for (const auto& w : run.warnings) std::fprintf(stderr, "  %s\n", w.c_str());
        return 1;
    }
    if (mode == "full" || mode == "model") {
        augmentRunWithModel(run, cliModelConfig(modelConfig, modelPack));
    }
    const DocumentSnapshot& snap = run.snap();

    // 组装回写决定：默认接受全部 safeToOfferApply（模型建议默认 safeToOfferApply=false 不会误自动改写）；
    // 显式通过 --id 指定的匹配项允许受控写回（仍须通过非 ReviewOnly 校验）。
    std::vector<exporter::ApplyDecision> decisions;
    for (const auto& iss : run.issues) {
        exporter::ApplyDecision d;
        d.issue = iss;
        if (ids.isEmpty()) {
            d.accepted = iss.safeToOfferApply;
        } else {
            for (const QString& id : ids) {
                if (id == QString::fromStdString(iss.id) && iss.fixKind != FixKind::ReviewOnly) {
                    d.accepted = true;
                    d.issue.safeToOfferApply = true;
                    break;
                }
            }
        }
        decisions.push_back(std::move(d));
    }

    const AppConfig cfg = AppConfig::resolve(configPath.toStdString());
    exporter::DocxExportOptions docxOpts;
    docxOpts.mode = exportMode;
    docxOpts.author = "公文智能校审系统";
    docxOpts.timestampIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    if (exportMode == exporter::DocxExportMode::TrackChangesWithComments) {
        for (const auto& d : decisions) {
            if (!d.accepted || !d.issue.safeToOfferApply || d.issue.fixKind == FixKind::ReviewOnly) {
                docxOpts.commentIssues.push_back(d.issue);
            }
        }
    }
    const exporter::WriteResult r =
        exporter::DocxCopyWriter::writeCopy(file.toStdString(), output.toStdString(),
                                            decisions, snap, cfg.securityLimits(), docxOpts);
    if (!r.ok) {
        std::fprintf(stderr, "apply 失败: %s\n", r.error.c_str());
        return 1;
    }
    std::printf("apply 完成: %s\n", output.toUtf8().constData());
    std::printf("  已回写 : %d\n", r.applied);
    if (exportMode == exporter::DocxExportMode::TrackChangesWithComments) {
        std::printf("  已批注 : %d\n", r.commented);
    }
    std::printf("  跳过   : %d\n", r.skipped);
    std::printf("  源SHA256(前): %s\n", r.sourceSha256Before.c_str());
    std::printf("  源SHA256(后): %s\n", r.sourceSha256After.c_str());
    const bool srcUnchanged =
        !r.sourceSha256Before.empty() && r.sourceSha256Before == r.sourceSha256After;
    std::printf("  源未变 : %s\n", srcUnchanged ? "是" : "否");
    return srcUnchanged ? 0 : 1;
}

// Repeated end-to-end measurements, including parsing, dictionary setup, rules and optional retained-session model.
static int cmdBench(const QStringList& rest, const QString& mode, const QString& iterations,
                    const QString& output, const QString& rulesPath,
                    const QString& termsPath, const QString& dictDir, const QString& userDict,
                    const QString& configPath, const QString& modelConfig, const QString& modelPack) {
    bool valid = false;
    const int count = iterations.toInt(&valid);
    if (rest.size() != 1 || !valid || count < 1 || count > 1000) {
        std::fprintf(stderr,
                     "usage: proofreader-cli bench <file> [--mode rules|full] "
                     "[--iterations 1..1000] [--output result.json] "
                     "[--model-config <path>] [--model-pack <dir>]\n");
        return 2;
    }
    if (mode != "rules" && mode != "full" && mode != "model") {
        std::fprintf(stderr, "bench: --mode 仅支持 rules 或 full\n");
        return 2;
    }
    if (!output.isEmpty() && QFileInfo(output).canonicalFilePath() == QFileInfo(rest[0]).canonicalFilePath()) {
        std::fprintf(stderr, "bench: 输出路径不能与源文档相同\n"); return 2;
    }
    const bool wantModel = (mode == "full" || mode == "model");
    const ModelRuntimeConfig mcfg = wantModel ? cliModelConfig(modelConfig, modelPack) : ModelRuntimeConfig{};
    ModelSession sharedSession;
    bool modelUsed = false;
    std::string modelVer;
    std::vector<double> samples;
    size_t issueCount = 0;
    uint64_t chars = 0;
    for (int i = 0; i < count; ++i) {
        QElapsedTimer timer;
        timer.start();
        auto run = runRules(rest[0], rulesPath, termsPath, dictDir, userDict, configPath);
        if (!run.ok) { std::fprintf(stderr, "bench: %s\n", run.error.c_str()); return 1; }
        if (wantModel) {
            const auto mOut = augmentRunWithModel(run, mcfg, &sharedSession);
            modelUsed = mOut.modelUsed;
            modelVer = mOut.modelPackVer;
        }
        samples.push_back(timer.nsecsElapsed() / 1000000.0);
        issueCount = run.issues.size();
        if (i == 0) for (const auto& b : run.snap().blocks) chars += unicode::countCodePoints(b.textUtf8);
    }
    std::sort(samples.begin(), samples.end());
    const auto percentile = [&](int p) { return samples[(count * p + 99) / 100 - 1]; };
    QJsonObject report;
    report["platform_arch"] = QSysInfo::currentCpuArchitecture();
    report["software_version"] = PROOFREADER_VERSION;
    report["document"] = rest[0];
    report["run_mode"] = modelUsed ? "rules+model" : "rules";
    report["model_used"] = modelUsed;
    if (!modelVer.empty()) report["model_pack_version"] = QString::fromStdString(modelVer);
    report["iterations"] = count;
    report["input_chars"] = static_cast<qint64>(chars);
    report["issues_count"] = static_cast<qint64>(issueCount);
    report["min_ms"] = samples.front();
    report["p50_ms"] = percentile(50);
    report["p95_ms"] = percentile(95);
    report["measurement"] = modelUsed
        ? "parse + resource initialization + rules + retained-session ONNX model; excludes process startup and report rendering"
        : "parse + resource initialization + rules; excludes process startup and report rendering";
    const QByteArray bytes = QJsonDocument(report).toJson();
    if (output.isEmpty()) std::fwrite(bytes.constData(), 1, bytes.size(), stdout);
    else {
        QSaveFile file(output);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            std::fprintf(stderr, "bench: 无法写入结果\n"); return 1;
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("proofreader");
    QCoreApplication::setApplicationVersion(PROOFREADER_VERSION);
    QCommandLineParser parser;
    parser.setApplicationDescription("轻量级离线公文智能校审系统（21 类规则 + ONNX INT8 轻量模型）");
    parser.addHelpOption();
    QCommandLineOption versionOpt({"V", "version"}, "打印版本");
    parser.addOption(versionOpt);
    QCommandLineOption jsonOpt("json", "inspect 以 JSON 输出");
    parser.addOption(jsonOpt);
    // 子命令（如 check）的选项在此声明以避免顶层解析报错；实际语义由各 handler 解释
    QCommandLineOption modeOpt("mode", "check/apply: 校审模式", "rules", "rules");
    QCommandLineOption formatOpt("format", "check: 输出格式（json|html|sarif|diff）", "json", "json");
    QCommandLineOption docxModeOpt("docx-mode", "apply: Word 导出模式（clean|track-changes|comments）", "mode", "clean");
    QCommandLineOption outputOpt("output", "check/apply: 结果输出路径", "path");
    QCommandLineOption rulesOpt("rules", "check: 规则包路径", "path");
    QCommandLineOption termsOpt("terminology", "check: 专名词典 JSON 路径", "path");
    QCommandLineOption dictDirOpt("dict-dir", "check: Hunspell 词典目录", "path");
    QCommandLineOption userDictOpt("user-dict", "check: 用户词典文件路径", "path");
    QCommandLineOption idOpt("id", "apply: 仅接受匹配的 issue_id（可多次）", "issue_id");
    QCommandLineOption configOpt("config", "配置文件路径", "path");
    QCommandLineOption modelConfigOpt("model-config", "doctor/check: 模型配置 JSON 路径", "path");
    QCommandLineOption modelPackOpt("model-pack", "doctor/check: 指定本地模型包，优先于配置文件", "directory");
    parser.addOption(modelConfigOpt);
    parser.addOption(modelPackOpt);
    parser.addOption(modeOpt);
    parser.addOption(formatOpt);
    parser.addOption(docxModeOpt);
    parser.addOption(outputOpt);
    parser.addOption(rulesOpt);
    parser.addOption(termsOpt);
    parser.addOption(dictDirOpt);
    parser.addOption(userDictOpt);
    parser.addOption(idOpt);
    parser.addOption(configOpt);
    QCommandLineOption iterationsOpt("iterations", "bench: 重复次数（1..1000）", "count", "5");
    parser.addOption(iterationsOpt);
    parser.addPositionalArgument("command", "doctor | inspect | check | apply | bench", "[command] [args...]");
    parser.process(app);
    if (parser.isSet(versionOpt)) {
        std::printf("proofreader %s (%s)\n%s\n",
                    PROOFREADER_VERSION, PROOFREADER_BUILD_DATE, PROOFREADER_COPYRIGHT);
        return 0;
    }
    QStringList args = parser.positionalArguments();
    if (args.isEmpty()) { std::fprintf(stderr, "usage: proofreader-cli <command>\n"); return 2; }
    std::string cmd = args.first().toStdString();
    if (cmd == "doctor") return cmdDoctor(parser.value(modelConfigOpt), parser.value(modelPackOpt));
    if (cmd == "inspect") return cmdInspect(args.mid(1), parser.isSet(jsonOpt));
    if (cmd == "check")
        return cmdCheck(args.mid(1), parser.value(modeOpt), parser.value(formatOpt),
                        parser.value(outputOpt), parser.value(rulesOpt),
                        parser.value(termsOpt), parser.value(dictDirOpt),
                        parser.value(userDictOpt), parser.value(configOpt),
                        parser.value(modelConfigOpt), parser.value(modelPackOpt));
    if (cmd == "apply")
        return cmdApply(args.mid(1), parser.value(modeOpt), parser.value(outputOpt),
                        parser.values(idOpt), parser.value(docxModeOpt), parser.value(rulesOpt),
                        parser.value(termsOpt), parser.value(dictDirOpt),
                        parser.value(userDictOpt), parser.value(configOpt),
                        parser.value(modelConfigOpt), parser.value(modelPackOpt));
    if (cmd == "bench")
        return cmdBench(args.mid(1), parser.value(modeOpt), parser.value(iterationsOpt),
                        parser.value(outputOpt), parser.value(rulesOpt),
                        parser.value(termsOpt), parser.value(dictDirOpt),
                        parser.value(userDictOpt), parser.value(configOpt),
                        parser.value(modelConfigOpt), parser.value(modelPackOpt));
    std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
    return 2;
}
