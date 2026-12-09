// OnnxCscBackend 真实 CPU 推理实现（v0.6.0）。
// 完全离线：本地加载 manifest.json + model.onnx + vocab.txt，执行分窗 WordPiece 编码、
// ONNX Runtime CPU Session 推理及音形混淆集约束解码。
#include "inference/onnxBackend.h"
#include "inference/sentenceWindow.h"
#include "common/unicode.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

#if defined(PROOF_WITH_ONNX)
#include <onnxruntime_cxx_api.h>
#endif

namespace proofreader {

struct OnnxCscBackend::OrtHolder {
#if defined(PROOF_WITH_ONNX)
    std::unique_ptr<Ort::Session> session;
    std::vector<std::string> inputNames;
    std::vector<std::string> outputNames;
#endif
};

namespace {
#if defined(PROOF_WITH_ONNX)
Ort::Env& sharedOrtEnv() {
    static Ort::Env kEnv(ORT_LOGGING_LEVEL_ERROR, "proofreader-csc");
    return kEnv;
}
#endif
}  // namespace

OnnxCscBackend::~OnnxCscBackend() = default;

bool OnnxCscBackend::isOnnxCompiledIn() {
#if defined(PROOF_WITH_ONNX)
    return true;
#else
    return false;
#endif
}

bool OnnxCscBackend::onnxRuntimeCompiled() const {
    return isOnnxCompiledIn();
}

OnnxCscBackend::OnnxCscBackend(const std::string& modelPackDir,
                               const OnnxRuntimeOptions& opts)
    : ort_(std::make_unique<OrtHolder>()), opts_(opts) {
    init(modelPackDir);
}

void OnnxCscBackend::init(const std::string& modelPackDir) {
    if (modelPackDir.empty()) {
        available_ = false;
        unavailableReason_ =
            "未配置模型包目录（可通过“模型配置…”或 PROOF_MODEL_PACK_DIR 指定）";
        return;
    }

    const QDir dir(QString::fromStdString(modelPackDir));
    const QString manifestPath = dir.filePath(QStringLiteral("manifest.json"));
    if (!QFileInfo::exists(manifestPath)) {
        available_ = false;
        unavailableReason_ = "模型包缺少 manifest.json：" + modelPackDir;
        return;
    }
    QFile f(manifestPath);
    if (!f.open(QIODevice::ReadOnly)) {
        available_ = false;
        unavailableReason_ = "manifest.json 不可读：" + modelPackDir;
        return;
    }
    const std::string json = f.readAll().toStdString();

    std::string parseErr;
    if (!loadModelManifest(json, manifest_, parseErr)) {
        available_ = false;
        unavailableReason_ = "manifest 校验失败：" + parseErr;
        return;
    }

    validation_ = validateModelPack(modelPackDir, manifest_, onnxRuntimeCompiled());
    if (!validation_.ok) {
        available_ = false;
        std::ostringstream oss;
        for (size_t i = 0; i < validation_.problems.size(); ++i) {
            if (i) oss << "；";
            oss << validation_.problems[i];
        }
        unavailableReason_ = oss.str();
        return;
    }
    if (manifest_.maxTokens < 4) {
        unavailableReason_ = "BERT WordPiece 模型 max_tokens 需至少为 4（含 CLS/SEP）";
        return;
    }

#if defined(PROOF_WITH_ONNX)
    // 1) 加载 WordPiece 词表 vocab.txt
    const QString vocabPath = dir.filePath(QStringLiteral("vocab.txt"));
    std::string vocabErr;
    if (!QFileInfo::exists(vocabPath) ||
        !tokenizer_.loadVocabFile(vocabPath.toStdString(), &vocabErr)) {
        available_ = false;
        unavailableReason_ = vocabErr.empty()
            ? ("模型包缺少词表文件 vocab.txt：" + modelPackDir)
            : vocabErr;
        return;
    }

    // 2) 加载可选混淆集扩展文件（confusion_set.json 或 confusion_set.txt）
    const QString confJson = dir.filePath(QStringLiteral("confusion_set.json"));
    const QString confTxt = dir.filePath(QStringLiteral("confusion_set.txt"));
    if (QFileInfo::exists(confJson)) {
        confusion_.loadExtraFile(confJson.toStdString());
    }
    if (QFileInfo::exists(confTxt)) {
        confusion_.loadExtraFile(confTxt.toStdString());
    }

    // 3) 初始化 ONNX Runtime CPU Session
    try {
        Ort::SessionOptions sopts;
        const int threads = std::clamp(opts_.threads, 1, 16);
        sopts.SetIntraOpNumThreads(threads);
        sopts.SetInterOpNumThreads(1);
        sopts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
        sopts.AddConfigEntry("session.intra_op.allow_spinning", "0");
        sopts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);

        const std::string modelPath =
            dir.filePath(QString::fromStdString(manifest_.modelFile)).toStdString();
        ort_->session = std::make_unique<Ort::Session>(sharedOrtEnv(), modelPath.c_str(), sopts);

        Ort::AllocatorWithDefaultOptions alloc;
        const size_t nIn = ort_->session->GetInputCount();
        for (size_t i = 0; i < nIn; ++i) {
            auto name = ort_->session->GetInputNameAllocated(i, alloc);
            ort_->inputNames.emplace_back(name.get());
            const std::string input = name.get();
            if ((input != "input_ids" && input != "attention_mask" && input != "token_type_ids") ||
                ort_->session->GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64) {
                unavailableReason_ = "模型输入需为 INT64 input_ids / attention_mask / token_type_ids：" + input;
                return;
            }
        }
        const size_t nOut = ort_->session->GetOutputCount();
        for (size_t i = 0; i < nOut; ++i) {
            auto name = ort_->session->GetOutputNameAllocated(i, alloc);
            ort_->outputNames.emplace_back(name.get());
        }
        if (ort_->inputNames.empty() || ort_->outputNames.empty()) {
            available_ = false;
            unavailableReason_ = "ONNX 模型输入或输出张量为空";
            ort_->session.reset();
            return;
        }
        if (std::find(ort_->inputNames.begin(), ort_->inputNames.end(), "input_ids") == ort_->inputNames.end()) {
            unavailableReason_ = "模型缺少 input_ids 输入";
            return;
        }
        const auto wanted = std::find(ort_->outputNames.begin(), ort_->outputNames.end(), manifest_.outputNames.front());
        if (wanted == ort_->outputNames.end()) {
            unavailableReason_ = "模型输出与 manifest.output_names 不一致";
            return;
        }
        std::iter_swap(ort_->outputNames.begin(), wanted);
        available_ = true;
        unavailableReason_.clear();
    } catch (const Ort::Exception& ex) {
        available_ = false;
        unavailableReason_ = std::string("ONNX Runtime 加载模型失败：") + ex.what();
        ort_->session.reset();
    } catch (const std::exception& ex) {
        available_ = false;
        unavailableReason_ = std::string("模型初始化异常：") + ex.what();
        ort_->session.reset();
    }
#else
    available_ = false;
    unavailableReason_ = "ONNX Runtime 未编译（-DPROOF_WITH_ONNX=OFF）";
#endif
}

