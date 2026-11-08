// proofreader-gui：Qt 5 Widgets 主程序入口（T5/P3 五区审阅工作区）。
// 完全离线；校审经 ReviewService 工作线程，UI 仅在主线程更新。
#include "gui/mainWindow.h"
#include "version.h"

#include <QApplication>

int main(int argc, char** argv) {
    QApplication a(argc, argv);
    a.setApplicationName(QStringLiteral("公文智能校审系统"));
    a.setOrganizationName(QStringLiteral("proofreader"));
    a.setApplicationVersion(PROOFREADER_VERSION);
    proofreader::MainWindow w;
    w.show();
    return a.exec();
}
