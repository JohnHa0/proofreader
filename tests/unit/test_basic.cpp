#include <QtTest>
#include "common/config.h"
#include "common/unicode.h"
#include "proofreader/api/types.h"
#include "inference/nullCscBackend.h"

class BasicTest : public QObject {
    Q_OBJECT
private slots:
    void utf8ChineseCount() {
        // “研究，，决定” = 7 个码点
        QCOMPARE(proofreader::unicode::countCodePoints("研究，，决定"), uint32_t(6));
        QCOMPARE(proofreader::unicode::countCodePoints("a"), uint32_t(1));
    }
    void codePointAtAndSlice() {
        std::string s = "公文测试";  // 4 个码点
        QCOMPARE(proofreader::unicode::codePointAt(s, 0), uint32_t(0x516C));
        QCOMPARE(proofreader::unicode::codePointAt(s, 3), uint32_t(0x8BD5));
        QCOMPARE(proofreader::unicode::codePointAt(s, 99), UINT32_MAX);
        QCOMPARE(proofreader::unicode::sliceCp(s, 1, 3), std::string("文测"));
    }
    void indexedUnicodeMatchesReference() {
        const std::string text = "A公文𠀀😀，。";
        const proofreader::unicode::TextIndex index(text);
        QCOMPARE(index.size(), proofreader::unicode::countCodePoints(text));
        for (uint32_t i = 0; i <= index.size() + 1; ++i) {
            QCOMPARE(index.at(i), proofreader::unicode::codePointAt(text, i));
            for (uint32_t j = i; j <= index.size() + 1; ++j)
                QCOMPARE(index.slice(i, j), proofreader::unicode::sliceCp(text, i, j));
        }
        const std::string empty;
        QCOMPARE(proofreader::unicode::TextIndex(empty).size(), uint32_t(0));
    }
    void chinesePunctuationRecognition() {
        // 全角逗号 U+FF0C 是码点边界起点；中文标点码点值应可被 codePointAt 读出
        std::string s = "a，b";
        QCOMPARE(proofreader::unicode::codePointAt(s, 1), uint32_t(0xFF0C));
    }
    void emptyText() {
        QCOMPARE(proofreader::unicode::countCodePoints(""), uint32_t(0));
        QCOMPARE(proofreader::unicode::sliceCp("", 0, 0), std::string(""));
    }
    void configDefaultsAndLoad() {
        proofreader::AppConfig d = proofreader::AppConfig::defaults();
        QVERIFY(!d.error.has_value());
        QCOMPARE(d.maxZipMembers, size_t(5000));
        QVERIFY(proofreader::AppConfig::load("/nonexistent/nope.json").error.has_value());
        QDir tmp(QDir::tempPath());
        QFile f(tmp.filePath("proof_cfg_test.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"doc_type\":\"notice\",\"limits\":{\"max_zip_members\":42}}");
        f.close();
        proofreader::AppConfig c = proofreader::AppConfig::load(f.fileName().toStdString());
        QVERIFY(!c.error.has_value());
        QCOMPARE(c.docType, std::string("notice"));
        QCOMPARE(c.maxZipMembers, size_t(42));
        proofreader::SecurityLimits lim = c.securityLimits();
        QCOMPARE(lim.maxZipMembers, size_t(42));
        QFile::remove(f.fileName());
    }
    void reviewModeAndNullBackend() {
        QCOMPARE(static_cast<int>(proofreader::ReviewMode::Rules), 0);
        proofreader::NullCscBackend b;
        QCOMPARE(b.available(), false);
        QVERIFY(!b.unavailableReason().empty());
        proofreader::TextBlock t;
        t.textUtf8 = "任意";
        QCOMPARE(b.suggest(t).size(), 0u);
    }
    void spanBoundary() {
        proofreader::Span s{3, 5};
        QVERIFY(s.valid());
        proofreader::Span bad{5, 3};
        QVERIFY(!bad.valid());
    }
};

#include "test_basic.moc"
QTEST_MAIN(BasicTest)
