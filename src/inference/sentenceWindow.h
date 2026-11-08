#pragma once
// 句子分窗（implement.md §P5.2 / T9）：长文本按自然句切分，长句用带重叠的窗口，
// 每个窗口位置用原文码点半开区间 [startCp,endCp) 表示，可直接映射回原文字符位置。
// 纯函数，不依赖 ONNX Runtime / tokenizer，可独立测试。
//
// 无 tokenizer 时以码点数近似 token 数：中文 BERT WordPiece 下 1 个汉字通常即 1 个
// token，故“码点数”是 token 数的保守上界（窗口不会低估长度）。
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace proofreader::inference {

// 一个句子窗口：位置为原文码点半开区间，text 为其 UTF-8 内容。
struct SentenceWindow {
    std::uint32_t startCp = 0;  // 含
    std::uint32_t endCp = 0;    // 不含
    bool partOfLongSentence = false;  // true = 由长句切分产生（可能含重叠）
    std::string text;          // sliceCp(original, startCp, endCp)
};

// 按自然句切分：终止符为 中文。！？；… 与英文 . ! ? 以及换行。
// 返回每句的码点半开区间 [startCp,endCp)（终止符计入句尾）。
// 纯空白/空的片段不产出。
std::vector<std::pair<std::uint32_t, std::uint32_t>>
splitNaturalSentences(const std::string& utf8);

// 将每句切为长度 <= maxTokens 的窗口；长句相邻窗口重叠 overlap 个码点，
// 窗口整体覆盖原句 [s,e) 无缺口、末尾恰止于 e。
// 参数夹取：maxTokens<2 → 2；overlap>=maxTokens → maxTokens/2。
std::vector<SentenceWindow> windowSentences(const std::string& utf8,
                                            std::uint32_t maxTokens,
                                            std::uint32_t overlap);

}  // namespace proofreader::inference