bool OnnxCscBackend::runForward(const std::vector<int64_t>& inputIds,
                                const std::vector<int64_t>& attentionMask,
                                const std::vector<int64_t>& tokenTypeIds,
                                std::vector<float>& logitsOut,
                                size_t& seqLenOut,
                                size_t& vocabSizeOut) const {
#if defined(PROOF_WITH_ONNX)
    if (!available_ || !ort_ || !ort_->session || inputIds.empty()) return false;
    try {
        const int64_t dims[2] = {1, static_cast<int64_t>(inputIds.size())};
        Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

        std::vector<const char*> inNames;
        std::vector<Ort::Value> inTensors;
        inNames.reserve(ort_->inputNames.size());
        inTensors.reserve(ort_->inputNames.size());

        for (const auto& name : ort_->inputNames) {
            const std::vector<int64_t>* src = &inputIds;
            if (name.find("mask") != std::string::npos) {
                src = &attentionMask;
            } else if (name.find("type") != std::string::npos || name.find("segment") != std::string::npos) {
                src = &tokenTypeIds;
            }
            inNames.push_back(name.c_str());
            inTensors.push_back(Ort::Value::CreateTensor<int64_t>(
                memInfo,
                const_cast<int64_t*>(src->data()),
                src->size(),
                dims,
                2));
        }

        const char* outNames[1] = {ort_->outputNames.front().c_str()};
        auto outputs = ort_->session->Run(
            Ort::RunOptions{nullptr},
            inNames.data(),
            inTensors.data(),
            inTensors.size(),
            outNames,
            1);
        if (outputs.empty() || !outputs.front().IsTensor()) {
            runtimeError_ = "模型未返回 logits 张量"; return false;
        }

        const auto info = outputs.front().GetTensorTypeAndShapeInfo();
        const auto shape = info.GetShape();
        if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || shape.size() != 3 ||
            shape[0] != 1 || shape[1] != static_cast<int64_t>(inputIds.size()) ||
            shape[2] != static_cast<int64_t>(tokenizer_.vocabSize())) {
            runtimeError_ = "logits 需为 FLOAT [1, token数, vocab.txt词数]，模型与分词器不匹配";
            return false;
        }
        seqLenOut = static_cast<size_t>(shape[1]);
        vocabSizeOut = static_cast<size_t>(shape[2]);
        const size_t total = seqLenOut * vocabSizeOut;
        const float* ptr = outputs.front().GetTensorData<float>();
        logitsOut.assign(ptr, ptr + total);
        return true;
    } catch (const std::exception& ex) {
        runtimeError_ = std::string("ONNX 推理失败：") + ex.what();
        return false;
    }
