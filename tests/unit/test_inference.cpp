// 推理层纯函数单元测试（T9/P5）：句子分窗（自然句切分 + 带重叠长句窗口 + 码点映射回原文）
// 与增量缓存键 (段落哈希, 模型, tokenizer, 词典, 配置)。
// 这些是 P5.2 中不依赖 ONNX Runtime 的纯逻辑，可在当前构建（PROOF_WITH_ONNX=OFF）下真实测试。
// 红线：推理本体（ORT 执行 / 线程调优 / FP32·INT8 指标 / ARM·x86 等价）仍为 BLOCKED，此处不伪造。
#include <QtTest/QtTest>
#include <string>
#include <vector>

#include "common/unicode.h"
#include "inference/cacheKey.h"
#include "inference/reviewPolicy.h"
#include "inference/wordpieceTokenizer.h"
#include "inference/cscDecoder.h"
#include "inference/modelConfig.h"
#include <QTemporaryDir>
#include "inference/sentenceWindow.h"

using namespace proofreader;

namespace {
// 20 个汉字，无内部终止符（一个长句）。
const std::string kLong = "一二三四五六七八九十一二三四五六七八九十";
}  // namespace

class TestInference : public QObject {
    Q_OBJECT
private slots:
    void expressionContextRankingCachesWithoutVetoingRules() {
        struct Context : ICscBackend {
            mutable int calls = 0;
            std::string backendName() const override { return "context-test"; }
            bool available() const override { return true; }
            std::string unavailableReason() const override { return {}; }
            std::vector<Issue> suggest(const TextBlock&) const override { return {}; }
            std::optional<double> replacementLogRatio(const TextBlock&, const Issue&) const override { ++calls; return -0.5; }
        } context;
        TextBlock block; block.id = "p"; block.textUtf8 = "增强工作效率。";
        Issue issue; issue.id = "x"; issue.sourceId = "LANG.EXPRESSION"; issue.anchor.blockId = "p";
        issue.anchor.span = {0, 2}; issue.original = "增强"; issue.suggestion = "提高";
        std::vector<Issue> issues{issue};
        rules::BlockCheckCache cache(32);
        inference::refineExpressionIssues(context, {block}, issues, &cache, "context-v1");
        QCOMPARE(context.calls, 1); QCOMPARE(issues.size(), size_t(1));
        QVERIFY(issues[0].explanation.find("未支持") != std::string::npos);
        QCOMPARE(issues[0].fixKind, FixKind::Replace);
        issues = {issue};
        inference::refineExpressionIssues(context, {block}, issues, &cache, "context-v1");
        QCOMPARE(context.calls, 1);
        issues = {issue};
        inference::refineExpressionIssues(context, {block}, issues, &cache, "context-v2");
        QCOMPARE(context.calls, 2);
    }
    void modelScopeAndCachedSuggestions() {
        struct Backend : ICscBackend {
            mutable int calls = 0;
            std::string backendName() const override { return "fake-test"; }
            bool available() const override { return true; }
            std::string unavailableReason() const override { return {}; }
            std::vector<Issue> suggest(const TextBlock& block) const override {
                ++calls; Issue issue; issue.anchor.blockId = block.id; issue.original = block.textUtf8;
                return {issue};
            }
        } backend;
        rules::BlockCheckCache cache(16);
        std::vector<TextBlock> blocks(5);
        for (size_t i = 0; i < blocks.size(); ++i) { blocks[i].id = std::to_string(i); blocks[i].textUtf8 = "核对"; }
        Issue suspect; suspect.anchor.blockId = "2"; suspect.category = "typo";
        const auto selected = inference::modelBlockSelection(blocks, {suspect}, true);
        QVERIFY(!selected[0]); QVERIFY(selected[1]); QVERIFY(selected[2]); QVERIFY(selected[3]); QVERIFY(!selected[4]);
        int hits = 0;
        inference::cachedModelSuggestions(backend, blocks[0], &cache, "model-v1", &hits);
        inference::cachedModelSuggestions(backend, blocks[0], &cache, "model-v1", &hits);
        QCOMPARE(backend.calls, 1); QCOMPARE(hits, 1);
        inference::cachedModelSuggestions(backend, blocks[0], &cache, "model-v2", &hits);
        QCOMPARE(backend.calls, 2);
        auto config = ModelRuntimeConfig::defaults();
        const auto fingerprint = modelResourceFingerprint(config);
        config.minConfidence = 0.92;
        QVERIFY(modelResourceFingerprint(config) != fingerprint);
    }
    void tokenizerAndDecoderContract() {
        inference::WordPieceTokenizer tokenizer;
        std::string error;
        QVERIFY(tokenizer.loadVocabText("[PAD]\n[UNK]\n[CLS]\n[SEP]\n[MASK]\n在\n再\n中\n国\nhello\n##s\n", &error));
        const auto encoded = tokenizer.encode("在", 7);
        QCOMPARE(encoded.tokens.size(), size_t(3));
        QCOMPARE(encoded.tokens[1].startCp, uint32_t(7));
        QCOMPARE(encoded.tokens[1].endCp, uint32_t(8));
        const auto count = tokenizer.vocabSize();
        std::vector<float> logits(encoded.tokens.size() * count, -12.0f);
        logits[count + tokenizer.tokenToId("再")] = 12.0f;
        inference::ConfusionSet confusion;
        inference::CscDecodeConfig config;
        const auto issues = inference::decodeCscWindowLogits(encoded, logits.data(), 3, count, tokenizer, confusion, config, "p1", "test", "1");
        QCOMPARE(issues.size(), size_t(1));
        QCOMPARE(issues[0].original, std::string("在"));
        QCOMPARE(issues[0].suggestion, std::string("再"));
        QCOMPARE(issues[0].anchor.span.startCp, uint32_t(7));
        inference::WordPieceTokenizer invalid;
        QVERIFY(!invalid.loadVocabText("a\nb\nc\nd\ne\nf\ng\nh\ni\nj\n", &error));
        QVERIFY(!error.empty());
        logits[count + tokenizer.tokenToId("在")] = 15.0f;
        QVERIFY(inference::decodeCscWindowLogits(encoded, logits.data(), 3, count, tokenizer, confusion, config, "p1", "test", "1").empty());
    }
    void modelConfigurationRoundTrip() {
        QTemporaryDir temporary;
        const auto path = (temporary.path() + "/model.json").toStdString();
        auto config = ModelRuntimeConfig::defaults();
        config.enabled = false;
        config.suspectOnly = true;
        config.modelPackDir = temporary.path().toStdString();
        config.threads = 3;
        config.minConfidence = 0.91;
        config.inferenceStrategy = "direct_csc";
        QVERIFY(config.saveToFile(path));
        const auto saved = ModelRuntimeConfig::loadFromFile(path);
        QCOMPARE(saved.threads, 3);
        QVERIFY(saved.suspectOnly);
        QCOMPARE(saved.minConfidence, 0.91);
        QCOMPARE(saved.inferenceStrategy, std::string("direct_csc"));
        QVERIFY(resolveActiveModelConfig(path).modelPackDir.empty());
    }
    void strictConfusionAndTermProtection() {
        inference::WordPieceTokenizer tokenizer;
        QVERIFY(tokenizer.loadVocabText("[PAD]\n[UNK]\n[CLS]\n[SEP]\n[MASK]\n在\n再\n中\n国\n猫\n狗\n"));
        const auto encoded = tokenizer.encode("在");
        const auto count = tokenizer.vocabSize();
        std::vector<float> logits(3 * count, -20.0f);
        logits[count + tokenizer.tokenToId("猫")] = 20.0f;
        inference::ConfusionSet confusion;
        inference::CscDecodeConfig config;
        QVERIFY(inference::decodeCscWindowLogits(encoded, logits.data(), 3, count, tokenizer, confusion, config, "p", "m", "1").empty());
        config.requireConfusionSet = false;
        QCOMPARE(inference::decodeCscWindowLogits(encoded, logits.data(), 3, count, tokenizer, confusion, config, "p", "m", "1").size(), size_t(1));
        const auto terms = rules::TermDictionary::load(R"({"terms":[{"canonical":"中国","variants":[{"name":"旧称","status":"historical"}]}]})");
        const auto protection = inference::modelProtectionDictionary(terms, {"在在"});
        const auto matches = protection.match("中国在在旧称");
        Issue issue; issue.anchor.span = {2, 3};
        QVERIFY(inference::overlapsProtectedTerm(issue, matches));
        issue.anchor.span = {4, 5};
        QVERIFY(!inference::overlapsProtectedTerm(issue, matches));
    }
    // ---- 自然句切分 ----
    void splitThreeSentences()
    {
        const std::string t = "第一句。第二句！第三句？";
        const auto sents = inference::splitNaturalSentences(t);
        QCOMPARE(sents.size(), static_cast<size_t>(3));
        QCOMPARE(unicode::sliceCp(t, sents[0].first, sents[0].second), std::string("第一句。"));
        QCOMPARE(unicode::sliceCp(t, sents[1].first, sents[1].second), std::string("第二句！"));
        QCOMPARE(unicode::sliceCp(t, sents[2].first, sents[2].second), std::string("第三句？"));
    }
    void splitSkipsBlankRuns()
    {
        const std::string t = "甲。\n\n乙！";
        const auto sents = inference::splitNaturalSentences(t);
        QCOMPARE(sents.size(), static_cast<size_t>(2));
        QCOMPARE(unicode::sliceCp(t, sents[0].first, sents[0].second), std::string("甲。"));
        QCOMPARE(unicode::sliceCp(t, sents[1].first, sents[1].second), std::string("乙！"));
    }
    void splitTrailingNoTerminator()
    {
        const std::string t = "开头结尾无标点";
        const auto sents = inference::splitNaturalSentences(t);
        QCOMPARE(sents.size(), static_cast<size_t>(1));
        QCOMPARE(sents[0].first, 0u);
        QCOMPARE(sents[0].second, static_cast<std::uint32_t>(unicode::countCodePoints(t)));
    }
    void splitEmpty()
    {
        QVERIFY(inference::splitNaturalSentences("").empty());
        QVERIFY(inference::splitNaturalSentences("   ").empty());
    }

