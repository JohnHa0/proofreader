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
#include "gui/termDictDialog.h"
#include "export/exportCommon.h"
using namespace proofreader;

class TestGui : public QObject {
    Q_OBJECT
private slots:
    void reviewExportWorkflow() {
        QTemporaryDir tmp;
        const QString srcOrig = QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx";
        const QString source = tmp.path() + "/copy_target.docx";
        QVERIFY(QFile::copy(srcOrig, source));
        MainWindow window;
        window.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        window.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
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

    void sessionResumeAndBatchSafe() {
        QTemporaryDir tmp;
        const QString srcOrig = QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx";
        const QString doc = tmp.path() + "/draft.docx";
        QVERIFY(QFile::copy(srcOrig, doc));
        {
            MainWindow w1;
            w1.service().setUserDictPath(tmp.path() + "/user-dict.txt");
            w1.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
            QVERIFY(w1.openDocument(doc));
            QVERIFY(QMetaObject::invokeMethod(&w1, "onQuickReview", Qt::DirectConnection));
            auto* tree = w1.findChild<QTreeWidget*>();
            QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
            const int acceptedCount = w1.acceptAllSafe();
            QCOMPARE(acceptedCount, 1);
            QVERIFY(QFile::exists(w1.sessionFilePath()));
        }
        // 新窗口重新打开同一文档并校审，应自动恢复决策
        {
            MainWindow w2;
            w2.service().setUserDictPath(tmp.path() + "/user-dict.txt");
            w2.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
            QVERIFY(w2.openDocument(doc));
            QVERIFY(QMetaObject::invokeMethod(&w2, "onQuickReview", Qt::DirectConnection));
            auto* tree = w2.findChild<QTreeWidget*>();
            QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
            QTRY_COMPARE_WITH_TIMEOUT(w2.decisionCount(), 1, 5000);
            bool restoredAccepted = false;
            for (int i = 0; i < tree->topLevelItemCount(); ++i) {
                if (tree->topLevelItem(i)->text(2) == "，，" &&
                    tree->topLevelItem(i)->text(4) == "已接受")
                    restoredAccepted = true;
            }
            QVERIFY(restoredAccepted);
        }
        // 替换为内容不同的 DOCX（SHA-256 变化），不应恢复旧会话
        QVERIFY(QFile::remove(doc));
        QVERIFY(QFile::copy(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/simple.docx", doc));
        {
            MainWindow w3;
            w3.service().setUserDictPath(tmp.path() + "/user-dict.txt");
            w3.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
            QVERIFY(w3.openDocument(doc));
            QVERIFY(QMetaObject::invokeMethod(&w3, "onQuickReview", Qt::DirectConnection));
            auto* tree = w3.findChild<QTreeWidget*>();
            QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
            QTest::qWait(100);
            QCOMPARE(w3.decisionCount(), 0);
        }
    }

    void termDictDialogAndServiceMerge() {
        QTemporaryDir tmp;
        const QString termPath = tmp.path() + "/user-terminology.json";
        TermDictDialog dlg(termPath);
        rules::TermEntry e;
        e.id = "user.1";
        e.canonical = "某市大数据管理局";
        e.notes = "GUI 录入";
        e.variants.push_back(rules::TermVariant{"市数局", "abbreviation", "", ""});
        dlg.setEntries({e});
        QString err;
        QVERIFY2(dlg.saveToFile(&err), qPrintable(err));
        QVERIFY(QFile::exists(termPath));

        const QString doc = tmp.path() + "/term_test.txt";
        {
            QFile f(doc);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("请市数局牵头落实。\n");
        }
        MainWindow w;
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(termPath);
        QVERIFY(w.openDocument(doc));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        bool foundTerm = false;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            if (tree->topLevelItem(i)->text(2) == "市数局" &&
                tree->topLevelItem(i)->text(3) == "某市大数据管理局") {
                foundTerm = true;
            }
        }
        QVERIFY(foundTerm);
    }
};
QTEST_MAIN(TestGui)
#include "test_gui.moc"