#else
    (void)inputIds;
    (void)attentionMask;
    (void)tokenTypeIds;
    (void)logitsOut;
    (void)seqLenOut;
    (void)vocabSizeOut;
    return false;
#endif
}

std::optional<double> OnnxCscBackend::replacementLogRatio(const TextBlock& block, const Issue& issue) const {
    const auto length = unicode::countCodePoints(issue.original);
    const auto candidateLength = unicode::countCodePoints(issue.suggestion);
    const auto maxLength = std::max(length, candidateLength);
    if (!available() || issue.fixKind == FixKind::ReviewOnly || !length || maxLength + 2 > static_cast<uint32_t>(manifest_.maxTokens)) return std::nullopt;
    const unicode::TextIndex text(block.textUtf8), candidate(issue.suggestion);
    const auto margin = std::min<uint32_t>(64, (manifest_.maxTokens - maxLength - 2) / 2);
    const auto left = issue.anchor.span.startCp > margin ? issue.anchor.span.startCp - margin : 0;
    const auto right = std::min(text.size(), issue.anchor.span.endCp + margin);
    if (length != candidateLength) {
        const auto original = text.slice(left, right);
        const auto start = issue.anchor.span.startCp - left, end = issue.anchor.span.endCp - left;
        const unicode::TextIndex local(original);
        std::vector<uint32_t> probes;
        for (uint32_t pos = start; pos > 0; --pos)
            if (tokenizer_.isSingleHanTokenId(tokenizer_.tokenToId(local.slice(pos - 1, pos)))) { probes.push_back(pos - 1); break; }
        for (uint32_t pos = end; pos < local.size(); ++pos)
            if (tokenizer_.isSingleHanTokenId(tokenizer_.tokenToId(local.slice(pos, pos + 1)))) { probes.push_back(pos); break; }
        if (probes.empty()) return std::nullopt;
        const auto changed = local.slice(0, start) + issue.suggestion + local.slice(end, local.size());
        auto scoreBoundary = [&](const std::string& sentence, bool edited) -> std::optional<double> {
            auto encoded = tokenizer_.encode(sentence, 0, manifest_.maxTokens, true);
            std::vector<size_t> positions;
            for (const auto probe : probes) {
                const auto position = edited && probe >= end ? probe - length + candidateLength : probe;
                for (size_t i = 0; i < encoded.tokens.size(); ++i)
                    if (encoded.tokens[i].startCp == position && encoded.tokens[i].isSingleHan) { positions.push_back(i); break; }
            }
            if (positions.size() != probes.size()) return std::nullopt;
            auto masked = encoded.inputIds;
            for (const auto pos : positions) masked[pos] = tokenizer_.maskId();
            std::vector<float> logits; size_t sequence = 0, vocabulary = 0;
            if (!runForward(masked, encoded.attentionMask, encoded.tokenTypeIds, logits, sequence, vocabulary)) return std::nullopt;
            double total = 0;
            for (const auto pos : positions) {
                const auto* row = logits.data() + pos * vocabulary;
                const auto maximum = *std::max_element(row, row + vocabulary);
                double denominator = 0;
                for (size_t i = 0; i < vocabulary; ++i) denominator += std::exp(static_cast<double>(row[i] - maximum));
                total += row[encoded.inputIds[pos]] - maximum - std::log(denominator);
            }
            return total / positions.size();
        };
        // Both variants predict the same unchanged boundary characters, keeping
        // the comparison meaningful even when the proposed edit changes length.
        const auto before = scoreBoundary(original, false), after = scoreBoundary(changed, true);
        if (!before || !after) return std::nullopt;
        return *after - *before;
    }
    auto encoded = tokenizer_.encode(text.slice(left, right), left, manifest_.maxTokens, true);
    std::vector<size_t> positions;
    std::vector<int64_t> replacements;
    for (size_t pos = 0; pos < encoded.tokens.size(); ++pos) {
        const auto& token = encoded.tokens[pos];
        if (token.startCp < issue.anchor.span.startCp || token.endCp > issue.anchor.span.endCp || !token.isSingleHan) continue;
        const auto offset = token.startCp - issue.anchor.span.startCp;
        if (offset >= length) continue;
        const auto id = tokenizer_.tokenToId(candidate.slice(offset, offset + 1));
        if (!tokenizer_.isSingleHanTokenId(id)) return std::nullopt;
        positions.push_back(pos); replacements.push_back(id);
    }
    if (positions.size() != length) return std::nullopt;
    auto maskedIds = encoded.inputIds;
    for (const auto pos : positions) maskedIds[pos] = tokenizer_.maskId();
    std::vector<float> logits;
    size_t sequence = 0, vocabulary = 0;
    if (!runForward(maskedIds, encoded.attentionMask, encoded.tokenTypeIds, logits, sequence, vocabulary)) return std::nullopt;
    double difference = 0;
    for (size_t i = 0; i < positions.size(); ++i) {
        const auto pos = positions[i];
        difference += logits[pos * vocabulary + replacements[i]] - logits[pos * vocabulary + encoded.inputIds[pos]];
    }
    return difference / positions.size();
}

