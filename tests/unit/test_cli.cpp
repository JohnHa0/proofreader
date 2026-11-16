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
    }
};
QTEST_GUILESS_MAIN(TestCli)
#include "test_cli.moc"
