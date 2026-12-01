#pragma once
// 模型包清单 ModelManifest（implement.md §P5.1 / T8）。
// manifest.json 至少包含 id/version/runtime/format/opset/max_tokens/
// input_names/output_names/tokenizer_type/normalization/sha256。
// 校验：必填字段、运行时/格式兼容性、模型文件存在性与 SHA256。
// 完全离线；不访问网络；失败给出可读原因，绝不伪造模型结果。
#include <string>
#include <vector>

namespace proofreader {

struct ModelManifest {
    std::string id;                  // 模型 id（如 csc-small）
    std::string version;             // 模型包版本
    std::string runtime;             // onnx / onnxruntime
    std::string format;              // onnx
    int opset = 0;                   // ONNX opset
    int maxTokens = 0;               // 最大 token 数
    std::vector<std::string> inputNames;
    std::vector<std::string> outputNames;
    std::string tokenizerType;       // 如 bert_wordpiece
    std::string normalization;       // 归一化方式标识
    std::string sha256;              // 模型文件 SHA256（hex 小写）
    std::string vocabSha256;         // 可选；新模型包同时校验词表，兼容旧包
    std::string sourceModel;         // 上游模型或训练检查点
    std::string releaseStatus;       // experimental / reference / validated（可选）
    std::string contextPack;         // optional sibling language-model pack for expression ranking
    std::string modelFile = "model.onnx";  // 包内模型文件名（默认 model.onnx）
};

// 从 JSON 文本加载清单。解析失败/缺必填字段时返回 false 并填 error；
// 字段齐全但语义非法（opset<=0 等）也返回 false。
bool loadModelManifest(const std::string& jsonText, ModelManifest& out,
                       std::string& error);

// 校验结果：ok + 人类可读问题列表（用于“失败原因显示 + 自动回退”）。
struct ManifestValidation {
    bool ok = false;
    std::vector<std::string> problems;
    // 首个问题作为 unavailableReason 展示；ok=true 时为空。
    std::string primaryReason() const {
        return problems.empty() ? std::string() : problems.front();
    }
};

// 校验清单与模型包目录的一致性：
//  - 模型文件（modelFile）是否存在于 modelPackDir；
//  - 其 SHA256 是否与 manifest.sha256 一致；
//  - runtime/format/tokenizer 是否被当前构建支持（兼容性）。
// 不访问网络。onnxRuntimeCompiled 由调用方传入（PROOF_WITH_ONNX 是否为 ON）。
ManifestValidation validateModelPack(const std::string& modelPackDir,
                                     const ModelManifest& manifest,
                                     bool onnxRuntimeCompiled);

}  // namespace proofreader
