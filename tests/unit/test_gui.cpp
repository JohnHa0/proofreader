#include <QtTest/QtTest>
#include <QAction>
#include <QTreeWidget>
#include <QPushButton>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QLineEdit>
#include <QLabel>
#include <QTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QTableWidget>
#include <QTextCodec>
#include <QThread>
#include <QTest>
#include <zip.h>
#include "gui/mainWindow.h"
#include "gui/termDictDialog.h"
#include "gui/ruleSettingsDialog.h"
#include "gui/batchReviewDialog.h"
#include "gui/modelConfigDialog.h"
#include "inference/onnxBackend.h"
#include "document/documentReader.h"
#include "export/exportCommon.h"
using namespace proofreader;

class TestGui : public QObject {
    Q_OBJECT
private slots:
    void expressionSuggestionCanBeAcceptedAndExported() {
        QTemporaryDir temporary;
        const auto source = temporary.path() + "/expression.txt";
        QFile file(source); QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QString("应当增强工作效率。\n").toUtf8()); file.close();
        const auto hash = exporter::fileSha256Hex(source.toStdString());
        MainWindow window;
        window.service().setUserModelConfigPath(temporary.path() + "/model.json");
        QVERIFY(window.openDocument(source));
        const bool realModel = OnnxCscBackend::isOnnxCompiledIn() && !qgetenv("PROOF_TEST_CONTEXT_MODEL_PACK_DIR").isEmpty();
        QVERIFY(QMetaObject::invokeMethod(&window, realModel ? "onFullReview" : "onQuickReview"));
        auto* tree = window.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        QTreeWidgetItem* expression = nullptr;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (tree->topLevelItem(i)->text(2) == "增强") expression = tree->topLevelItem(i);
        QVERIFY(expression);
        QCOMPARE(window.acceptAllSafe(), 0);
        QString error;
        QVERIFY(window.exportReport(temporary.path() + "/report.json", error));
        QFile report(temporary.path() + "/report.json"); QVERIFY(report.open(QIODevice::ReadOnly));
        const auto data = report.readAll();
        QVERIFY(data.contains("LANG.EXPRESSION"));
        if (realModel) QVERIFY(data.contains("context=albert-tiny-context-int8"));
        tree->setCurrentItem(expression);
        QVERIFY(QMetaObject::invokeMethod(&window, "onAccept"));
        int applied = 0;
        const auto output = temporary.path() + "/revised.txt";
        QVERIFY2(window.exportTxtCopy(output, &applied, &error), qPrintable(error));
        QCOMPARE(applied, 1);
        QFile revised(output); QVERIFY(revised.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(revised.readAll()).contains("应当提高工作效率。"));
        QCOMPARE(exporter::fileSha256Hex(source.toStdString()), hash);
    }
    void asynchronousOpenExportAndCancel() {
        QTemporaryDir temporary;
        const auto path = temporary.path() + "/draft.txt";
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("研究，，决定。"); file.close();
        MainWindow window;
        window.requestOpenDocument(path, true);
        QVERIFY(window.isBusy());
        auto* tree = window.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy() && tree->topLevelItemCount() > 0, 10000);
        QVERIFY(window.acceptAllSafe() > 0);
        const auto output = temporary.path() + "/output.txt";
        window.requestExport(output, false);
        QVERIFY(window.isBusy());
        QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 10000);
        QFile saved(output); QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), QString("研究，决定。").toUtf8());
        const auto oldSession = window.sessionFilePath();
        window.requestOpenDocument(path);
        QVERIFY(QMetaObject::invokeMethod(&window, "onCancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!window.isBusy(), 10000);
        QCOMPARE(window.sessionFilePath(), oldSession);
        QVERIFY(window.decisionCount() > 0);
    }
    void groupedReviewAndIncrementalPreview() {
        QTemporaryDir temporary;
        const auto path = temporary.path() + "/draft.txt";
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("研究，，决定。\n\n再次，，核对。\n\n事情以经发生。"); file.close();
        MainWindow window; QVERIFY(window.openDocument(path));
        QVERIFY(QMetaObject::invokeMethod(&window, "onQuickReview"));
        auto* tree = window.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() >= 3, 10000);
        auto* groups = window.findChild<QComboBox*>("issueGroup"); QVERIFY(groups);
        for (int i = 1; i < groups->count(); ++i) if (groups->itemText(i).contains("，，")) groups->setCurrentIndex(i);
        QVERIFY(groups->currentIndex() > 0);
        QCOMPARE(window.acceptAll(true), 2);
        QCOMPARE(window.liveAppliedCount(), 2);
        auto* preview = window.findChild<QTextEdit*>();
        QVERIFY(preview->toPlainText().contains("研究，决定。"));
        QVERIFY(!preview->toPlainText().contains("，，"));
        QCOMPARE(window.resetAllDecisions(), 2);
        QVERIFY(preview->toPlainText().contains("研究，，决定。"));
        QCOMPARE(window.ignoreVisibleGroup(), 2);
        QCOMPARE(window.decisionCount(), 2);
    }
    void rulePresetCanBeEditedBeforeSaving() {
        QTemporaryDir temporary;
        const auto path = temporary.path() + "/rules.json";
        RuleSettingsDialog dialog(path);
        dialog.applyPreset("text");
        const auto overrides = dialog.currentOverrides();
        QVERIFY(overrides.count("STRUCT.OFFICIAL"));
        QVERIFY(!overrides.at("STRUCT.OFFICIAL").enabled);
        QVERIFY(!QFile::exists(path));
        QString error; QVERIFY(dialog.saveToFile(&error));
        QVERIFY(QFile::exists(path));
        dialog.applyPreset("balanced");
        QVERIFY(dialog.currentOverrides().empty());
    }
    void compactLayout() {
        MainWindow window;
        window.resize(1280, 800);
        window.show();
        QTest::qWait(50);
        QVERIFY2(window.minimumSizeHint().width() <= 1280, qPrintable(QString::number(window.minimumSizeHint().width())));
        const auto dir = qEnvironmentVariable("PROOF_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QDir().mkpath(dir); window.grab().save(dir + "/workbench.png");
            QTemporaryDir tmp;
            const auto source = tmp.path() + "/示例公文.docx";
            QVERIFY(QFile::copy(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx", source));
            QVERIFY(window.openDocument(source));
            QVERIFY(QMetaObject::invokeMethod(&window, "onQuickReview"));
            auto* tree = window.findChild<QTreeWidget*>();
            QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
            tree->setCurrentItem(tree->topLevelItem(0));
            window.grab().save(dir + "/review.png");
            const auto pack = qgetenv("PROOF_TEST_MODEL_PACK_DIR");
            if (!pack.isEmpty()) {
                ModelConfigDialog modelDialog(tmp.path() + "/screenshot-model.json");
                modelDialog.setModelPackDir(QString::fromUtf8(pack));
                modelDialog.resize(1100, 860);
                modelDialog.show();
                auto* badge = modelDialog.findChild<QLabel*>("modelValidationBadge");
                QTRY_VERIFY_WITH_TIMEOUT(badge->text().contains("加载成功"), 10000);
                QVERIFY(modelDialog.minimumSizeHint().width() <= 1280);
                QVERIFY(modelDialog.grab().save(dir + "/model-config.png"));
            }
        }
    }
    void txtCopyPreservesSurroundingText_data() {
        QTest::addColumn<QString>("encoding");
        QTest::newRow("utf8") << "UTF-8";
        QTest::newRow("utf16le") << "UTF-16LE";
        QTest::newRow("utf16be") << "UTF-16BE";
    }
    void txtCopyPreservesSurroundingText() {
        QFETCH(QString, encoding);
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/draft.txt";
        const QString source = "  研究，，决定。  \r\n\r\n\r\n  后文。\r\n";
        auto* codec = QTextCodec::codecForName(encoding.toLatin1());
        const auto raw = codec->fromUnicode(source);
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write(raw); file.close();
        MainWindow window;
        QVERIFY(window.openDocument(path));
        QVERIFY(QMetaObject::invokeMethod(&window, "onQuickReview"));
        auto* tree = window.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        QVERIFY(window.acceptAllSafe() > 0);
        QString error;
        QVERIFY(window.exportReport(tmp.path() + "/report.json", error));
        QFile report(tmp.path() + "/report.json"); QVERIFY(report.open(QIODevice::ReadOnly));
        bool supported = false;
        for (const auto& issue : QJsonDocument::fromJson(report.readAll()).object()["issues"].toArray())
            if (issue.toObject()["original"] == "，，") supported = issue.toObject()["apply_supported"].toBool();
        QVERIFY(supported);
        QVERIFY2(window.exportTxtCopy(tmp.path() + "/out.txt", nullptr, &error), qPrintable(error));
        QFile out(tmp.path() + "/out.txt"); QVERIFY(out.open(QIODevice::ReadOnly));
        QCOMPARE(out.readAll(), codec->fromUnicode(QString(source).replace("，，", "，")));
        QVERIFY(!window.openDocument(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/broken_archive.docx"));
        QVERIFY(window.exportReport(tmp.path() + "/still-valid.json", error));
    }
    void hiddenSelectionIsNotActionable() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/draft.txt";
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("研究，，决定。"); file.close();
        MainWindow window; QVERIFY(window.openDocument(path));
        QVERIFY(QMetaObject::invokeMethod(&window, "onQuickReview"));
        auto* tree = window.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        tree->setCurrentItem(tree->topLevelItem(0));
        window.findChild<QLineEdit*>("issueSearch")->setText("NO_MATCH_12345");
        QVERIFY(tree->selectedItems().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(&window, "onAccept"));
        QCOMPARE(window.decisionCount(), 0);
    }
    void overlappingAcceptanceDoesNotLieAboutAppliedEdits() {
        QTemporaryDir tmp;
        const auto path = tmp.path() + "/draft.txt";
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("研究决定。"); file.close();
        MainWindow window; QVERIFY(window.openDocument(path));
        DocumentReader reader; QVERIFY(reader.load(path.toStdString()));
        ReviewResult result;
        result.ok = true; result.kind = "txt"; result.file = path.toStdString();
        result.snapshot = reader.snapshot(); result.blocks = result.snapshot.blocks;
        result.sourceSha256 = exporter::fileSha256Hex(result.file);
        Issue first;
        first.id = "one"; first.original = "研究"; first.suggestion = "讨论";
        first.anchor.blockId = result.blocks[0].id; first.anchor.span = {0, 2};
        first.fixKind = FixKind::Replace; first.safeToOfferApply = true;
        Issue second = first; second.id = "two"; second.suggestion = "核实";
        result.issues = {first, second};
        QVERIFY(QMetaObject::invokeMethod(&window, "onReviewFinished", Qt::DirectConnection, Q_ARG(ReviewResult, result)));
        auto* tree = window.findChild<QTreeWidget*>();
        tree->setCurrentItem(tree->topLevelItem(0));
        QVERIFY(QMetaObject::invokeMethod(&window, "onAccept"));
        QCOMPARE(window.decisionCount(), 1);
        tree->setCurrentItem(tree->topLevelItem(1));
        QVERIFY(QMetaObject::invokeMethod(&window, "onAccept"));
        QCOMPARE(window.decisionCount(), 1);
        QCOMPARE(window.liveAppliedCount(), 1);
        QString error;
        QVERIFY(window.exportTxtCopy(tmp.path() + "/out.txt", nullptr, &error));
        QFile out(tmp.path() + "/out.txt"); QVERIFY(out.open(QIODevice::ReadOnly));
        QCOMPARE(out.readAll(), QString("讨论决定。").toUtf8());
    }
    void batchRestartsAndUsesImportedPack() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/draft.txt";
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("研究，，决定。"); file.close();
        const QString pack = tmp.path() + "/pack.json";
        QFile rules(pack); QVERIFY(rules.open(QIODevice::WriteOnly));
        rules.write("{\"package\":\"empty\",\"package_version\":\"1\",\"rules\":[]}"); rules.close();
        BatchReviewDialog dialog({}, {}, {}, {}, nullptr, pack);
        dialog.addFiles({path});
        bool updatedOnGuiThread = true;
        auto* table = dialog.findChild<QTableWidget*>();
        connect(table->model(), &QAbstractItemModel::dataChanged, &dialog, [&]() {
            updatedOnGuiThread = updatedOnGuiThread && QThread::currentThread() == dialog.thread();
        }, Qt::DirectConnection);
        for (int i = 0; i < 2; ++i) {
            dialog.startBatch();
            QTRY_VERIFY_WITH_TIMEOUT(!dialog.isRunning(), 10000);
            QCOMPARE(dialog.completedCount(), 1);
            QCOMPARE(dialog.findChild<QTableWidget*>()->item(0, 2)->text(), QString("0"));
        }
        QVERIFY(updatedOnGuiThread);
        QString error;
        QVERIFY(!dialog.exportSummaryReport(path, &error));
    }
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
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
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

    void previewHighlightsAndReverseClick() {
        QTemporaryDir tmp;
        const QString srcOrig = QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx";
        const QString doc = tmp.path() + "/click.docx";
        QVERIFY(QFile::copy(srcOrig, doc));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/user-rules-override.json");
        QVERIFY(w.openDocument(doc));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        auto* preview = w.findChild<QTextEdit*>();
        QVERIFY(tree && preview);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        // 应已铺设全量问题底纹
        QVERIFY(!preview->extraSelections().isEmpty());
        // 验证在原文高亮处左键点击可反向选中右侧列表
        const QString txt = preview->toPlainText();
        const int pos = txt.indexOf(QString::fromUtf8("，，"));
        QVERIFY(pos >= 0);
        QTextCursor cur(preview->document());
        cur.setPosition(pos);
        const QRect rect = preview->cursorRect(cur);
        QTest::mouseClick(preview->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
        QVERIFY(!tree->selectedItems().isEmpty());
        QCOMPARE(tree->selectedItems().first()->text(2), QString::fromUtf8("，，"));
    }

    void ruleSettingsDialogAndService() {
        QTemporaryDir tmp;
        const QString ovPath = tmp.path() + "/user-rules-override.json";
        RuleSettingsDialog dlg(ovPath);
        dlg.setRuleOverride("PUNCT.DUPLICATE", false, "");
        dlg.setRuleOverride("WORD.REPEATED", true, "suggestion");
        QString err;
        QVERIFY2(dlg.saveToFile(&err), qPrintable(err));
        QVERIFY(QFile::exists(ovPath));

        const QString doc = tmp.path() + "/rule_ov.txt";
        {
            QFile f(doc);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("研究，，进行进行工作。\n");
        }
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
        w.service().setUserRulesOverridePath(ovPath);
        QVERIFY(w.openDocument(doc));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        bool sawDup = false;
        bool sawRepeatedAsSug = false;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* it = tree->topLevelItem(i);
            if (it->text(2) == "，，") sawDup = true;
            if (it->text(2) == "进行进行" && it->text(0) == "建议") sawRepeatedAsSug = true;
        }
        QVERIFY(!sawDup);
        QVERIFY(sawRepeatedAsSug);
    }

    void batchReviewDialogAndReport() {
        QTemporaryDir tmp;
        QVERIFY(QFile::copy(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx",
                            tmp.path() + "/a.docx"));
        QVERIFY(QFile::copy(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/simple.docx",
                            tmp.path() + "/b.docx"));

        BatchReviewDialog dlg(tmp.path() + "/user-dict.txt",
                              tmp.path() + "/user-terminology.json",
                              tmp.path() + "/user-rules-override.json");
        QCOMPARE(dlg.addDirectory(tmp.path(), true), 2);
        dlg.startBatch();
        QTRY_VERIFY_WITH_TIMEOUT(!dlg.isRunning() && dlg.completedCount() == 2, 10000);

        QString err;
        const QString htmlOut = tmp.path() + "/batch.html";
        const QString jsonOut = tmp.path() + "/batch.json";
        QVERIFY2(dlg.exportSummaryReport(htmlOut, &err), qPrintable(err));
        QVERIFY2(dlg.exportSummaryReport(jsonOut, &err), qPrintable(err));
        QVERIFY(QFileInfo(htmlOut).size() > 100);
        QFile jf(jsonOut);
        QVERIFY(jf.open(QIODevice::ReadOnly));
        const auto obj = QJsonDocument::fromJson(jf.readAll()).object();
        QCOMPARE(obj["files"].toArray().size(), 2);
    }

    void customEditSuggestionAndExportCopy() {
        QTemporaryDir tmp;
        const QString srcOrig = QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx";
        const QString doc = tmp.path() + "/custom_edit.docx";
        QVERIFY(QFile::copy(srcOrig, doc));
        const auto origHash = exporter::fileSha256Hex(doc.toStdString());

        MainWindow w;
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/user-rules-override.json");
        w.service().setUserRulesPackPath(tmp.path() + "/user-rules-pack.json");
        w.service().setUserModelConfigPath(tmp.path() + "/user-model-config.json");

        QVERIFY(w.openDocument(doc));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
        QTreeWidgetItem* dup = nullptr;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (tree->topLevelItem(i)->text(2) == "，，") dup = tree->topLevelItem(i);
        QVERIFY(dup);
        tree->setCurrentItem(dup);

        // 找到卡片中的 suggestionEdit_（placeholder 含“修改建议”）并修改为自定义文本
        QLineEdit* sugEdit = nullptr;
        for (auto* le : w.findChildren<QLineEdit*>()) {
            if (le->placeholderText().contains(QString::fromUtf8("修改建议"))) {
                sugEdit = le;
                break;
            }
        }
        QVERIFY(sugEdit);
        QVERIFY(!sugEdit->isReadOnly());
        sugEdit->setText(QString::fromUtf8("；"));
        QVERIFY(QMetaObject::invokeMethod(&w, "onAccept", Qt::DirectConnection));
        QCOMPARE(dup->text(3), QString::fromUtf8("；"));

        const QString copyPath = tmp.path() + "/custom_out.docx";
        const auto wr = w.exportCopy(copyPath);
        QVERIFY2(wr.ok, wr.error.c_str());
        QCOMPARE(wr.applied, 1);
        QCOMPARE(exporter::fileSha256Hex(doc.toStdString()), origHash);

        DocumentReader checkReader;
        QVERIFY(checkReader.load(copyPath.toStdString()));
        bool foundCustom = false;
        for (const auto& b : checkReader.snapshot().blocks) {
            if (b.textUtf8.find("研究；决定部署") != std::string::npos)
                foundCustom = true;
        }
        QVERIFY(foundCustom);
    }

    void rulePackImportAndReset() {
        QTemporaryDir tmp;
        const QString ovPath = tmp.path() + "/ov.json";
        const QString packPath = tmp.path() + "/user-pack.json";
        const QString extPack = tmp.path() + "/ext.json";
        {
            QFile f(extPack);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({
                "package": "custom",
                "package_version": "2.0.0",
                "rules": [
                    {
                        "rule_id": "PUNCT.DUPLICATE",
                        "version": "2.0.0",
                        "category": "punctuation",
                        "severity": "error",
                        "detector": "duplicate-punct",
                        "autofix_safe": true,
                        "enabled": true
                    }
                ]
            })");
        }
        RuleSettingsDialog dlg(ovPath, packPath);
        QString err;
        QVERIFY2(dlg.importRulePackFromFile(extPack, &err), qPrintable(err));
        QCOMPARE(dlg.activeRulePack().packageVersion, std::string("2.0.0"));
        QCOMPARE(dlg.activeRulePack().rules.size(), static_cast<size_t>(1));
        QVERIFY(QFile::exists(packPath));

        QVERIFY(dlg.resetToBuiltInPack());
        QCOMPARE(dlg.activeRulePack().packageVersion, std::string("1.5.0"));
        QCOMPARE(dlg.activeRulePack().rules.size(), static_cast<size_t>(19));
    }

    void commercialDocxAutoCorrectWithoutAdvisoryPollution() {
        // 构造真实 DOCX：同时包含 R08 缺要素标题（ReviewOnly）、R14 文号错误、R04 中文间多余空格（Delete）、
        // R13 漏字与否定失当、R01 重复标点。验证“一键全部更正 + 导出副本”产出干净定稿，绝不写入提示语！
        QTemporaryDir tmp;
        const QString docPath = tmp.path() + "/official_draft.docx";
        {
            const std::string xml =
                "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                "<w:body>"
                "<w:p><w:r><w:t>关于加强安全生产工作的通知</w:t></w:r></w:p>"
                "<w:p><w:r><w:t>国办发[2026]03号</w:t></w:r></w:p>"
                "<w:p><w:r><w:t>各单位要认真 贯彻落，，防止不再发生事故（详见附件2。</w:t></w:r></w:p>"
                "</w:body></w:document>";
            int err = 0;
            zip_t* z = zip_open(docPath.toStdString().c_str(), ZIP_CREATE | ZIP_EXCL, &err);
            QVERIFY(z);
            zip_source_t* s = zip_source_buffer(z, xml.data(), xml.size(), 0);
            QVERIFY(zip_file_add(z, "word/document.xml", s, 0) >= 0);
            QCOMPARE(zip_close(z), 0);
        }
        const auto origHash = exporter::fileSha256Hex(docPath.toStdString());

        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/user-rules-override.json");
        w.service().setUserRulesPackPath(tmp.path() + "/user-rules-pack.json");
        w.service().setUserModelConfigPath(tmp.path() + "/user-model-config.json");

        QVERIFY(w.openDocument(docPath));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        auto* preview = w.findChild<QTextEdit*>();
        QVERIFY(tree && preview);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() >= 6, 10000);

        // 一键全部更正：自动更正项立即完成替换/删除，人工核阅项（缺落款/未闭合括号/缺附件清单）保留原样不污染正文
        const int corrected = w.acceptAll(true);
        QVERIFY(corrected >= 5);
        const QString previewText = preview->toPlainText();
        QVERIFY2(previewText.contains(QString::fromUtf8("关于加强安全生产工作的通知")), qPrintable(previewText));
        QVERIFY2(previewText.contains(QString::fromUtf8("国办发〔2026〕3号")), qPrintable(previewText));
        QVERIFY2(previewText.contains(QString::fromUtf8("各单位要认真贯彻落实，防止再次发生事故")), qPrintable(previewText));
        QVERIFY(!previewText.contains(QString::fromUtf8("请补充")));
        QVERIFY(!previewText.contains(QString::fromUtf8("删除")));
        QVERIFY(!previewText.contains(QString::fromUtf8("补充第")));

        // 导出的 DOCX 副本同样必须是干净修改后的定稿，且源文档只读未变
        const QString outDocx = tmp.path() + "/official_fixed.docx";
        const auto wr = w.exportCopy(outDocx);
        QVERIFY2(wr.ok, wr.error.c_str());
        QVERIFY(wr.applied >= 5);
        QCOMPARE(exporter::fileSha256Hex(docPath.toStdString()), origHash);

        DocumentReader checkReader;
        QVERIFY(checkReader.load(outDocx.toStdString()));
        const auto& outBlocks = checkReader.snapshot().blocks;
        QCOMPARE(outBlocks.size(), static_cast<size_t>(3));
        QCOMPARE(outBlocks[0].textUtf8, std::string("关于加强安全生产工作的通知"));
        QCOMPARE(outBlocks[1].textUtf8, std::string("国办发〔2026〕3号"));
        QCOMPARE(outBlocks[2].textUtf8, std::string("各单位要认真贯彻落实，防止再次发生事故（详见附件2。"));
    }

    void acceptAllAndLivePreviewUpdate() {
        QTemporaryDir tmp;
        const QString doc = tmp.path() + "/live_preview.txt";
        {
            QFile f(doc);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("各单位要认真贯彻落，，防止不再发生问题，抓好工作布署。\n");
        }
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/user-rules-override.json");
        w.service().setUserRulesPackPath(tmp.path() + "/user-rules-pack.json");
        w.service().setUserModelConfigPath(tmp.path() + "/user-model-config.json");

        QVERIFY(w.openDocument(doc));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        auto* preview = w.findChild<QTextEdit*>();
        QVERIFY(tree && preview);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() >= 4, 10000);

        // 接受前预览为原稿内容
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("贯彻落，，")));
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("防止不再发生")));
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("布署")));

        // 一键全部接受：实时预览应立即呈现修改后正文
        const int accepted = w.acceptAll(true);
        QVERIFY(accepted >= 4);
        QVERIFY(w.liveAppliedCount() >= 4);
        const QString revised = preview->toPlainText();
        QVERIFY2(revised.contains(QString::fromUtf8("各单位要认真贯彻落实，防止再次发生问题，抓好工作部署。")),
                 qPrintable(revised));

        // 取消勾选“实时显示修改后结果”可随时对照原稿，重新勾选恢复修改预览
        QCheckBox* revChk = nullptr;
        for (auto* cb : w.findChildren<QCheckBox*>()) {
            if (cb->text().contains(QString::fromUtf8("实时显示修改后结果"))) {
                revChk = cb;
                break;
            }
        }
        QVERIFY(revChk);
        revChk->setChecked(false);
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("贯彻落，，")));
        revChk->setChecked(true);
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("贯彻落实，")));

        // 重置全部决策应恢复原貌
        const int resetCnt = w.resetAllDecisions();
        QCOMPARE(resetCnt, accepted);
        QCOMPARE(w.decisionCount(), 0);
        QCOMPARE(w.liveAppliedCount(), 0);
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("贯彻落，，")));
    }

    void modelConfigDisablingInvalidatesPendingProbe() {
        QTemporaryDir tmp;
        const auto pack = qgetenv("PROOF_TEST_MODEL_PACK_DIR");
        if (pack.isEmpty()) QSKIP("Optional model pack not configured");
        ModelConfigDialog dialog(tmp.path() + "/model.json");
        dialog.setModelPackDir(QString::fromUtf8(pack), true);
        dialog.setModelPackDir({}, false);
        auto* badge = dialog.findChild<QLabel*>("modelValidationBadge");
        QVERIFY(badge);
        QVERIFY(badge->text().contains("未配置或已停用"));
        QTest::qWait(700);
        QVERIFY(badge->text().contains("未配置或已停用"));
        auto* backends = dialog.findChild<QComboBox*>("activeModelBackend");
        QVERIFY(backends);
        QVERIFY(!(backends->model()->flags(backends->model()->index(1, 0)) & Qt::ItemIsEnabled));
    }
    void modelConfigDialogValidationAndSave() {
        QTemporaryDir tmp;
        const QString cfgPath = tmp.path() + "/user-model-config.json";
        const QString fakeModelDir = tmp.path() + "/fake-model";
        QVERIFY(QDir().mkpath(fakeModelDir));
        ModelConfigDialog dlg(cfgPath);
        dlg.setModelPackDir(fakeModelDir, true);
        QString err;
        QVERIFY2(dlg.saveToFile(&err), qPrintable(err));
        QVERIFY(QFile::exists(cfgPath));

        ModelConfigDialog dlg2(cfgPath);
        QCOMPARE(dlg2.modelPackDir(), fakeModelDir);
        QCOMPARE(dlg2.isModelEnabled(), true);
    }

    void extensionSlotManagementAndBatchModelOption() {
        QTemporaryDir tmp;
        const QString cfgPath = tmp.path() + "/ext-model-config.json";
        const QString ggufDir = tmp.path() + "/gguf-slot";
        QVERIFY(QDir().mkpath(ggufDir));
        {
            QFile wf(ggufDir + "/model.gguf");
            QVERIFY(wf.open(QIODevice::WriteOnly));
            wf.write("dummy-gguf-payload");
        }
        const std::string sha = exporter::fileSha256Hex((ggufDir + "/model.gguf").toStdString());
        {
            QFile mf(ggufDir + "/manifest.json");
            QVERIFY(mf.open(QIODevice::WriteOnly));
            mf.write(QString::fromUtf8(
                R"({"id":"qwen3-0.6b-diff","version":"0.1.0","runtime":"gguf","format":"gguf","model_file":"model.gguf","sha256":"%1"})")
                .arg(QString::fromStdString(sha)).toUtf8());
        }

        ModelConfigDialog dlg(cfgPath);
        dlg.setModelPackDir(QString(), false);
        dlg.setExtensionSlotConfig("gguf_llm", ggufDir, "ctx=512,max_diff=3", true);
        auto* statusLbl = dlg.findChild<QLabel*>("extStatus_gguf_llm");
        QVERIFY(statusLbl);
        QVERIFY2(statusLbl->text().contains(QString::fromUtf8("扩展包预校验通过")),
                 qPrintable(statusLbl->text()));
        QString err;
        QVERIFY2(dlg.saveToFile(&err), qPrintable(err));

        ModelConfigDialog reloaded(cfgPath);
        const auto rcfg = reloaded.runtimeConfig();
        bool matchedSlot = false;
        for (const auto& s : rcfg.extensionSlots) {
            if (s.slotId == "gguf_llm") {
                QCOMPARE(s.enabled, true);
                QCOMPARE(QString::fromStdString(s.packDir), ggufDir);
                QCOMPARE(s.extraParam, std::string("ctx=512,max_diff=3"));
                matchedSlot = true;
            }
        }
        QVERIFY(matchedSlot);

        // 验证批量校审队列支持勾选“启用轻量模型联合校审”并在无模型时安全回退产出报告
        QVERIFY(QFile::copy(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx",
                            tmp.path() + "/batch_m.docx"));
        BatchReviewDialog batchDlg(tmp.path() + "/dict.txt",
                                   tmp.path() + "/terms.json",
                                   tmp.path() + "/ov.json",
                                   QStringLiteral("all"),
                                   nullptr,
                                   QString(),
                                   cfgPath);
        batchDlg.addFiles({tmp.path() + "/batch_m.docx"});
        batchDlg.setFullModeEnabled(true);
        QVERIFY(batchDlg.isFullModeEnabled());
        batchDlg.startBatch();
        QTRY_VERIFY_WITH_TIMEOUT(!batchDlg.isRunning() && batchDlg.completedCount() == 1, 10000);
        const QString jsonOut = tmp.path() + "/batch-model.json";
        QVERIFY2(batchDlg.exportSummaryReport(jsonOut, &err), qPrintable(err));
        QFile jf(jsonOut);
        QVERIFY(jf.open(QIODevice::ReadOnly));
        const auto bObj = QJsonDocument::fromJson(jf.readAll()).object();
        QCOMPARE(bObj["requested_mode"].toString(), QStringLiteral("rules+model"));
    }
};
QTEST_MAIN(TestGui)
#include "test_gui.moc"
