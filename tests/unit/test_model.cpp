// 模型层单元测试（T8/P4）：ModelManifest 校验 + 后端工厂 + 缺失自动回退。
// 红线门禁：绝不伪造模型结果——后端不可用时 available()==false 且给出诚实原因，
// suggest() 恒为空。ONNX Runtime 未编译（PROOF_WITH_ONNX=OFF）时即便清单合法也不可用。
#include <QtTest/QtTest>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <string>

#include "inference/cscBackend.h"
#include "inference/cscDecoder.h"
#include "inference/modelManifest.h"
#include "inference/onnxBackend.h"
#include "inference/reviewPolicy.h"
#include "proofreader/api/types.h"

using namespace proofreader;

namespace {

// 合法清单 JSON（sha256 占位，由用例按需替换）。
const char* kValidManifestJson = R"({
  "id": "csc-small",
  "version": "0.1.0",
  "runtime": "onnx",
  "format": "onnx",
  "opset": 13,
  "max_tokens": 512,
  "input_names": ["input_ids", "attention_mask", "token_type_ids"],
  "output_names": ["logits"],
  "tokenizer_type": "bert_wordpiece",
  "normalization": "none",
  "sha256": ""
})";

std::string sha256HexOfBytes(const std::string& bytes) {
    return QCryptographicHash::hash(QByteArray(bytes.data(), static_cast<int>(bytes.size())),
                                    QCryptographicHash::Sha256)
        .toHex()
        .toStdString();
}

// 在 tmp 目录写入模型文件并返回其 sha256（便于构造匹配/不匹配的清单）。
// 写入失败返回空串（用例以 QVERIFY 检查非空）。
std::string writeModelFile(const QString& dir, const QString& name,
                           const std::string& content) {
    QFile f(QDir(dir).filePath(name));
    if (!f.open(QIODevice::WriteOnly)) return std::string();
    f.write(content.c_str(), static_cast<qint64>(content.size()));
    f.close();
    return sha256HexOfBytes(content);
}

std::string manifestWithSha(const std::string& sha) {
    std::string j = kValidManifestJson;
    const size_t pos = j.find("\"sha256\": \"\"");
    if (pos == std::string::npos) return std::string();
    j.replace(pos, std::string("\"sha256\": \"\"").size(),
              std::string("\"sha256\": \"") + sha + "\"");
    return j;
}
}  // namespace

