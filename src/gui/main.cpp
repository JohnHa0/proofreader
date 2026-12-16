// proofreader-gui：Qt 5 Widgets 主程序入口（T5/P3 五区审阅工作区）。
// 本地离线运行；校审经 ReviewService 工作线程，UI 仅在主线程更新。
#include "gui/mainWindow.h"
#include "version.h"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char** argv) {
    QApplication a(argc, argv);
    a.setApplicationName(QStringLiteral("公文智能校审系统"));
    a.setOrganizationName(QStringLiteral("proofreader"));
    a.setApplicationVersion(PROOFREADER_VERSION);
    a.setDesktopFileName(QStringLiteral("proofreader"));

    QIcon appIcon;
    appIcon.addFile(QStringLiteral(":/icons/proofreader-64.png"));
    appIcon.addFile(QStringLiteral(":/icons/proofreader-128.png"));
    if (!appIcon.isNull()) {
        a.setWindowIcon(appIcon);
    }

    proofreader::MainWindow w;
    w.show();

    const QStringList args = a.arguments();
    if (args.size() > 1 && QFileInfo::exists(args.at(1))) {
        w.requestOpenDocument(args.at(1), false);
    }
    return a.exec();
}
