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
#include "version.h"

using namespace proofreader;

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
    if (cmd == "check" || cmd == "bench") {
        std::fprintf(stderr, "command '%s' 将在后续阶段实现（当前 T1 阶段）\n", cmd.c_str());
        return 2;
    }
    std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
    return 2;
}
