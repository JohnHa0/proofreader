#pragma once
// 中文拼写纠错（CSC）分级音形混淆集守卫、双字词联动聚合与双阈值解码器（纯 C++17，无外部依赖）。
// 确保轻量模型（如 hfl/rbt3、albert-tiny-chinese）在公文场景下高查准、低误报，
// 只产出确定性字符/双字词替换建议（FixKind::Replace），绝不整段自由改写。
#include "inference/wordpieceTokenizer.h"
#include "proofreader/api/types.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace proofreader::inference {

enum class ConfusionTier : uint8_t {
    None = 0,
    Extended = 1,  // 外部训练统计对或边缘近音形近对（需更高置信度或上下文模型正增益确认）
    Core = 2       // 标准同音字、高频平翘舌/前后鼻音近音字与核心公文形近字
};

struct CscDecodeConfig {
    double minConfidence = 0.85;            // 候选字最低预测概率 P(cand)
    double minProbRatio = 25.0;             // P(cand) / max(P(orig), 1e-9) 最小倍率
    double maxOrigKeepProb = 0.12;          // 若原字自身概率 >= 该值则认为原字通顺（双字联动与上下文救援除外）
    bool requireConfusionSet = true;        // 是否强制要求原字与候选字属于混淆关系
    bool allowContextRescue = false;        // 仅当第二阶段 Context-MLM 双向复核开启时允许提议边界候选
    std::string accuracyProfile = "balanced"; // "precision_guard" | "balanced" | "recall_explore"
};

class ConfusionSet {
public:
    ConfusionSet();

    // 加载可选外部混淆集文件（外部统计对默认登记为 Extended 级，不覆盖已有 Core 级）
    bool loadExtraFile(const std::string& path);
    void addClusterUtf8(const std::string& charsUtf8, ConfusionTier tier = ConfusionTier::Core);
    void addDirectedPair(uint32_t wrongCp, uint32_t rightCp, ConfusionTier tier = ConfusionTier::Extended);

    ConfusionTier tierOf(uint32_t origCp, uint32_t candCp) const;
    bool areConfusable(uint32_t origCp, uint32_t candCp) const {
        return tierOf(origCp, candCp) != ConfusionTier::None;
    }
    size_t sourceCharCount() const { return table_.size(); }

private:
    std::unordered_map<uint32_t, std::unordered_map<uint32_t, ConfusionTier>> table_;
};

// 从单窗口 logits（形状 [seqLen, vocabSize]）解码单字与双字联动候选纠错项。
std::vector<Issue> decodeCscWindowLogits(const EncodedSequence& encoded,
                                         const float* logits,
                                         size_t seqLen,
                                         size_t vocabSize,
                                         const WordPieceTokenizer& tokenizer,
                                         const ConfusionSet& confusion,
                                         const CscDecodeConfig& cfg,
                                         const std::string& blockId,
                                         const std::string& modelId,
                                         const std::string& modelVersion);

}  // namespace proofreader::inference