    // ---- 长句带重叠窗口 ----
    void shortSentenceOneWindow()
    {
        const auto wins = inference::windowSentences("短句。", 512, 32);
        QCOMPARE(wins.size(), static_cast<size_t>(1));
        QVERIFY(!wins[0].partOfLongSentence);
        QCOMPARE(wins[0].startCp, 0u);
        QCOMPARE(wins[0].endCp, 3u);
        QCOMPARE(wins[0].text, std::string("短句。"));
    }
    void longWindowsCoverWithoutGaps()
    {
        // maxTokens=8, overlap=2 → step=6。20 码点 → 窗口 [0,8][6,14][12,20]
        const auto wins = inference::windowSentences(kLong, 8, 2);
        QCOMPARE(wins.size(), static_cast<size_t>(3));
        QVERIFY(std::all_of(wins.begin(), wins.end(),
                            [](const inference::SentenceWindow& w) { return w.partOfLongSentence; }));
        QCOMPARE(wins.front().startCp, 0u);
        QCOMPARE(wins.back().endCp, 20u);
        // 无缺口：每个窗口的文本 == 原文对应码点切片
        for (const auto& w : wins) {
            QCOMPARE(w.text, unicode::sliceCp(kLong, w.startCp, w.endCp));
            QVERIFY(w.endCp > w.startCp);
            QVERIFY(w.endCp - w.startCp <= 8);
        }
        // 相邻窗口重叠恰为 overlap：second.start < first.end
        QVERIFY(wins[1].startCp < wins[0].endCp);
        QCOMPARE(wins[0].endCp - wins[1].startCp, 2u);
        // 整体覆盖 [0,20) 无缺口：w[i+1].start <= w[i].end 且首个=0 末个=20
        for (size_t i = 1; i < wins.size(); ++i) {
            QVERIFY(wins[i].startCp <= wins[i - 1].endCp);
        }
    }
    void longWindowsNoOverlap()
    {
        // overlap=0 → step=8 → [0,8][8,16][16,20]
        const auto wins = inference::windowSentences(kLong, 8, 0);
        QCOMPARE(wins.size(), static_cast<size_t>(3));
        QCOMPARE(wins[1].startCp, wins[0].endCp);  // 无缝
        QCOMPARE(wins[2].startCp, wins[1].endCp);
        QCOMPARE(wins[2].endCp, 20u);
    }
    void clampsOverlapToHalfWindow()
    {
        // overlap 被夹取到 maxTokens/2=2；step 恒 >0，必收敛
        const auto wins = inference::windowSentences(kLong, 4, 100);
        QVERIFY(!wins.empty());
        QCOMPARE(wins.back().endCp, 20u);
        for (const auto& w : wins) QVERIFY(w.endCp - w.startCp <= 4);
        for (size_t i = 1; i < wins.size(); ++i) QVERIFY(wins[i].startCp > wins[i - 1].startCp);
    }
    void clampsMaxTokensMinimum()
    {
        // maxTokens<2 → 2；"abcdef." 7 码点单句 → [0,2][2,4][4,6][6,7]
        const auto wins = inference::windowSentences("abcdef.", 0, 0);
        QCOMPARE(wins.size(), static_cast<size_t>(4));
        QCOMPARE(wins.front().startCp, 0u);
        QCOMPARE(wins.back().endCp, 7u);
    }

