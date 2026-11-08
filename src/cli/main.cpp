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
#include "rules/detectors.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"
#include "version.h"
#include <QFile>
#include <fstream>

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

// check：规则引擎校审（P2.6）。完全离线，不联网、不修改原文。
// usage: proofreader-cli check <file> [--mode rules] [--format json]
//                               [--output <path>] [--rules <path>]
static int cmdCheck(const QStringList& rest) {
    QString file, mode = "rules", format = "json", output, rulesPath;
    for (int i = 0; i < rest.size(); ++i) {
        const QString a = rest.at(i);
        if (a == "--mode") { if (++i >= rest.size()) return 2; mode = rest.at(i); }
        else if (a == "--format") { if (++i >= rest.size()) return 2; format = rest.at(i); }
        else if (a == "--output") { if (++i >= rest.size()) return 2; output = rest.at(i); }
        else if (a == "--rules") { if (++i >= rest.size()) return 2; rulesPath = rest.at(i); }
        else if (a.startsWith("-")) {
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
                     "[--format json] [--output <path>] [--rules <path>]\n");
        return 2;
    }
    if (mode != "rules") {
        std::fprintf(stderr, "check: 当前仅支持 --mode rules（model 模式将在后续阶段实现）\n");
        return 2;
    }
    if (format != "json") {
        std::fprintf(stderr, "check: 当前仅支持 --format json（HTML 导出将在 T3 实现）\n");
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

    rules::RuleEngine engine;
    for (auto& det : rules::makeBuiltInDetectors()) engine.registerDetector(std::move(det));
    engine.loadRules(pack);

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
    for (const auto& w : engine.warnings()) warnsArr.append(QString::fromStdString(w));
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
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Indented);
    if (output.isEmpty()) {
        std::printf("%s\n", bytes.constData());
    } else {
        std::ofstream ofs(output.toStdString(), std::ios::binary | std::ios::trunc);
        if (!ofs) {
            std::fprintf(stderr, "check: 无法写入 %s\n", output.toUtf8().constData());
            return 1;
        }
        ofs.write(bytes.constData(), bytes.size());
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
    parser.addOption(modeOpt);
    parser.addOption(formatOpt);
    parser.addOption(outputOpt);
    parser.addOption(rulesOpt);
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
    if (cmd == "check") return cmdCheck(args.mid(1));
    if (cmd == "bench") {
        std::fprintf(stderr, "command 'bench' 将在后续阶段实现（当前 T2 阶段）\n");
        return 2;
    }
    std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
    return 2;
}
