#pragma once
// 中文拼写纠错（CSC）音形混淆集守卫与双阈值解码器（纯 C++17，无外部依赖）。
// 确保轻量模型（如 hfl/rbt3、albert-tiny-chinese）在公文场景下高查准、低误报，
// 只产出确定性字符级替换建议（FixKind::Replace），绝不整段改写。
#include "inference/wordpieceTokenizer.h"
#include "proofreader/api/types.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace proofreader::inference {

struct CscDecodeConfig {
    double minConfidence = 0.85;       // 候选字最低预测概率 P(cand)
    double minProbRatio = 25.0;        // P(cand) / max(P(orig), 1e-9) 最小倍率
    double maxOrigKeepProb = 0.12;     // 若原字自身概率 >= 该值则认为原字通顺，不改
    bool requireConfusionSet = true;   // 是否强制要求原字与候选字同属音近/形近混淆簇
    double ultraHighBypassProb = 0.995;// 极高置信度豁免阈值（当 P(orig) < 5e-4 时允许）
};

class ConfusionSet {
public:
    ConfusionSet();

    // 加载可选外部混淆集文件（支持每行 "原字 候选字1候选字2..." 或 TSV/空格分隔）
    bool loadExtraFile(const std::string& path);
    void addClusterUtf8(const std::string& charsUtf8);
    void addDirectedPair(uint32_t wrongCp, uint32_t rightCp);

    bool areConfusable(uint32_t origCp, uint32_t candCp) const;
    size_t sourceCharCount() const { return table_.size(); }

private:
    std::unordered_map<uint32_t, std::unordered_set<uint32_t>> table_;
};

// 从单窗口 logits（形状 [seqLen, vocabSize]）解码候选纠错项。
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