    // ---- 增量缓存键 ----
    void cacheValidationUsesCurrentInput() {
        inference::CacheKeyInputs good;
        good.paragraphHash = "p"; good.modelVersion = "m"; good.tokenizerVersion = "t";
        QVERIFY(good.valid());
        auto bad = good; bad.configVersion = std::string("bad") + char(31);
        QVERIFY(!bad.valid());
    }
    void cacheKeyDeterministic()
    {
        inference::CacheKeyInputs in;
        in.paragraphHash = "aabbcc";
        in.modelVersion = "csc-small:0.1.0";
        in.tokenizerVersion = "vp-v1";
        in.dictionaryVersion = "term:1.0.0";
        in.configVersion = "rules:1.1.0";
        QCOMPARE(inference::makeCacheKey(in), inference::makeCacheKey(in));
        QCOMPARE(inference::makeCacheKey(in).size(), static_cast<size_t>(64));  // SHA256 hex
    }
    void cacheKeyDiffersByParagraph()
    {
        inference::CacheKeyInputs a, b;
        a.paragraphHash = "h1"; b.paragraphHash = "h2";
        a.modelVersion = b.modelVersion = "m";
        a.tokenizerVersion = b.tokenizerVersion = "t";
        QVERIFY(inference::makeCacheKey(a) != inference::makeCacheKey(b));
    }
    void cacheKeyDiffersByModelAndConfig()
    {
        inference::CacheKeyInputs base;
        base.paragraphHash = "h"; base.modelVersion = "m1"; base.tokenizerVersion = "t";
        inference::CacheKeyInputs m2 = base; m2.modelVersion = "m2";
        inference::CacheKeyInputs cfg = base; cfg.configVersion = "1";
        inference::CacheKeyInputs cfgNone = base; cfgNone.configVersion = "";
        QVERIFY(inference::makeCacheKey(m2) != inference::makeCacheKey(base));
        QVERIFY(inference::makeCacheKey(cfg) != inference::makeCacheKey(cfgNone));  // "1" vs none
    }
    void cacheKeyCanonicalContainsFields()
    {
        inference::CacheKeyInputs in;
        in.paragraphHash = "P#HASH"; in.modelVersion = "csc-small:0.1.0";
        in.tokenizerVersion = "vp-v1"; in.dictionaryVersion = ""; in.configVersion = "";
        const auto c = inference::cacheKeyCanonical(in);
        QVERIFY(c.find("P#HASH") != std::string::npos);
        QVERIFY(c.find("csc-small:0.1.0") != std::string::npos);
        QVERIFY(c.find("vp-v1") != std::string::npos);
        QVERIFY(c.find('\x1F') != std::string::npos);
        QVERIFY(c.find("none") != std::string::npos);  // 空 dict/cfg 归一
    }
    void cacheKeyValidRejectsEmpty()
    {
        inference::CacheKeyInputs in;
        in.modelVersion = "m"; in.tokenizerVersion = "t";
        QVERIFY(!in.valid());  // paragraphHash 空
        in.paragraphHash = "h";
        QVERIFY(in.valid());
        in.modelVersion = "";
        QVERIFY(!in.valid());  // modelVersion 空
    }
    void cacheKeyReadableNormalizesOptional()
    {
        inference::CacheKeyInputs in;
        in.paragraphHash = "h"; in.modelVersion = "m"; in.tokenizerVersion = "t";
        const auto r = inference::cacheKeyReadable(in);
        QVERIFY(r.find("para=h") != std::string::npos);
        QVERIFY(r.find("|dict=none") != std::string::npos);
        QVERIFY(r.find("|cfg=none") != std::string::npos);
    }
};

QTEST_MAIN(TestInference)
#include "test_inference.moc"
