// proofreader-cli：无图形环境可运行的命令行工具（implement.md §P0.2/P1.4）
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QSysInfo>
#include <cstdio>
#include <cstring>
#include <string>
#ifdef __GLIBC__
#include <gnu/libc-version.h>
#endif
#include "common/config.h"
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

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("proofreader");
    QCoreApplication::setApplicationVersion(PROOFREADER_VERSION);
    QCommandLineParser parser;
    parser.setApplicationDescription("轻量级离线公文智能校审系统（规则版）");
    parser.addHelpOption();
    QCommandLineOption versionOpt({"V", "version"}, "打印版本");
    parser.addOption(versionOpt);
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
    if (cmd == "inspect" || cmd == "check" || cmd == "bench") {
        std::fprintf(stderr, "command '%s' 将在后续阶段实现（当前 T0 骨架）\n", cmd.c_str());
        return 2;
    }
    std::fprintf(stderr, "unknown command: %s\n", cmd.c_str());
    return 2;
}