std::vector<Issue> OnnxCscBackend::suggest(const TextBlock& block) const {
    if (!available() || block.textUtf8.empty()) return {};
    if (block.role == "header" || block.role == "footer" || block.role == "footnote") {
        return {};
    }

    const int maxWinCp = std::min(manifest_.maxTokens - 2, 160);
    const auto windows = inference::windowSentences(
        block.textUtf8, static_cast<uint32_t>(maxWinCp), 12u);

    inference::CscDecodeConfig decCfg;
    decCfg.minConfidence = opts_.minConfidence;
    decCfg.requireConfusionSet = opts_.requireConfusionSet;
    decCfg.allowContextRescue = opts_.allowContextRescue;
    decCfg.accuracyProfile = opts_.accuracyProfile;

    const bool useMlmVerify =
        (opts_.inferenceStrategy == "mlm_mask_verify") ||
        (opts_.inferenceStrategy == "auto" && manifest_.normalization == "mlm_mask_verify");

    std::map<uint32_t, Issue> byStartCp;
    for (const auto& win : windows) {
        const auto enc = tokenizer_.encode(win.text, win.startCp, manifest_.maxTokens, true);
        if (enc.tokens.size() <= 2) continue;
        if (std::none_of(enc.tokens.begin(), enc.tokens.end(), [](const auto& token) { return token.isSingleHan; })) continue;

        std::vector<float> logits;
        size_t seqLen = 0, vocabSize = 0;
        if (!runForward(enc.inputIds, enc.attentionMask, enc.tokenTypeIds,
                        logits, seqLen, vocabSize)) {
            return {};
        }

        // 1) 单遍直出解码（适用于经过 CSC 微调/蒸馏的 rbt3、albert-tiny 或 macbert4csc）
        auto directHits = inference::decodeCscWindowLogits(
            enc, logits.data(), seqLen, vocabSize,
            tokenizer_, confusion_, decCfg,
            block.id, manifest_.id, manifest_.version);
        for (auto& iss : directHits) {
            byStartCp.try_emplace(iss.anchor.span.startCp, std::move(iss));
        }

        // 2) 若模型为纯 MLM（mlm_mask_verify），对窗口内原字概率最低的至多 3 个疑点做 [MASK] 复核
        if (useMlmVerify && seqLen >= enc.tokens.size()) {
            struct SuspectPos {
                size_t pos = 0;
                double origProb = 1.0;
            };
            std::vector<SuspectPos> suspects;
            for (size_t pos = 1; pos + 1 < enc.tokens.size(); ++pos) {
                const auto& tok = enc.tokens[pos];
                if (!tok.isSingleHan || byStartCp.count(tok.startCp)) continue;
                if (tok.id < 0 || static_cast<size_t>(tok.id) >= vocabSize) continue;
                const float* row = logits.data() + pos * vocabSize;
                float maxL = row[0];
                for (size_t v = 1; v < vocabSize; ++v) {
                    if (row[v] > maxL) maxL = row[v];
                }
                double sumE = 0.0;
                for (size_t v = 0; v < vocabSize; ++v) {
                    sumE += std::exp(static_cast<double>(row[v] - maxL));
                }
                const double pOrig = (sumE > 0.0)
                    ? (std::exp(static_cast<double>(row[tok.id] - maxL)) / sumE)
                    : 1.0;
                if (pOrig < 0.04) {
                    suspects.push_back({pos, pOrig});
                }
            }
            std::sort(suspects.begin(), suspects.end(),
                      [](const SuspectPos& a, const SuspectPos& b) { return a.origProb < b.origProb; });
            if (suspects.size() > 3) suspects.resize(3);

            for (const auto& sp : suspects) {
                auto maskedIds = enc.inputIds;
                maskedIds[sp.pos] = tokenizer_.maskId();
                std::vector<float> mLogits;
                size_t mSeq = 0, mVocab = 0;
                if (!runForward(maskedIds, enc.attentionMask, enc.tokenTypeIds,
                                mLogits, mSeq, mVocab) || sp.pos >= mSeq) {
                    return {};
                }
                const auto& tok = enc.tokens[sp.pos];
                const uint32_t origCp = unicode::codePointAt(tok.surface, 0);
                const float* row = mLogits.data() + sp.pos * mVocab;
                float maxL = row[0];
                for (size_t v = 1; v < mVocab; ++v) {
                    if (row[v] > maxL) maxL = row[v];
                }
                double sumE = 0.0;
                int64_t bestConfId = -1;
                float bestConfL = -1e30f;
                for (size_t v = 0; v < mVocab; ++v) {
                    sumE += std::exp(static_cast<double>(row[v] - maxL));
                    if (static_cast<int64_t>(v) != tok.id &&
                        tokenizer_.isSingleHanTokenId(static_cast<int64_t>(v)) &&
                        row[v] > bestConfL) {
                        const std::string cs = tokenizer_.idToToken(static_cast<int64_t>(v));
                        if (!opts_.requireConfusionSet || confusion_.areConfusable(origCp, unicode::codePointAt(cs, 0))) {
                            bestConfL = row[v];
                            bestConfId = static_cast<int64_t>(v);
                        }
                    }
                }
                if (sumE <= 0.0 || bestConfId < 0) continue;
                const double pMaskOrig = std::exp(static_cast<double>(row[tok.id] - maxL)) / sumE;
                const double pMaskCand = std::exp(static_cast<double>(bestConfL - maxL)) / sumE;
                if (pMaskCand >= std::max(opts_.minConfidence, 0.88) && pMaskOrig < 0.008 &&
                    pMaskCand / std::max(pMaskOrig, 1e-9) >= 120.0) {
                    const std::string sug = tokenizer_.idToToken(bestConfId);
                    Issue iss;
                    iss.category = "typo";
                    iss.severity = (pMaskCand >= 0.95) ? "error" : "warning";
                    iss.fixKind = FixKind::Replace;
                    iss.anchor.blockId = block.id;
                    iss.anchor.span = {tok.startCp, tok.endCp};
                    iss.original = tok.surface;
                    iss.suggestion = sug;
                    char buf[192];
                    std::snprintf(buf, sizeof(buf),
                                  "轻量模型掩码复核检出疑似别字“%s”→“%s”（上下文置信度 %.1f%%）",
                                  tok.surface.c_str(), sug.c_str(), pMaskCand * 100.0);
                    iss.explanation = buf;
                    iss.sourceKind = "model";
                    iss.sourceId = manifest_.id;
                    iss.sourceVersion = manifest_.version;
                    iss.evidence = "local-mlm-verify (" + manifest_.id + ")";
                    iss.safeToOfferApply = false;
                    iss.id = iss.sourceId + "#" + block.id + "#" + std::to_string(tok.startCp);
                    byStartCp.try_emplace(tok.startCp, std::move(iss));
                }
            }
        }
    }

    std::vector<Issue> out;
    out.reserve(byStartCp.size());
    for (auto& kv : byStartCp) out.push_back(std::move(kv.second));
    return out;
}

}  // namespace proofreader