class TestModel : public QObject {
    Q_OBJECT

private slots:
    void realContextModelRanksCollocationsWhenConfigured() {
        const auto path = qgetenv("PROOF_TEST_CONTEXT_MODEL_PACK_DIR");
        if (path.isEmpty() || !OnnxCscBackend::isOnnxCompiledIn()) QSKIP("Optional contextual language model is not configured");
        OnnxCscBackend context(path.toStdString());
        QVERIFY2(context.available(), context.unavailableReason().c_str());
        TextBlock block; block.id = "p"; block.textUtf8 = "增强工作效率。";
        Issue issue; issue.anchor.span = {0, 2}; issue.original = "增强"; issue.suggestion = "提高";
        const auto score = context.replacementLogRatio(block, issue);
        QVERIFY(score.has_value()); QVERIFY(*score > 0);
        block.textUtf8 = "请认@真办理工作。";
        issue.anchor.span = {2, 3}; issue.original = "@"; issue.suggestion.clear(); issue.fixKind = FixKind::Delete;
        QVERIFY(context.replacementLogRatio(block, issue).has_value());
        block.textUtf8 = "本着公开透明为原则。";
        issue.anchor.span = {0, 2}; issue.original = "本着"; issue.suggestion = "以"; issue.fixKind = FixKind::Replace;
        QVERIFY(context.replacementLogRatio(block, issue).has_value());
        issue.fixKind = FixKind::ReviewOnly;
        QVERIFY(!context.replacementLogRatio(block, issue));
    }
    void incompatibleLogitsAreReportedInsteadOfSuccessfulEmptyReview() {
        if (!OnnxCscBackend::isOnnxCompiledIn()) QSKIP("ONNX Runtime disabled");
        QTemporaryDir tmp;
        // ONNX Constant FLOAT [1,3,10], with INT64 input_ids [1,3].
        const auto bytes = QByteArray::fromBase64("CAc69gEKqwESBmxvZ2l0cyIIQ29uc3RhbnQqlgEKBXZhbHVlKokBCAEIAwgKEAEieAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAEIFdmFsdWWgAQQSC3dyb25nLXZvY2FiWhsKCWlucHV0X2lkcxIOCgwIBxIICgIIAQoCCANiHAoGbG9naXRzEhIKEAgBEgwKAggBCgIIAwoCCApCBAoAEA0=");
        const auto sha = writeModelFile(tmp.path(), "model.onnx", bytes.toStdString());
        writeModelFile(tmp.path(), "vocab.txt", "[PAD]\n[UNK]\n[CLS]\n[SEP]\n[MASK]\n在\n再\n中\n国\n猫\n狗\n");
        writeModelFile(tmp.path(), "manifest.json", manifestWithSha(sha));
        OnnxCscBackend backend(tmp.path().toStdString());
        QVERIFY2(backend.available(), backend.unavailableReason().c_str());
        TextBlock block; block.id = "p"; block.textUtf8 = "在";
        QVERIFY(backend.suggest(block).empty());
        QVERIFY(!backend.available());
        QVERIFY(backend.unavailableReason().find("vocab.txt") != std::string::npos);
    }
    void realModelInferenceWhenConfigured() {
        const auto directory = qgetenv("PROOF_TEST_MODEL_PACK_DIR");
        if (directory.isEmpty() || !OnnxCscBackend::isOnnxCompiledIn()) QSKIP("Optional real-model pack is not configured");
        OnnxCscBackend backend(directory.toStdString());
        QVERIFY2(backend.available(), backend.unavailableReason().c_str());
        TextBlock block; block.id = "real"; block.textUtf8 = "各单位要认真贯彻落实工作部署。";
        for (const auto& issue : backend.suggest(block)) {
            QVERIFY(issue.anchor.span.endCp > issue.anchor.span.startCp);
            QVERIFY(issue.original != issue.suggestion);
            QVERIFY(!issue.safeToOfferApply);
        }
        QVERIFY2(backend.available(), backend.unavailableReason().c_str());
    }
    // ---------- loadModelManifest ----------
    void loadValid() {
        ModelManifest m;
        std::string err;
        QVERIFY(loadModelManifest(manifestWithSha("ab12"), m, err));
        QCOMPARE(m.id, std::string("csc-small"));
        QCOMPARE(m.version, std::string("0.1.0"));
        QCOMPARE(m.runtime, std::string("onnx"));
        QCOMPARE(m.format, std::string("onnx"));
        QCOMPARE(m.opset, 13);
        QCOMPARE(m.maxTokens, 512);
        QCOMPARE(m.inputNames.size(), static_cast<size_t>(3));
        QCOMPARE(m.outputNames.size(), static_cast<size_t>(1));
        QCOMPARE(m.tokenizerType, std::string("bert_wordpiece"));
        QCOMPARE(m.sha256, std::string("ab12"));
        QCOMPARE(m.modelFile, std::string("model.onnx"));
    }

    void loadRejectsNotJson() {
        ModelManifest m;
        std::string err;
        QVERIFY(!loadModelManifest("this is not json", m, err));
        QVERIFY(!err.empty());
    }

