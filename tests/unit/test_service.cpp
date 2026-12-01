// ReviewService 服务层测试（implement.md §P3.1 / T5）。
// 覆盖：简单 DOCX 校审产出有效问题且 span 合法；长文档（≥1万字）不卡死且可取消；
// 用户词典（加入去重、写临时目录）。完全离线，不依赖模型。
#include <QtTest/QtTest>

#include "service/reviewService.h"
#include "common/unicode.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextStream>

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace proofreader;

namespace {

// 生成一份 ≥1 万字的中文文本 fixture（写入临时目录），返回路径。
QString makeLongText(const QString& dir) {
    const QString path = dir + "/long_doc.txt";
    QString para = QString::fromUtf8(
        "为了进一步加强机关公文处理工作规范化建设，全面提升办文质量和效率，"
        "切实减轻基层负担，现将有关要求和注意事项通知如下。各有关单位应当结合"
        "本单位实际，认真组织开展自查自纠，及时发现问题并限期整改，确保各项"
        "制度落到实处，取得实效。");
    QString doc;
    while (doc.length() < 12000) doc += para;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return QString();
    QTextStream ts(&f);
    ts.setCodec("UTF-8");
    ts << doc;
    f.close();
    return path;
}

// 同步驱动一次校审：等待 finished/failed/cancelled 之一。
// 说明：QSignalSpy::wait() 仅对“等待窗口内新发生”的发射返回 true，
// 而校审常在首个 wait 之前即完成（信号已入队），故这里改为轮询 spy 的
// count() 并用有界的 QTest::qWait() 驱动主线程事件循环以投递跨线程信号。
ReviewResult runReview(ReviewService& svc, const QString& path, bool full,
                       int timeoutMs, bool* cancelledOut) {
    *cancelledOut = false;
    QSignalSpy fin(&svc, &ReviewService::reviewFinished);
    QSignalSpy fail(&svc, &ReviewService::reviewFailed);
    QSignalSpy canc(&svc, &ReviewService::reviewCancelled);
    svc.startReview(path, full);

    QElapsedTimer wall;
    wall.start();
    int got = 0;
    while (got == 0 && wall.elapsed() < timeoutMs) {
        if (fin.count() > 0) got = 1;
        else if (fail.count() > 0) got = 2;
        else if (canc.count() > 0) got = 3;
        else QTest::qWait(50);
    }
    if (got == 1) return fin.first().value(0).value<ReviewResult>();
    ReviewResult r;
    r.ok = false;
    *cancelledOut = (got == 3);
    if (got == 2) r.error = fail.first().value(0).toString().toStdString();
    return r;
}

}  // namespace

class TestService : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
#ifdef PROOF_TEST_HUNSPELL_DIR
        setenv("PROOF_HUNSPELL_DIR", PROOF_TEST_HUNSPELL_DIR, 1);
#endif
    }
    void reviewSimpleDocx();
    void longDocCompletes();
    void cancellationHonored();
    void userDictAddAndDedup();
    void serviceReusesOnlyUnchangedResources() {
        QTemporaryDir temporary;
        const auto path = temporary.path() + "/draft.txt";
        QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("甲，，乙。\n\n丙，，丁。"); file.close();
        ReviewService service; service.setUserDictPath(temporary.path() + "/words.txt");
        bool cancelled = false;
        auto cold = runReview(service, path, false, 10000, &cancelled);
        QVERIFY(cold.ok); QVERIFY(cold.cacheMisses > 0);
        auto warm = runReview(service, path, false, 10000, &cancelled);
        QVERIFY(warm.ok); QVERIFY(warm.cacheHits > 0); QCOMPARE(warm.cacheMisses, 0);
        QCOMPARE(warm.issues.size(), cold.issues.size());
        QVERIFY(service.addToUserDict("localword"));
        auto changed = runReview(service, path, false, 10000, &cancelled);
        QVERIFY(changed.ok); QCOMPARE(changed.cacheHits, 0); QVERIFY(changed.cacheMisses > 0);
    }
    void restartFromFinishedSlot() {
        ReviewService svc;
        int completed = 0;
        connect(&svc, &ReviewService::reviewFinished, &svc, [&](const ReviewResult& r) {
            QVERIFY(r.ok);
            QVERIFY(!svc.isRunning());
            QVERIFY(!r.snapshot.maps.empty());
            QCOMPARE(r.sourceSha256.size(), size_t(64));
            if (++completed < 3)
                svc.startReview(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/simple.docx", false);
        });
        svc.startReview(QString::fromUtf8(PROOF_TEST_FIXTURES) + "/simple.docx", false);
        QTRY_COMPARE_WITH_TIMEOUT(completed, 3, 10000);
    }
};

