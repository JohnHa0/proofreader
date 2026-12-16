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
#include <QTextFrame>
#include <QAbstractTextDocumentLayout>
#include <QScrollBar>
#include <QCheckBox>
#include <QComboBox>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextCodec>
#include <QThread>
#include <QTest>
#include <zip.h>
#include "gui/mainWindow.h"
#include "gui/wordPreviewEdit.h"
#include "gui/batchAcceptDialog.h"
#include "gui/termDictDialog.h"
#include "gui/ruleSettingsDialog.h"
#include "gui/batchReviewDialog.h"
#include "gui/helpManualDialog.h"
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
        // 新窗口重新打开同一文档并校审：人在环路默认保持原稿零自动修改，顶部提示可显式恢复
        {
            MainWindow w2;
            w2.service().setUserDictPath(tmp.path() + "/user-dict.txt");
            w2.service().setUserTermDictPath(tmp.path() + "/user-terminology.json");
            QVERIFY(w2.openDocument(doc));
            QVERIFY(QMetaObject::invokeMethod(&w2, "onQuickReview", Qt::DirectConnection));
            auto* tree = w2.findChild<QTreeWidget*>();
            QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
            QCOMPARE(w2.decisionCount(), 0);
            QCOMPARE(w2.liveAppliedCount(), 0);
            QCOMPARE(w2.pendingSavedSessionCount(), 1);
            auto* banner = w2.findChild<QWidget*>("sessionRestoreBanner");
            QVERIFY(banner && !banner->isHidden());

            QCOMPARE(w2.restoreSavedSession(), 1);
            QCOMPARE(w2.decisionCount(), 1);
            QCOMPARE(w2.pendingSavedSessionCount(), 0);
            QVERIFY(banner->isHidden());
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
        QCOMPARE(dlg.activeRulePack().packageVersion, std::string("1.6.0"));
        QCOMPARE(dlg.activeRulePack().rules.size(), static_cast<size_t>(21));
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

    void humanInTheLoopBatchAcceptAndDualDiffModes() {
        QTemporaryDir tmp;
        const QString path = tmp.path() + "/hitl.txt";
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("研究，，决定增强效率并做好布署。\n");
        }
        MainWindow w;
        QVERIFY(w.openDocument(path));
        DocumentReader reader;
        QVERIFY(reader.load(path.toStdString()));

        ReviewResult res;
        res.ok = true;
        res.kind = "txt";
        res.file = path.toStdString();
        res.snapshot = reader.snapshot();
        res.blocks = res.snapshot.blocks;
        res.sourceSha256 = exporter::fileSha256Hex(res.file);
        const std::string bid = res.blocks[0].id;

        Issue highConf;
        highConf.id = "i-punct";
        highConf.category = "punctuation";
        highConf.severity = "error";
        highConf.sourceKind = "rule";
        highConf.sourceId = "PUNCT.DUPLICATE";
        highConf.sourceVersion = "1.0";
        highConf.original = "，，";
        highConf.suggestion = "，";
        highConf.fixKind = FixKind::Replace;
        highConf.safeToOfferApply = true;
        highConf.anchor.blockId = bid;
        highConf.anchor.span = {2, 4};

        Issue exprSug;
        exprSug.id = "i-expr";
        exprSug.category = "grammar";
        exprSug.severity = "suggestion";
        exprSug.sourceKind = "rule";
        exprSug.sourceId = "LANG.EXPRESSION";
        exprSug.sourceVersion = "1.0";
        exprSug.original = "增强";
        exprSug.suggestion = "提高";
        exprSug.fixKind = FixKind::Replace;
        exprSug.safeToOfferApply = false;
        exprSug.anchor.blockId = bid;
        exprSug.anchor.span = {6, 8};

        Issue modelSug;
        modelSug.id = "i-model";
        modelSug.category = "typo";
        modelSug.severity = "warning";
        modelSug.sourceKind = "model";
        modelSug.sourceId = "albert-tiny-csc-int8";
        modelSug.sourceVersion = "0.1.0";
        modelSug.original = "布署";
        modelSug.suggestion = "部署";
        modelSug.fixKind = FixKind::Replace;
        modelSug.safeToOfferApply = false;
        modelSug.anchor.blockId = bid;
        modelSug.anchor.span = {13, 15};

        Issue revOnly;
        revOnly.id = "i-struct";
        revOnly.category = "structure";
        revOnly.severity = "warning";
        revOnly.sourceKind = "rule";
        revOnly.sourceId = "STRUCT.OFFICIAL";
        revOnly.sourceVersion = "1.0";
        revOnly.original = "研究";
        revOnly.advisoryHint = "请核对落款日期";
        revOnly.fixKind = FixKind::ReviewOnly;
        revOnly.safeToOfferApply = false;
        revOnly.anchor.blockId = bid;
        revOnly.anchor.span = {0, 2};

        res.issues = {highConf, exprSug, modelSug, revOnly};
        QVERIFY(QMetaObject::invokeMethod(&w, "onReviewFinished", Qt::DirectConnection, Q_ARG(ReviewResult, res)));
        QCOMPARE(w.decisionCount(), 0);
        QCOMPARE(w.liveAppliedCount(), 0);

        // 分级批量采纳弹窗：默认仅勾选高置信规则项（i-punct），排除模型与语境表达项
        BatchAcceptDialog dlg(w.currentIssues(), w.currentBlocks(), {0, 1, 2}, {}, {}, 1);
        QCOMPARE(dlg.tier1Count(), 1);
        QCOMPARE(dlg.tier2Count(), 2);
        QCOMPARE(dlg.checkedCount(), 1);
        QCOMPARE(dlg.selectedIssueIds(), std::vector<std::string>{"i-punct"});

        dlg.selectAllNonOverlapping();
        QCOMPARE(dlg.checkedCount(), 3);
        dlg.selectHighConfidenceOnly();
        QCOMPARE(dlg.checkedCount(), 1);
        const auto shotDir = qEnvironmentVariable("PROOF_SCREENSHOT_DIR");
        if (!shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
            dlg.resize(900, 520);
            dlg.show();
            QTest::qWait(40);
            dlg.grab().save(shotDir + "/batch-accept-dialog.png");
        }

        QCOMPARE(w.applyBatchAcceptedIds(dlg.selectedIssueIds()), 1);
        QCOMPARE(w.liveAppliedCount(), 1);

        auto* preview = w.wordPreview();
        QVERIFY(preview);
        // 模式 A（默认柔和绿底留痕）：正文为更正后“研究，决定”，无原词残留
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("研究，决定")));
        QVERIFY(!preview->toPlainText().contains(QString::fromUtf8("，，")));
        QVERIFY(!preview->extraSelections().isEmpty());

        // 模式 B（开启原词→新词对照）：行内并排显示“，，→，”
        w.setInlineDiffEnabled(true);
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("，，→，")));

        // 定稿净览模式：隐藏所有下划线与修订对照，所见即导出净稿
        w.setPreviewMode(MainWindow::PreviewMode::CleanFinal);
        QVERIFY(preview->extraSelections().isEmpty());
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("研究，决定")));
        QVERIFY(!preview->toPlainText().contains(QString::fromUtf8("，，")));

        // 原稿视图模式：不丢决策但还原未修改原文
        w.setPreviewMode(MainWindow::PreviewMode::OriginalRaw);
        QCOMPARE(w.decisionCount(), 1);
        QVERIFY(preview->toPlainText().contains(QString::fromUtf8("研究，，决定")));
    }

    void multiPageWordViewAndNativeTableClick() {
        QTemporaryDir tmp;
        const QString docPath = tmp.path() + "/multipage_table.docx";
        {
            const std::string relsXml =
                "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/header\" Target=\"header1.xml\"/>"
                "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footer\" Target=\"footer1.xml\"/>"
                "</Relationships>";
            const std::string hdrXml =
                "<w:hdr xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                "<w:p><w:r><w:t>某市电子公文审阅样张</w:t></w:r></w:p></w:hdr>";
            const std::string ftrXml =
                "<w:ftr xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                "<w:p><w:r><w:t>公文核稿专页</w:t></w:r></w:p></w:ftr>";
            const std::string docXml =
                "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                "<w:body>"
                "<w:p><w:pPr><w:jc w:val=\"center\"/><w:pBdr><w:bottom w:val=\"single\" w:color=\"DC2626\"/></w:pBdr></w:pPr>"
                "<w:r><w:rPr><w:b/><w:sz w:val=\"40\"/><w:color w:val=\"DC2626\"/></w:rPr><w:t>某市人民政府办公厅通知</w:t></w:r></w:p>"
                "<w:tbl>"
                "<w:tr><w:tc><w:p><w:r><w:t>责任部门</w:t></w:r></w:p></w:tc>"
                "<w:tc><w:p><w:r><w:t>工作要求</w:t></w:r></w:p></w:tc></w:tr>"
                "<w:tr><w:tc><w:p><w:r><w:t>综合处</w:t></w:r></w:p></w:tc>"
                "<w:tc><w:p><w:r><w:t>认真进行进行工作部署。</w:t></w:r></w:p></w:tc></w:tr>"
                "</w:tbl>"
                "<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>"
                "<w:p><w:r><w:t>第二页续文：经研究，，决定印发实施。</w:t></w:r></w:p>"
                "</w:body></w:document>";

            int err = 0;
            zip_t* z = zip_open(docPath.toStdString().c_str(), ZIP_CREATE | ZIP_EXCL, &err);
            QVERIFY(z);
            auto addPart = [&](const char* name, const std::string& content) {
                zip_source_t* s = zip_source_buffer(z, content.data(), content.size(), 0);
                QVERIFY(zip_file_add(z, name, s, 0) >= 0);
            };
            addPart("word/_rels/document.xml.rels", relsXml);
            addPart("word/header1.xml", hdrXml);
            addPart("word/footer1.xml", ftrXml);
            addPart("word/document.xml", docXml);
            QCOMPARE(zip_close(z), 0);
        }

        MainWindow w;
        w.resize(1280, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/terms.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/ov.json");

        QVERIFY(w.openDocument(docPath));
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        auto* preview = w.wordPreview();
        QVERIFY(tree && preview);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() >= 2, 10000);

        // 验证多页切分与真实 QTextTable 网格构建成功
        QVERIFY2(preview->pageCount() >= 2, qPrintable(QString::number(preview->pageCount())));
        QVERIFY(!preview->document()->rootFrame()->childFrames().isEmpty());
        // 无校审问题的页眉/页脚不应被重复拼入正文末尾，而是在纸张页眉页脚区绘制
        QVERIFY(!preview->toPlainText().contains(QString::fromUtf8("[页眉]")));

        // 点击第 1 页 QTextTable 单元格内的“进行进行”高亮，应精确反向定位右侧列表对应项
        preview->scrollToPage(1);
        QTest::qWait(20);
        QTextCursor tblHit = preview->document()->find(QString::fromUtf8("进行进行"));
        QVERIFY(!tblHit.isNull());
        QTextCursor clickCur1(preview->document());
        clickCur1.setPosition(tblHit.selectionStart() + 1);
        const QRect r1 = preview->cursorRect(clickCur1);
        QTest::mouseClick(preview->viewport(), Qt::LeftButton, Qt::NoModifier, r1.center());
        QVERIFY(!tree->selectedItems().isEmpty());
        QCOMPARE(tree->selectedItems().first()->text(2), QString::fromUtf8("进行进行"));

        // 翻至第 2 页并验证第 2 页首段物理坐标确实落在第 2 张 A4 纸面上（Y > 1050px），且点击精确反查
        preview->scrollToPage(2);
        QTest::qWait(20);
        QCOMPARE(preview->currentPage(), 2);
        QTextCursor p2Hit = preview->document()->find(QString::fromUtf8("，，"));
        QVERIFY(!p2Hit.isNull());
        const QRectF p2BlockRect =
            preview->document()->documentLayout()->blockBoundingRect(p2Hit.block());
        QVERIFY2(p2BlockRect.top() > 1050.0, qPrintable(QString::number(p2BlockRect.top())));
        QTextCursor clickCur2(preview->document());
        clickCur2.setPosition(p2Hit.selectionStart());
        const QRect r2 = preview->cursorRect(clickCur2);
        QTest::mouseClick(preview->viewport(), Qt::LeftButton, Qt::NoModifier, r2.center());
        QVERIFY(!tree->selectedItems().isEmpty());
        QCOMPARE(tree->selectedItems().first()->text(2), QString::fromUtf8("，，"));

        const auto shotDir = qEnvironmentVariable("PROOF_SCREENSHOT_DIR");
        if (!shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
            w.resize(1360, 860);
            preview->scrollToPage(1);
            QTest::qWait(40);
            w.grab().save(shotDir + "/multipage-page1.png");

            // 采纳第 2 页标点并开启“原词→新词对照”，滚动至第 1 页页脚与第 2 页页眉交界处抓拍多页纸缝效果
            QVERIFY(QMetaObject::invokeMethod(&w, "onAccept", Qt::DirectConnection));
            w.setInlineDiffEnabled(true);
            if (auto* vbar = preview->verticalScrollBar()) {
                vbar->setValue(std::min(vbar->maximum(), 988));
            }
            QTest::qWait(40);
            w.grab().save(shotDir + "/multipage-gap-page2.png");

            // 切换“温润宣纸护眼底色”并抓拍第 1 页宣纸雅致效果
            if (auto* toneBtn = w.findChild<QPushButton*>("pillToggleBtn")) {
                toneBtn->setChecked(true);
            }
            w.setInlineDiffEnabled(false);
            preview->scrollToPage(1);
            QTest::qWait(40);
            w.grab().save(shotDir + "/multipage-warm-paper.png");
        }
    }

    void boutiqueMetricPillsWarmPaperAndInspectorAutoCollapse() {
        QTemporaryDir tmp;
        const QString doc = tmp.path() + "/boutique.txt";
        {
            QFile f(doc);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("研究，，决定增强工作效率。\n");
        }

        MainWindow w;
        w.resize(1280, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/terms.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/ov.json");

        auto* dock = w.findChild<QWidget*>("inspectorDock");
        auto* toneBtn = w.findChild<QPushButton*>("pillToggleBtn");
        auto* preview = w.wordPreview();
        QVERIFY(dock && toneBtn && preview);

        // 1) 欢迎页与纯阅读态：底部问题检视坞自动收起，最大化 A4 纸面阅读空间
        QVERIFY(dock->isHidden());
        QVERIFY(w.openDocument(doc));
        QVERIFY(dock->isHidden());

        // 2) 一键切换“温润宣纸护眼”底色
        QVERIFY(!preview->isWarmPaperTone());
        toneBtn->click();
        QVERIFY(preview->isWarmPaperTone());
        toneBtn->click();
        QVERIFY(!preview->isWarmPaperTone());

        // 3) 校审出问题后检视坞自动展开，顶部统计胶囊支持一键点击按严重度/待审状态筛选
        QVERIFY(QMetaObject::invokeMethod(&w, "onQuickReview", Qt::DirectConnection));
        auto* tree = w.findChild<QTreeWidget*>();
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() >= 2, 10000);
        QVERIFY(!dock->isHidden());

        auto* pillErr = w.findChild<QPushButton*>("metricPillErr");
        auto* pillSug = w.findChild<QPushButton*>("metricPillSug");
        auto* pillAll = w.findChild<QPushButton*>("metricPillAll");
        QVERIFY(pillErr && pillSug && pillAll);

        pillErr->click();
        QVERIFY(pillErr->isChecked());
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* it = tree->topLevelItem(i);
            if (!it->isHidden()) QCOMPARE(it->text(0), QString::fromUtf8("错误"));
        }

        pillSug->click();
        QVERIFY(pillSug->isChecked());
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* it = tree->topLevelItem(i);
            if (!it->isHidden()) QCOMPARE(it->text(0), QString::fromUtf8("建议"));
        }

        pillAll->click();
        QVERIFY(pillAll->isChecked());

        // 4) 模型配置对话框：精度协同档位持久化往返校验
        const QString mcfgPath = tmp.path() + "/model-profile.json";
        ModelConfigDialog mdlg(mcfgPath);
        auto* profCombo = mdlg.findChild<QComboBox*>("accuracyProfileCombo");
        QVERIFY(profCombo);
        const int guardIdx = profCombo->findData(QStringLiteral("precision_guard"));
        QVERIFY(guardIdx >= 0);
        profCombo->setCurrentIndex(guardIdx);
        QString err;
        QVERIFY2(mdlg.saveToFile(&err), qPrintable(err));

        ModelConfigDialog mdlg2(mcfgPath);
        QCOMPARE(mdlg2.runtimeConfig().accuracyProfile, std::string("precision_guard"));
    }

    void pasteToReviewOneClickChineseProtectAndTermCsvDialog() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        MainWindow w;
        w.resize(1280, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.service().setUserDictPath(tmp.path() + "/user-dict.txt");
        w.service().setUserTermDictPath(tmp.path() + "/user-terms.json");
        w.service().setUserRulesOverridePath(tmp.path() + "/user-ov.json");
        w.service().setUserRulesPackPath(tmp.path() + "/user-pack.json");
        w.service().setUserModelConfigPath(tmp.path() + "/user-model.json");

        // 1) 粘贴文本即审（零落盘临时文件）：自动检出“研究，，决定”与“布署”，并可一键复制更正后净稿
        QVERIFY(w.openPastedText(QString::fromUtf8("经研究，，决定抓好工作布署。"), true));
        QVERIFY(w.isScratchpadDocument());
        auto* tree = w.findChild<QTreeWidget*>();
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() >= 2, 10000);

        // 选中中文词“布署”，点击“加入保护词” -> 写入用户保护词典，再次粘贴校审时“布署”不再报错
        int bushuRow = -1;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            if (tree->topLevelItem(i)->text(2) == QString::fromUtf8("布署")) {
                bushuRow = i;
                break;
            }
        }
        QVERIFY(bushuRow >= 0);
        tree->setCurrentItem(tree->topLevelItem(bushuRow));
        const auto shotDir = qEnvironmentVariable("PROOF_SCREENSHOT_DIR");
        if (!shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
            w.resize(1360, 860);
            QTest::qWait(40);
            w.grab().save(shotDir + "/paste-protect-studio.png");
        }
        QVERIFY(QMetaObject::invokeMethod(&w, "onAddToDict", Qt::DirectConnection));
        QCOMPARE(tree->topLevelItem(bushuRow)->text(4), QString::fromUtf8("已加入词典"));

        // 采纳剩余高置信修改并复制净稿全文
        QCOMPARE(w.acceptAllSafe(), 1);
        QCOMPARE(w.revisedTextContent(), QString::fromUtf8("经研究，决定抓好工作布署。"));
        QVERIFY(w.copyRevisedTextToClipboard());

        // 重新触发粘贴校审：已被保护的“布署”应零误报，仅剩重复标点 1 项
        QVERIFY(w.openPastedText(QString::fromUtf8("经研究，，决定抓好工作布署。"), true));
        QTRY_VERIFY_WITH_TIMEOUT(!w.isBusy() && tree->topLevelItemCount() == 1, 10000);
        QCOMPARE(tree->topLevelItem(0)->text(2), QString::fromUtf8("，，"));

        // 2) TermDictDialog CSV 批量导入与导出闭环测试
        const QString csvIn = tmp.path() + "/dept_terms.csv";
        {
            QFile cf(csvIn);
            QVERIFY(cf.open(QIODevice::WriteOnly));
            cf.write("规范全称,变体或禁用词,类型,备注说明\n"
                     "数字化转型办公室,数转办,abbreviation,内部简称\n"
                     "依规办理,特事特办,forbidden,慎用表述\n");
        }
        TermDictDialog tdlg(tmp.path() + "/user-terms.json");
        QString err;
        const int imported = tdlg.importCsvFromFile(csvIn, &err);
        QVERIFY2(imported == 2, qPrintable(err));

        const QString csvOut = tmp.path() + "/dept_terms_out.csv";
        QVERIFY2(tdlg.exportCsvToFile(csvOut, &err), qPrintable(err));
        QFile outCheck(csvOut);
        QVERIFY(outCheck.open(QIODevice::ReadOnly));
        const QString exportedCsv = QString::fromUtf8(outCheck.readAll());
        QVERIFY(exportedCsv.contains(QString::fromUtf8("数字化转型办公室")));
        QVERIFY(exportedCsv.contains(QString::fromUtf8("forbidden")));

        // 3) 内置使用手册弹窗与主界面 TSRHS 版权标识验证
        HelpManualDialog manual(&w);
        auto* manualTabs = manual.findChild<QTabWidget*>();
        QVERIFY(manualTabs);
        QCOMPARE(manualTabs->count(), 4);
        bool sawTsrhsStatus = false;
        for (auto* lbl : w.findChildren<QLabel*>()) {
            if (lbl->text().contains(QStringLiteral("TSRHS"))) {
                sawTsrhsStatus = true;
                break;
            }
        }
        QVERIFY(sawTsrhsStatus);

        // 4) 模型配置中心：推理参数控件宽度充足（不截断）
        ModelConfigDialog mdlgCheck(tmp.path() + "/model-ui-check.json");
        for (auto* sb : mdlgCheck.findChildren<QSpinBox*>()) QVERIFY(sb->minimumWidth() >= 80);
        for (auto* dsb : mdlgCheck.findChildren<QDoubleSpinBox*>()) QVERIFY(dsb->minimumWidth() >= 90);
        if (!shotDir.isEmpty()) {
            mdlgCheck.show();
            QTest::qWait(40);
            mdlgCheck.grab().save(shotDir + "/model-config.png");

            manual.show();
            QTest::qWait(40);
            manual.grab().save(shotDir + "/help-manual.png");
        }
    }
};
QTEST_MAIN(TestGui)
#include "test_gui.moc"
