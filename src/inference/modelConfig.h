#pragma once
// 多槽位可扩展离线模型管理配置（v0.6.0）：
//   1. 主引擎（已实装）：ONNX INT8 轻量中文拼写纠错编码器（hfl/rbt3、albert-tiny-chinese、macbert4csc）
//   2. 预留扩展槽位 A ：ELECTRA-Small 疑似错漏片段判别器（onnx_electra）
//   3. 预留扩展槽位 B ：KenLM 超微量化 N-gram 统计语言模型（kenlm_ngram）
//   4. 预留扩展槽位 C ：GGUF 微型生成式公文语病纠错模型（gguf_llm，如 Qwen3-0.6B-Q4_K_M）
#include <string>
#include <vector>

namespace proofreader {

enum class ModelBackendKind {
    OnnxCscEncoder = 0,       // 主推已集成：ONNX INT8 编码器（rbt3 / albert-tiny / macbert4csc）
    OnnxElectraDetector = 1,  // 扩展预留：ELECTRA-Small 疑似片段定位器
    KenlmNgram = 2,           // 扩展预留：KenLM 统计 N-gram 纠错器
    GgufMicroLlm = 3,         // 扩展预留：GGUF 0.5B/0.6B 局部 Diff 语病模型
};

struct ModelExtensionSlot {
    std::string slotId;       // "onnx_electra" / "kenlm_ngram" / "gguf_llm"
    std::string displayName;
    bool enabled = false;
    std::string packDir;
    std::string extraParam;   // 预留参数（如 GGUF ctx_size 或 KenLM ppl_threshold）
};

struct ModelRuntimeConfig {
    bool enabled = true;
    ModelBackendKind activeBackend = ModelBackendKind::OnnxCscEncoder;
    std::string modelPackDir;          // 主 CSC 模型包目录（兼容 v1 model_pack_path）
    std::string ortLibraryPath;        // 可选自定义 libonnxruntime.so 路径（空则自动探测）
    int threads = 2;                   // CPU 推理线程数 1..16
    double minConfidence = 0.85;       // 候选字置信度阈值 0.50..0.99
    bool suspectOnly = false; // opt-in: rule suspects and their neighboring paragraphs
    bool contextReviewEnabled = true;
    std::string contextPackDir;        // empty = use the companion named by the CSC pack
    bool requireConfusionSet = true;   // 启用公文音形混淆集防误报约束
    std::string inferenceStrategy = "auto";  // "auto" | "direct_csc" | "mlm_mask_verify"
    std::string accuracyProfile = "balanced"; // "precision_guard" | "balanced" | "recall_explore"
    std::vector<ModelExtensionSlot> extensionSlots;

    static ModelRuntimeConfig defaults();
    static ModelRuntimeConfig loadFromFile(const std::string& jsonPath);
    bool saveToFile(const std::string& jsonPath, std::string* errorOut = nullptr) const;
};

struct DiscoveredModelPack {
    std::string id;
    std::string path;
    std::string label;
    std::string strategy;
};

// 扫描应用目录与工作区 models/ 下所有合法的本地离线模型包。
std::vector<DiscoveredModelPack> discoverLocalModelPacks();

// 解析当前生效的模型运行配置（合并用户配置、环境变量 PROOF_MODEL_PACK_DIR 与本地 models/ 自动发现）。
ModelRuntimeConfig resolveActiveModelConfig(const std::string& userConfigPath);

std::string modelResourceFingerprint(const ModelRuntimeConfig& config);
std::string resolveContextModelPack(const ModelRuntimeConfig& config);

std::string backendKindToId(ModelBackendKind k);
ModelBackendKind backendKindFromId(const std::string& id);

}  // namespace proofreader
