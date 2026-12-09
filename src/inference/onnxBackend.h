#pragma once
// OnnxCscBackend（v0.6.0 真实 CPU ONNX Runtime 推理实现）：
//   - 支持 RBT3、ALBERT Tiny 与 MacBERT4CSC 模型包；体积和性能以实际权重为准
//   - 内置纯 C++ WordPiece 分词器 + 公文音形混淆集防误报解码器 + 句子分窗去重
//   - 同时支持 direct_csc（单遍直出纠错）与 mlm_mask_verify（低概率疑点掩码验证）双模式
//   - 完全离线；未编译 ORT 或模型校验失败时诚实返回原因并自动回退规则引擎。
#include "proofreader/api/types.h"
#include "inference/cscDecoder.h"
#include "inference/modelConfig.h"
#include "inference/modelManifest.h"
#include "inference/wordpieceTokenizer.h"

#include <memory>
#include <string>
#include <vector>

namespace proofreader {

struct OnnxRuntimeOptions {
    int threads = 2;
    double minConfidence = 0.85;
    bool requireConfusionSet = true;
    bool allowContextRescue = false;
    std::string inferenceStrategy = "auto";   // "auto" | "direct_csc" | "mlm_mask_verify"
    std::string accuracyProfile = "balanced"; // "precision_guard" | "balanced" | "recall_explore"
};

class OnnxCscBackend final : public ICscBackend {
public:
    explicit OnnxCscBackend(const std::string& modelPackDir,
                            const OnnxRuntimeOptions& opts = OnnxRuntimeOptions{});
    ~OnnxCscBackend() override;

    std::string backendName() const override { return "onnx"; }
    std::string modelId() const override { return manifest_.id.empty() ? "onnx" : manifest_.id; }
    std::string modelVersion() const override { return manifest_.version; }
    bool available() const override { return available_ && runtimeError_.empty(); }
    std::string unavailableReason() const override { return runtimeError_.empty() ? unavailableReason_ : runtimeError_; }

    std::vector<Issue> suggest(const TextBlock& block) const override;
    std::optional<double> replacementLogRatio(const TextBlock& block, const Issue& issue) const override;

    const ModelManifest& manifest() const { return manifest_; }
    const ManifestValidation& validation() const { return validation_; }
    static bool isOnnxCompiledIn();

private:
    void init(const std::string& modelPackDir);
    bool onnxRuntimeCompiled() const;
    bool runForward(const std::vector<int64_t>& inputIds,
                    const std::vector<int64_t>& attentionMask,
                    const std::vector<int64_t>& tokenTypeIds,
                    std::vector<float>& logitsOut,
                    size_t& seqLenOut,
                    size_t& vocabSizeOut) const;

    struct OrtHolder;
    std::unique_ptr<OrtHolder> ort_;

    OnnxRuntimeOptions opts_;
    ModelManifest manifest_{};
    ManifestValidation validation_{};
    inference::WordPieceTokenizer tokenizer_;
    inference::ConfusionSet confusion_;
    bool available_ = false;
    std::string unavailableReason_;
    mutable std::string runtimeError_;
};

}  // namespace proofreader
