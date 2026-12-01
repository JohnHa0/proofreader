#include "inference/sentenceWindow.h"
#include "common/unicode.h"

namespace proofreader::inference {
namespace {
bool isSpaceCp(std::uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' ||
           cp == 0x3000 /*　*/ || cp == 0xA0 /*NBSP*/;
}
bool isTerminatorCp(std::uint32_t cp) {
    return cp == 0x3002 /*。*/ || cp == 0xFF01 /*！*/ || cp == 0xFF1F /*？*/ ||
           cp == 0xFF1B /*；*/ || cp == 0x2026 /*…*/ ||
           cp == '.' || cp == '!' || cp == '?' || cp == '\n';
}
}  // namespace

std::vector<std::pair<std::uint32_t, std::uint32_t>>
splitNaturalSentences(const std::string& utf8) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    const unicode::TextIndex text(utf8);
    const std::uint32_t n = text.size();
    if (n == 0) return out;
    std::uint32_t start = 0;
    bool haveContent = false;
    for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint32_t cp = text.at(i);
        if (!isSpaceCp(cp)) haveContent = true;
        if (isTerminatorCp(cp)) {
            if (haveContent) out.push_back({start, i + 1});
            start = i + 1;
            haveContent = false;
        }
    }
    if (haveContent) out.push_back({start, n});
    return out;
}

std::vector<SentenceWindow> windowSentences(const std::string& utf8,
                                            std::uint32_t maxTokens,
                                            std::uint32_t overlap) {
    std::vector<SentenceWindow> out;
    const unicode::TextIndex text(utf8);
    if (maxTokens < 2) maxTokens = 2;
    if (overlap >= maxTokens) overlap = maxTokens / 2;
    const std::uint32_t step = maxTokens - overlap;  // >= maxTokens/2 >= 1
    for (const auto& se : splitNaturalSentences(utf8)) {
        const std::uint32_t s = se.first;
        const std::uint32_t e = se.second;
        const std::uint32_t len = e - s;
        if (len <= maxTokens) {
            out.push_back({s, e, false, text.slice(s, e)});
        } else {
            std::uint32_t first = s;
            while (true) {
                const std::uint32_t rawEnd = first + maxTokens;
                const bool last = rawEnd >= e;
                const std::uint32_t wndEnd = last ? e : rawEnd;
                out.push_back({first, wndEnd, true, text.slice(first, wndEnd)});
                if (last) break;
                first += step;
            }
        }
    }
    return out;
}

}  // namespace proofreader::inference