void TestService::reviewSimpleDocx() {
    const QString fixture =
        QString::fromUtf8(PROOF_TEST_FIXTURES) + "/simple.docx";
    QVERIFY(QFile::exists(fixture));

    ReviewService svc;
    bool cancelled = false;
    const ReviewResult r = runReview(svc, fixture, false, 60000, &cancelled);
    QCOMPARE(cancelled, false);
    QVERIFY2(r.ok, qPrintable(QString::fromStdString(r.error)));
    QVERIFY(!r.blocks.empty());
    QVERIFY(!r.issues.empty());
    QCOMPARE(QString::fromStdString(r.kind), QString("docx"));

    // 每个 issue 的码点区间必须落在对应块文本范围内，且 start<=end。
    std::map<std::string, const TextBlock*> byId;
    for (const auto& b : r.blocks) byId[b.id] = &b;
    for (const auto& iss : r.issues) {
        auto it = byId.find(iss.anchor.blockId);
        QVERIFY2(it != byId.end(),
                 qPrintable(QString("issue 引用不存在的块：%1")
                                .arg(QString::fromStdString(iss.anchor.blockId))));
        const uint32_t nCp = unicode::countCodePoints(it->second->textUtf8);
        QVERIFY2(iss.anchor.span.startCp <= iss.anchor.span.endCp,
                 qPrintable(QString::fromStdString(iss.id)));
        QVERIFY2(iss.anchor.span.endCp <= nCp,
                 qPrintable(QString("span 越界 %1 endCp=%2 nCp=%3")
                                .arg(QString::fromStdString(iss.id))
                                .arg(iss.anchor.span.endCp)
                                .arg(nCp)));
        // 定位到的原文与 issue.original 一致（正确定位红线）。
        const std::string located =
            unicode::sliceCp(it->second->textUtf8, iss.anchor.span.startCp,
                             iss.anchor.span.endCp);
        QCOMPARE(QString::fromStdString(located),
                 QString::fromStdString(iss.original));
    }
    qInfo("simple.docx: blocks=%d issues=%d elapsed=%lldms",
          int(r.blocks.size()), int(r.issues.size()),
          static_cast<long long>(r.elapsedMs));
}

void TestService::longDocCompletes() {
    QTemporaryDir tmp;
    const QString path = makeLongText(tmp.path());
    ReviewService svc;
    bool cancelled = false;
    QElapsedTimer t;
    t.start();
    const ReviewResult r = runReview(svc, path, false, 60000, &cancelled);
    const qint64 ms = t.elapsed();
    QCOMPARE(cancelled, false);
    QVERIFY2(r.ok, qPrintable(QString::fromStdString(r.error)));
    QVERIFY(!r.blocks.empty());
    // “不卡死”：在硬超时内完成（runReview 超时则 ok=false 已判失败）。
    QVERIFY2(ms < 180000, "长文档校审超出超时");
    qInfo("long doc (>=1万字): blocks=%d issues=%d elapsed=%lldms",
          int(r.blocks.size()), int(r.issues.size()), ms);
}

void TestService::cancellationHonored() {
    QTemporaryDir tmp;
    const QString path = makeLongText(tmp.path());
    ReviewService svc;
    QSignalSpy canc(&svc, &ReviewService::reviewCancelled);
    QSignalSpy fin(&svc, &ReviewService::reviewFinished);
    svc.startReview(path, false);
    svc.cancel();  // 立即请求取消
    // 轮询：等待取消（或极少数情况下的抢先完成）信号被投递。
    QElapsedTimer wall;
    wall.start();
    while (canc.count() == 0 && fin.count() == 0 && wall.elapsed() < 60000)
        QTest::qWait(50);
    QVERIFY2(canc.count() > 0, "取消未被响应");
    // 取消后服务应已释放工作线程，不再处于运行态。
    QCOMPARE(svc.isRunning(), false);
}

void TestService::userDictAddAndDedup() {
    QTemporaryDir tmp;
    const QString dict = tmp.path() + "/user-dict.txt";
    ReviewService svc;
    svc.setUserDictPath(dict);
    QCOMPARE(svc.userDictPath(), dict);

    QFile initial(dict); QVERIFY(initial.open(QIODevice::WriteOnly)); initial.write("existingword"); initial.close();
    QVERIFY(svc.addToUserDict("专有名词A"));
    QVERIFY(svc.addToUserDict("专有名词A"));  // 幂等：不重复写入
    QVERIFY(svc.addToUserDict("另一个词B"));
    QVERIFY(!svc.addToUserDict("bad\nword"));
    QVERIFY(!svc.addToUserDict("#comment"));
    QVERIFY(!svc.addToUserDict("   "));  // 空/纯空白不入词典

    QFile f(dict);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QTextStream ts(&f);
    ts.setCodec("UTF-8");
    const QString content = ts.readAll();
    f.close();
    QVERIFY(content.startsWith("existingword\n"));
    QCOMPARE(content.count("专有名词A"), 1);  // 去重成功
    QCOMPARE(content.count("另一个词B"), 1);
}

QTEST_GUILESS_MAIN(TestService)
#include "test_service.moc"
