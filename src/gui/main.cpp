// proofreader-gui：Qt 5 Widgets 主窗口骨架（完整 UI 在 T5 实现）
#include <QApplication>
#include <QMainWindow>
#include <QLabel>
#include <QStatusBar>
#include <QSysInfo>
#include "version.h"

int main(int argc, char** argv) {
    QApplication a(argc, argv);
    a.setApplicationName("公文智能校审系统");
    a.setApplicationVersion(PROOFREADER_VERSION);
    QMainWindow w;
    w.setWindowTitle(QString::fromUtf8("公文智能校审系统 v") + PROOFREADER_VERSION);
    auto* center = new QLabel(
        QString::fromUtf8("校审工作台加载中……\n架构: %1\n模式: 规则模式（模型未安装）").arg(
            QSysInfo::currentCpuArchitecture()), &w);
    center->setAlignment(Qt::AlignCenter);
    w.setCentralWidget(center);
    w.statusBar()->showMessage(
        QString::fromUtf8("架构: %1 | 模式: rules | 模型: 无").arg(QSysInfo::currentCpuArchitecture()));
    w.resize(1024, 640);
    w.show();
    return a.exec();
}
