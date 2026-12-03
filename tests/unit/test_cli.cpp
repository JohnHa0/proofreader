#include <QtTest/QtTest>
#include <QProcess>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
class TestCli : public QObject {
    Q_OBJECT
private slots:
    void benchmarkAndErrors() {
        const QString cli = QString::fromUtf8(PROOF_TEST_CLI);
        const QString source = QString::fromUtf8(PROOF_TEST_FIXTURES) + "/copy_target.docx";
        auto run = [&](QStringList args, int expected) {
            QProcess process;
            process.start(cli, args);
            if (!process.waitForFinished(10000)) return QByteArray();
            if (process.exitCode() != expected) return QByteArray();
            return process.readAllStandardOutput() + process.readAllStandardError();
        };
        auto report = QJsonDocument::fromJson(run({"bench", source, "--iterations", "3"}, 0)).object();
        QCOMPARE(report["iterations"].toInt(), 3);
        QVERIFY(report["p50_ms"].toDouble() > 0);
        QVERIFY(report["p95_ms"].toDouble() >= report["p50_ms"].toDouble());
        QVERIFY(!run({"bench", source, "--iterations", "0"}, 2).isEmpty());
        QVERIFY(!run({"bench", "/missing.docx"}, 1).isEmpty());
        QVERIFY(!run({"check", source, "--output", source}, 2).isEmpty());
        QTemporaryDir tmp;
        const QString output = tmp.path() + "/bench.json";
        run({"bench", source, "--iterations", "1", "--output", output}, 0);
        QFile saved(output);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(saved.readAll()).isObject());

        // 验证 doctor 扩展槽位预检输出与 bench --mode full 回退行为
        const QString modelCfg = tmp.path() + "/model-cfg.json";
        {
            QFile cf(modelCfg);
            QVERIFY(cf.open(QIODevice::WriteOnly));
            cf.write(R"({
                "schema": "proofreader-model-config-v2",
                "enabled": false,
                "extension_slots": [
                    {"slot_id": "onnx_electra", "enabled": true, "pack_dir": "", "extra_param": "suspect_threshold=0.8"}
                ]
            })");
        }
        const QByteArray docOut = run({"doctor", "--model-config", modelCfg}, 0);
        QVERIFY2(docOut.contains("ext_slot[onnx_electra]:"), docOut.constData());

        const QByteArray fullBenchRaw = run({"bench", source, "--mode", "full", "--model-config", modelCfg, "--iterations", "2"}, 0);
        const auto fullBench = QJsonDocument::fromJson(fullBenchRaw).object();
        QCOMPARE(fullBench["iterations"].toInt(), 2);
        QCOMPARE(fullBench["run_mode"].toString(), QStringLiteral("rules"));
    }
};
QTEST_GUILESS_MAIN(TestCli)
#include "test_cli.moc"
