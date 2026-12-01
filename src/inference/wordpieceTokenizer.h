#pragma once
// 纯 C++17 中文 BERT/RoBERTa/ALBERT WordPiece 分词器（完全离线，无第三方依赖）。
// 严格对齐 HuggingFace BertTokenizer 中文字符切分与精确码点区间映射 [startCp, endCp)。
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace proofreader::inference {

struct EncodedToken {
    int64_t id = 0;
    uint32_t startCp = 0;   // 对应原块 UTF-8 文本的码点起点（含）
    uint32_t endCp = 0;     // 对应原块 UTF-8 文本的码点终点（不含）
    bool isSingleHan = false;
    std::string surface;
};

struct EncodedSequence {
    std::vector<int64_t> inputIds;
    std::vector<int64_t> attentionMask;
    std::vector<int64_t> tokenTypeIds;
    std::vector<EncodedToken> tokens;  // 与 inputIds 等长（含首尾 [CLS]/[SEP]）
};

class WordPieceTokenizer {
public:
    bool loadVocabFile(const std::string& vocabPath, std::string* errorOut = nullptr);
    bool loadVocabText(const std::string& vocabContent, std::string* errorOut = nullptr);

    bool ready() const { return !tokenToId_.empty(); }
    size_t vocabSize() const { return idToToken_.size(); }

    int64_t padId() const { return padId_; }
    int64_t unkId() const { return unkId_; }
    int64_t clsId() const { return clsId_; }
    int64_t sepId() const { return sepId_; }
    int64_t maskId() const { return maskId_; }

    int64_t tokenToId(const std::string& tok) const;
    std::string idToToken(int64_t id) const;
    bool isSingleHanTokenId(int64_t id) const;

    // 对窗口文本编码，所有产出的 token.startCp / endCp 均加上 baseCpOffset。
    EncodedSequence encode(const std::string& textUtf8,
                           uint32_t baseCpOffset = 0,
                           int maxSeqLen = 256,
                           bool doLowerCase = true) const;

private:
    std::unordered_map<std::string, int64_t> tokenToId_;
    std::vector<std::string> idToToken_;
    std::vector<uint8_t> singleHanMask_;
    int64_t padId_ = 0;
    int64_t unkId_ = 100;
    int64_t clsId_ = 101;
    int64_t sepId_ = 102;
    int64_t maskId_ = 103;
};

}  // namespace proofreader::inference
