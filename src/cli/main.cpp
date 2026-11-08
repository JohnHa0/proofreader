// proofreader-cli：无图形环境可运行的命令行工具（implement.md §P0.2/P1.4）
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSysInfo>
#include <cstdio>
#include <cstring>
#include <string>
#ifdef __GLIBC__
#include <gnu/libc-version.h>
#endif
#include "common/config.h"
#include "common/unicode.h"
#include "document/documentReader.h"
#include "export/reportHtml.h"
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

using namespace proofreader;
using namespace proofreader::rules;

static int cmdDoctor() {
    std::printf("proofreader doctor\n");
    std::printf("  version      : %s\n", PROOFREADER_VERSION);
    std::printf("  build_date   : %s\n", PROOFREADER_BUILD_DATE);
    std::printf("  arch         : %s\n", QSysInfo::currentCpuArchitecture().toStdString().c_str());
    std::printf("  os           : %s\n", QSysInfo::prettyProductName().toStdString().c_str());
#ifdef __GLIBC__
    std::printf("  glibc        : %s\n", gnu_get_libc_version());
#else
    std::printf("  glibc        : n/a\n");
#endif
#ifdef PROOF_HAVE_HUNSPELL
    std::printf("  hunspell     : built-in (enabled)\n");
#else
    std::printf("  hunspell     : NOT built (PROOF_WITH_HUNSPELL=OFF)\n");
#endif
    std::printf("  model_backend: NullCscBackend (model mode not loaded)\n");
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
    DocumentReader reader;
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

// check：规则引擎校审（P2.6/T3）。完全离线，不联网、不修改原文。
// usage: proofreader-cli check <file> [--mode rules] [--format json|html]
//                               [--output <path>] [--rules <path>]
//                               [--terminology <path>] [--dict-dir <path>]
//                               [--user-dict <path>]
// 注意：顶层 QCommandLineParser 已消费子命令选项（Qt5 无 ignoreUnknownOptions），
// 故由 main 通过 parser.value() 传入；rest 仅含位置参数。
static int cmdCheck(const QStringList& rest, const QString& mode,
                    const QString& format, const QString& output,
                    const QString& rulesPath, const QString& termsPath,
                    const QString& dictDir, const QString& userDict) {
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
                     "usage: proofreader-cli check <file> [--mode rules] "
                     "[--format json|html] [--output <path>] [--rules <path>] "
                     "[--terminology <path>] [--dict-dir <path>] [--user-dict <path>]\n");
        return 2;
    }
    if (mode != "rules") {
        std::fprintf(stderr, "check: 当前仅支持 --mode rules（model 模式将在后续阶段实现）\n");
        return 2;
    }
    if (format != "json" && format != "html") {
        std::fprintf(stderr, "check: --format 仅支持 json 或 html\n");
        return 2;
    }

    DocumentReader reader;
    if (!reader.load(file.toStdString())) {
        std::fprintf(stderr, "check: 读取失败: %s\n", reader.lastError().c_str());
        return 1;
    }
    const DocumentSnapshot& snap = reader.snapshot();

    std::vector<std::string> loadWarns;
    const std::string rulesJson =
        rulesPath.isEmpty()
            ? resolveRulesJson("", loadWarns)
            : resolveRulesJson(rulesPath.toStdString(), loadWarns);
    if (rulesJson.empty()) {
        std::fprintf(stderr, "check: 无法加载规则包\n");
        for (const auto& w : loadWarns) std::fprintf(stderr, "  %s\n", w.c_str());
        return 1;
    }
    const auto pack = loadRulePack(rulesJson);

    // T3：R09 专名词典、R10 英文 typo 检测器须在 loadRules 之前注册，
    // 否则规则包中对应规则会报「无已注册检测器」。
    std::vector<std::string> resWarns;
    const std::string termsJson = resolveTerminologyJson(termsPath, resWarns);
    const auto termDict = TermDictionary::load(termsJson);
    for (const auto& w : termDict.warnings()) resWarns.push_back(w);
    std::vector<std::string> userWords = loadUserDict(userDict, resWarns);

    HunspellEngine hunspell;
    QString affPath, dicPath;
    std::string spellWarn;
    if (!resolveHunspellPaths(dictDir, affPath, dicPath, spellWarn)) {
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
    for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
    engine.registerDetector(makeTermDetector(termDict));
    engine.registerDetector(makeEnglishTypoDetector(hunspell, std::move(userWords)));
    engine.loadRules(pack);

    // 汇总警告：资源解析/词典告警 + 引擎告警（顺序稳定，便于测试）。
    std::vector<std::string> allWarns = resWarns;
    for (const auto& w : engine.warnings()) allWarns.push_back(w);

    const std::string docType = snap.kind;
    const std::string partHint = (snap.kind == "docx") ? "word/document.xml" : "document";
    const auto issues = engine.check(snap.blocks, docType, partHint);

    QJsonObject o;
    o["file"] = file;
    o["kind"] = QString::fromStdString(snap.kind);
    o["mode"] = "rules";
    QJsonArray rulesArr;
    for (const auto& r : engine.rules()) {
        QJsonObject ro;
        ro["rule_id"] = QString::fromStdString(r.ruleId);
        ro["version"] = QString::fromStdString(r.version);
        rulesArr.append(ro);
    }
    o["rules"] = rulesArr;
    QJsonArray warnsArr;
    for (const auto& w : allWarns) warnsArr.append(QString::fromStdString(w));
    o["warnings"] = warnsArr;
    QJsonArray issuesArr;
    for (const auto& is : issues) {
        QJsonObject io;
        io["id"] = QString::fromStdString(is.id);
        io["category"] = QString::fromStdString(is.category);
        io["severity"] = QString::fromStdString(is.severity);
        io["part"] = QString::fromStdString(is.anchor.part);
        io["block_id"] = QString::fromStdString(is.anchor.blockId);
        io["start_cp"] = static_cast<double>(is.anchor.span.startCp);
        io["end_cp"] = static_cast<double>(is.anchor.span.endCp);
        io["original"] = QString::fromStdString(is.original);
        io["suggestion"] = QString::fromStdString(is.suggestion);
        io["explanation"] = QString::fromStdString(is.explanation);
        QJsonObject so;
        so["kind"] = QString::fromStdString(is.sourceKind);
        so["id"] = QString::fromStdString(is.sourceId);
        so["version"] = QString::fromStdString(is.sourceVersion);
        io["source"] = so;
        io["evidence"] = QString::fromStdString(is.evidence);
        io["safe_to_offer_apply"] = is.safeToOfferApply;
        issuesArr.append(io);
    }
    o["issues"] = issuesArr;
    o["issue_count"] = static_cast<double>(issues.size());

    std::string report;
    if (format == "html") {
        // HTML 报告：文本全转义（防注入），无脚本、无外部资源（T3）。
        report = exporter::renderHtmlReport(file.toStdString(), snap.kind, "rules",
                                            allWarns, issues);
    } else {
        report = QJsonDocument(o).toJson(QJsonDocument::Indented).toStdString();
    }
    if (output.isEmpty()) {
        std::printf("%s\n", report.c_str());
    } else {
        std::ofstream ofs(output.toStdString(), std::ios::binary | std::ios::trunc);
        if (!ofs) {
            std::fprintf(stderr, "check: 无法写入 %s\n", output.toUtf8().constData());
            return 1;
        }
        ofs.write(report.data(), report.size());
    }
    return 0;
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("proofreader");
    QCoreApplication::setApplicationVersion(PROOFREADER_VERSION);
    QCommandLineParser parser;
    parser.setApplicationDescription("轻量级离线公文智能校审系统（规则版）");
    parser.addHelpOption();
    QCommandLineOption versionOpt({"V", "version"}, "打印版本");
    parser.addOption(versionOpt);
    QCommandLineOption jsonOpt("json", "inspect 以 JSON 输出");
    parser.addOption(jsonOpt);
    // 子命令（如 check）的选项在此声明以避免顶层解析报错；实际语义由各 handler 解释
    QCommandLineOption modeOpt("mode", "check: 校审模式", "rules", "rules");
    QCommandLineOption formatOpt("format", "check: 输出格式", "json", "json");
    QCommandLineOption outputOpt("output", "check: 结果输出路径", "path");
    QCommandLineOption rulesOpt("rules", "check: 规则包路径", "path");
    QCommandLineOption termsOpt("terminology", "check: 专名词典 JSON 路径", "path");
    QCommandLineOption dictDirOpt("dict-dir", "check: Hunspell 词典目录", "path");
    QCommandLineOption userDictOpt("user-dict", "check: 用户词典文件路径", "path");
    parser.addOption(modeOpt);
    parser.addOption(formatOpt);
    parser.addOption(outputOpt);
    parser.addOption(rulesOpt);
    parser.addOption(termsOpt);
    parser.addOption(dictDirOpt);
    parser.addOption(userDictOpt);
    parser.addPositionalArgument("command", "doctor | inspect | check | bench", "[command] [args...]");
    parser.process(app);
    if (parser.isSet(versionOpt)) {
        std::printf("proofreader %s\n", PROOFREADER_VERSION);
        return 0;
    }
    QStringList args = parser.positionalArguments();
    if (args.isEmpty()) { std::fprintf(stderr, "usage: proofreader-cli <command>\n"); return 2; }
    std::string cmd = args.first().toStdString();
    if (cmd == "doctor") return cmdDoctor();
    if (cmd == "inspect") return cmdInspect(args.mid(1), parser.isSet(jsonOpt));
    if (cmd == "check")
        return cmdCheck(args.mid(1), parser.value(modeOpt), parser.value(formatOpt),
                        parser.value(outputOpt), parser.value(rulesOpt),
                        parser.value(termsOpt), parser.value(dictDirOpt),
                        parser.value(userDictOpt));
    if (cmd == "bench") {
        std::fprintf(stderr, "command 'bench' 将在后续阶段实现（当前 T2 阶段）\n");
        return 2;
    }
    std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
    return 2;
}
