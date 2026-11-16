#include <QtTest/QtTest>
#include <QAction>
#include <QTreeWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include "gui/mainWindow.h"
#include "export/exportCommon.h"
using namespace proofreader;

class TestGui : public QObject {
    Q_OBJECT
private slots:
    void reviewExportWorkflow() {
        QTemporaryDir tmp;
        MainWindow window;
        const QString source = QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx";
        const auto hash = exporter::fileSha256Hex(source.toStdString());
        QVERIFY(window.openDocument(source));
        QVERIFY(QMetaObject::invokeMethod(&window, "onQuickReview", Qt::DirectConnection));
        auto* tree = window.findChild<QTreeWidget*>();
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        QTreeWidgetItem* duplicate = nullptr;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (tree->topLevelItem(i)->text(2) == "，，") duplicate = tree->topLevelItem(i);
        QVERIFY(duplicate);
        tree->setCurrentItem(duplicate);
        QVERIFY(QMetaObject::invokeMethod(&window, "onAccept", Qt::DirectConnection));
        QCOMPARE(duplicate->text(4), QString("已接受"));
        QString error;
        const QString report = tmp.path() + "/report.json";
        QVERIFY2(window.exportReport(report, error), qPrintable(error));
        QFile file(report);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto root = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(root["report"].toObject()["file_sha256"].toString().toStdString(), hash);
        bool accepted = false;
        for (const auto& v : root["issues"].toArray())
            if (v.toObject()["original"] == "，，") accepted = v.toObject()["review_state"] == "accepted";
        QVERIFY(accepted);
        QVERIFY(window.exportReport(tmp.path() + "/report.html", error));
        QVERIFY(!window.exportReport(source, error));
        const auto copy = window.exportCopy(tmp.path() + "/copy.docx");
        QVERIFY2(copy.ok, copy.error.c_str());
        QCOMPARE(copy.applied, 1);
        QCOMPARE(exporter::fileSha256Hex(source.toStdString()), hash);
        QVERIFY(!window.exportCopy(tmp.path() + "/copy.docx").ok);
        QVERIFY(window.openDocument(source));
        QVERIFY(!window.exportReport(tmp.path() + "/stale.json", error));
    }
};
QTEST_MAIN(TestGui)
#include "test_gui.moc"