    void loadRejectsMissingFields() {
        // 缺 id
        {
            ModelManifest m;
            std::string err;
            const std::string j = R"({"version":"1","runtime":"onnx","format":"onnx","opset":1,"max_tokens":1,"input_names":["a"],"output_names":["b"],"tokenizer_type":"t","sha256":"s"})";
            QVERIFY(!loadModelManifest(j, m, err));
            QVERIFY(err.find("id") != std::string::npos);
        }
        // opset 非法
        {
            ModelManifest m;
            std::string err;
            const std::string j = R"({"id":"a","version":"1","runtime":"onnx","format":"onnx","opset":0,"max_tokens":1,"input_names":["a"],"output_names":["b"],"tokenizer_type":"t","sha256":"s"})";
            QVERIFY(!loadModelManifest(j, m, err));
        }
        // 缺 sha256
        {
            ModelManifest m;
            std::string err;
            const std::string j = R"({"id":"a","version":"1","runtime":"onnx","format":"onnx","opset":1,"max_tokens":1,"input_names":["a"],"output_names":["b"],"tokenizer_type":"t"})";
            QVERIFY(!loadModelManifest(j, m, err));
            QVERIFY(err.find("sha256") != std::string::npos);
        }
    }

    // ---------- validateModelPack ----------
    void validateGoodPack() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const std::string sha =
            writeModelFile(tmp.path(), "model.onnx", "fake-onnx-bytes");
        ModelManifest m;
        std::string err;
        QVERIFY(loadModelManifest(manifestWithSha(sha), m, err));
        const auto v = validateModelPack(tmp.path().toStdString(), m, /*onnx*/true);
        QVERIFY2(v.ok, qPrintable(QString::fromStdString(v.primaryReason())));
    }

    void validateBadHash() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        writeModelFile(tmp.path(), "model.onnx", "real-bytes");
        ModelManifest m;
        std::string err;
        QVERIFY(loadModelManifest(manifestWithSha("deadbeef"), m, err));
        const auto v = validateModelPack(tmp.path().toStdString(), m, /*onnx*/true);
        QVERIFY(!v.ok);
        QVERIFY(v.primaryReason().find("SHA256") != std::string::npos);
    }

    void validatesBinaryWeightsAndVocabulary() {
        QTemporaryDir tmp;
        const std::string bytes("\x00\xff\xfe\x80\xc0\x00", 6);
        const auto sha = writeModelFile(tmp.path(), "model.onnx", bytes);
        ModelManifest m;
        std::string error;
        QVERIFY(loadModelManifest(manifestWithSha(sha), m, error));
        QVERIFY(validateModelPack(tmp.path().toStdString(), m, true).ok);
        m.vocabSha256 = writeModelFile(tmp.path(), "vocab.txt", "在\n再\n");
        QVERIFY(validateModelPack(tmp.path().toStdString(), m, true).ok);
        writeModelFile(tmp.path(), "vocab.txt", "再\n在\n");
        QVERIFY(!validateModelPack(tmp.path().toStdString(), m, true).ok);
    }

    void validateMissingFile() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        // 不写模型文件
        ModelManifest m;
        std::string err;
        QVERIFY(loadModelManifest(manifestWithSha("x"), m, err));
        const auto v = validateModelPack(tmp.path().toStdString(), m, /*onnx*/true);
        QVERIFY(!v.ok);
        QVERIFY(v.primaryReason().find("不存在") != std::string::npos);
    }

    void validateIncompatibleRuntime() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const std::string sha =
            writeModelFile(tmp.path(), "model.onnx", "bytes");
        ModelManifest m;
        std::string err;
        std::string j = manifestWithSha(sha);
        // 把 runtime 改成不支持的值
        const size_t p = j.find("\"runtime\": \"onnx\"");
        QVERIFY(p != std::string::npos);
        j.replace(p, std::string("\"runtime\": \"onnx\"").size(),
                  std::string("\"runtime\": \"tensorflow\""));
        QVERIFY(loadModelManifest(j, m, err));
        const auto v = validateModelPack(tmp.path().toStdString(), m, /*onnx*/true);
        QVERIFY(!v.ok);
        QVERIFY(v.primaryReason().find("runtime") != std::string::npos);
    }

    void validateOnnxNotCompiled() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const std::string sha =
            writeModelFile(tmp.path(), "model.onnx", "bytes");
        ModelManifest m;
        std::string err;
        QVERIFY(loadModelManifest(manifestWithSha(sha), m, err));
        // 即便清单+文件完全合法，ONNX Runtime 未编译也不可用
        const auto v = validateModelPack(tmp.path().toStdString(), m, /*onnx*/false);
        QVERIFY(!v.ok);
        bool found = false;
        for (const auto& p : v.problems)
            if (p.find("ONNX Runtime") != std::string::npos) found = true;
        QVERIFY(found);
    }

    // ---------- OnnxCscBackend ----------
    void backendEmptyDirUnavailable() {
        OnnxCscBackend b("");
        QCOMPARE(b.backendName(), std::string("onnx"));
        QVERIFY(!b.available());
        QVERIFY(!b.unavailableReason().empty());
        QVERIFY(b.suggest(TextBlock{}).empty());  // 绝不伪造结果
    }

    void backendMissingManifest() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        OnnxCscBackend b(tmp.path().toStdString());
        QVERIFY(!b.available());
        QVERIFY(b.unavailableReason().find("manifest.json") != std::string::npos);
    }

    void backendBadManifest() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QFile f(QDir(tmp.path()).filePath("manifest.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not json at all");
        f.close();
        OnnxCscBackend b(tmp.path().toStdString());
        QVERIFY(!b.available());
        QVERIFY(b.unavailableReason().find("manifest 校验失败") != std::string::npos);
    }

    void backendValidPackButOnnxOff() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const std::string sha =
            writeModelFile(tmp.path(), "model.onnx", "bytes");
        QFile f(QDir(tmp.path()).filePath("manifest.json"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(manifestWithSha(sha).c_str());
        f.close();
        // 当前构建 PROOF_WITH_ONNX=OFF → 即便清单/文件/哈希全部合法也不可用
        OnnxCscBackend b(tmp.path().toStdString());
        QVERIFY(b.manifest().id == "csc-small");
        QVERIFY(!b.available());
        if (!OnnxCscBackend::isOnnxCompiledIn())
            QVERIFY(b.validation().primaryReason().find("ONNX Runtime") != std::string::npos);
        else
            QVERIFY(b.unavailableReason().find("vocab.txt") != std::string::npos);
        QVERIFY(b.suggest(TextBlock{}).empty());
    }

    // ---------- makeCscBackend 工厂 ----------
    void factoryEmptyIsNull() {
        auto b = makeCscBackend("");
        QCOMPARE(b->backendName(), std::string("null"));
        QVERIFY(!b->available());
        QVERIFY(b->suggest(TextBlock{}).empty());
    }

    void factoryNonEmptyIsOnnx() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto b = makeCscBackend(tmp.path().toStdString());
        QCOMPARE(b->backendName(), std::string("onnx"));
        QVERIFY(!b->available());  // 无 manifest → 回退
    }

    void extensionSlotContractAndConfigRoundTrip() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        // 1) 未配置时返回清晰提示且不可用
        const auto emptySt = inspectExtensionSlotPack("onnx_electra", "");
        QVERIFY(!emptySt.configured);
        QVERIFY(!emptySt.manifestValid);
        QVERIFY(!emptySt.runtimeLinked);

        // 2) 构造合法 KenLM 扩展槽位包，验证 manifest + SHA-256 预检通过但诚实保持 available()==false
        const QString klmDir = tmp.path() + "/kenlm-pack";
        QVERIFY(QDir().mkpath(klmDir));
        const std::string klmSha = writeModelFile(klmDir, "lm.klm", "fake-quantized-klm-bytes");
        const QString klmManifest = QString::fromUtf8(
            R"({"id":"official-char-4gram","version":"0.2.0","runtime":"kenlm","format":"klm","model_file":"lm.klm","sha256":"%1"})")
            .arg(QString::fromStdString(klmSha));
        writeModelFile(klmDir, "manifest.json", klmManifest.toStdString());

        KenlmNgramBackend klmBackend(klmDir.toStdString(), "ppl_margin=3.5");
        QVERIFY(klmBackend.slotStatus().configured);
        QVERIFY2(klmBackend.slotStatus().manifestValid, klmBackend.unavailableReason().c_str());
        QVERIFY(!klmBackend.available());
        QCOMPARE(klmBackend.modelId(), std::string("official-char-4gram"));
        QCOMPARE(klmBackend.modelVersion(), std::string("0.2.0"));
        QVERIFY(klmBackend.suggest(TextBlock{"p1", "测试文本", "body"}).empty());

        // 篡改哈希应被检出
        writeModelFile(klmDir, "lm.klm", "tampered-bytes");
        const auto badSt = inspectExtensionSlotPack("kenlm_ngram", klmDir.toStdString());
        QVERIFY(!badSt.manifestValid);
        QVERIFY(badSt.summary.find("SHA-256") != std::string::npos);

        // 3) ModelRuntimeConfig v2 持久化与伴随上下文目录指纹联动
        const QString ctxDir = tmp.path() + "/ctx-pack";
        QVERIFY(QDir().mkpath(ctxDir));
        writeModelFile(ctxDir, "vocab.txt", "[PAD]\n[UNK]\n[CLS]\n[SEP]\n[MASK]\n在\n");

        ModelRuntimeConfig cfg = ModelRuntimeConfig::defaults();
        cfg.enabled = true;
        cfg.threads = 4;
        cfg.minConfidence = 0.88;
        cfg.suspectOnly = true;
        cfg.contextReviewEnabled = true;
        cfg.contextPackDir = ctxDir.toStdString();
        cfg.extensionSlots[1].enabled = true;
        cfg.extensionSlots[1].packDir = klmDir.toStdString();
        cfg.extensionSlots[1].extraParam = "ppl_margin=3.5";

        const std::string fpBefore = modelResourceFingerprint(cfg);
        writeModelFile(ctxDir, "vocab.txt", "[PAD]\n[UNK]\n[CLS]\n[SEP]\n[MASK]\n在\n再\n");
        const std::string fpAfter = modelResourceFingerprint(cfg);
        QVERIFY(fpBefore != fpAfter);

        const QString cfgPath = tmp.path() + "/model-config-v2.json";
        std::string saveErr;
        QVERIFY2(cfg.saveToFile(cfgPath.toStdString(), &saveErr), saveErr.c_str());
        const ModelRuntimeConfig loaded = ModelRuntimeConfig::loadFromFile(cfgPath.toStdString());
        QCOMPARE(loaded.threads, 4);
        QCOMPARE(loaded.suspectOnly, true);
        QCOMPARE(loaded.contextPackDir, ctxDir.toStdString());
        QCOMPARE(loaded.extensionSlots[1].enabled, true);
        QCOMPARE(loaded.extensionSlots[1].packDir, klmDir.toStdString());
        QCOMPARE(loaded.extensionSlots[1].extraParam, std::string("ppl_margin=3.5"));
    }

    void gradedConfusionTwoCharCoalescingAndContextCascade() {
        // 1) 分级音形混淆集：内置同音/高频近音对为 Core，外部统计对为 Extended 且不降级 Core
        inference::ConfusionSet conf;
        QCOMPARE(conf.tierOf(U'布', U'部'), inference::ConfusionTier::Core);
        QCOMPARE(conf.tierOf(U'仗', U'丈'), inference::ConfusionTier::Core);
        conf.addDirectedPair(U'布', U'部', inference::ConfusionTier::Extended);
        QCOMPARE(conf.tierOf(U'布', U'部'), inference::ConfusionTier::Core);
        conf.addDirectedPair(U'甲', U'乙', inference::ConfusionTier::Extended);
        QCOMPARE(conf.tierOf(U'甲', U'乙'), inference::ConfusionTier::Extended);

        // 2) 双字联动聚合解码：相邻两字连词（如“报歉→抱歉”）被合并为单条 2 字替换建议
        inference::WordPieceTokenizer tok;
        QVERIFY(tok.loadVocabText("[PAD]\n[UNK]\n[CLS]\n[SEP]\n[MASK]\n很\n报\n歉\n抱\n欠\n。\n"));
        conf.addDirectedPair(U'报', U'抱', inference::ConfusionTier::Core);
        conf.addDirectedPair(U'欠', U'歉', inference::ConfusionTier::Core);

        const auto enc = tok.encode("很报欠。", 0, 16);
        const size_t seqLen = enc.inputIds.size();
        const size_t vocabSize = tok.vocabSize();
        std::vector<float> logits(seqLen * vocabSize, -8.0f);
        auto setTop = [&](size_t pos, const std::string& tokStr, float hi, const std::string& origStr, float lo) {
            logits[pos * vocabSize + static_cast<size_t>(tok.tokenToId(origStr))] = lo;
            logits[pos * vocabSize + static_cast<size_t>(tok.tokenToId(tokStr))] = hi;
        };
        // pos 1 = "很" 保持不变；pos 2 = "报"->抱；pos 3 = "欠"->歉；pos 4 = "。" 保持不变
        logits[1 * vocabSize + static_cast<size_t>(tok.tokenToId("很"))] = 7.0f;
        setTop(2, "抱", 4.5f, "报", 1.8f);  // 单字置信 ~0.92，但 origProb ~0.06
        setTop(3, "歉", 4.6f, "欠", 1.7f);
        logits[4 * vocabSize + static_cast<size_t>(tok.tokenToId("。"))] = 7.0f;

        inference::CscDecodeConfig dcfg;
        dcfg.minConfidence = 0.85;
        dcfg.allowContextRescue = true;
        const auto decoded = inference::decodeCscWindowLogits(
            enc, logits.data(), seqLen, vocabSize, tok, conf, dcfg, "b1", "test-csc", "0.8.1");
        QCOMPARE(decoded.size(), static_cast<size_t>(1));
        QCOMPARE(decoded[0].original, std::string("报欠"));
        QCOMPARE(decoded[0].suggestion, std::string("抱歉"));
        QVERIFY(decoded[0].evidence.find("local-csc-pair") != std::string::npos);

        // 3) 双阶段 Context-MLM 双向复核：拒绝负增益误报，放行正增益救援项
        class MockContextBackend final : public ICscBackend {
        public:
            std::string backendName() const override { return "mock"; }
            bool available() const override { return true; }
            std::string unavailableReason() const override { return {}; }
            std::string modelId() const override { return "mock-context-mlm"; }
            std::string modelVersion() const override { return "1.0"; }
            std::vector<Issue> suggest(const TextBlock&) const override { return {}; }
            std::optional<double> replacementLogRatio(const TextBlock&, const Issue& iss) const override {
                if (iss.suggestion == "误改") return -2.5;
                if (iss.suggestion == "部署") return 2.8;
                return 0.0;
            }
        } mockCtx;

        TextBlock blk{"b1", "认真做好工作布署。", "body"};
        Issue falsePos;
        falsePos.id = "fp";
        falsePos.original = "工作";
        falsePos.suggestion = "误改";
        falsePos.evidence = "detector=local-csc; tier=core; csc_prob=0.870";

        Issue rescued;
        rescued.id = "tp";
        rescued.original = "布署";
        rescued.suggestion = "部署";
        rescued.evidence = "detector=local-csc; tier=core; csc_prob=0.720; needs_mlm_confirm=1";

        const auto verified = inference::verifyCscCandidatesWithContext(
            {falsePos, rescued}, blk, &mockCtx, "balanced");
        QCOMPARE(verified.size(), static_cast<size_t>(1));
        QCOMPARE(verified[0].id, std::string("tp"));
        QVERIFY(verified[0].evidence.find("context_mlm=mock-context-mlm") != std::string::npos);
    }
};

QTEST_MAIN(TestModel)
#include "test_model.moc"
