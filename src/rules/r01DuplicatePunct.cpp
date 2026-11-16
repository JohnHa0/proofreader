// R01 连续异常标点：同一标点连续重复（内部启发式，未核验国标条款）。
// 例外：省略号“……”合法；相邻引号（成对开闭）合法。
#include "detectors.h"
#include <set>

namespace proofreader::rules {

namespace {
// 参与“连续重复”判定的中文标点集合
bool inCheckSet(uint32_t cp) {
    static const std::set<uint32_t> s = {
        0xFF0C, 0x3002, 0xFF01, 0xFF1F, 0xFF1B, 0xFF1A, 0x3001,  // ，。！？；：、
        0xFF08, 0xFF09, 0x3014, 0x3015,  // （）【】
        0x22, 0x27, 0x201C, 0x201D, 0x2018, 0x2019,  // 引号
        0x2026,  // 省略号（总是例外，见下）
    };
    return s.count(cp) > 0;
}
bool isQuote(uint32_t cp) {
    return cp == 0x22 || cp == 0x27 || cp == 0x201C || cp == 0x201D ||
           cp == 0x2018 || cp == 0x2019;
}
}  // namespace

std::vector<Issue> R01DuplicatePunct::check(const TextBlock& block,
                                            const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    const unicode::TextIndex index(block.textUtf8);
    const uint32_t n = index.size();
    for (uint32_t i = 0; i + 1 < n; ++i) {
        const uint32_t a = index.at(i);
        const uint32_t b = index.at(i + 1);
        if (a != b || !inCheckSet(a)) continue;
        if (a == 0x2026) continue;            // “……”省略号合法
        if (isQuote(a)) continue;             // 相邻引号（开闭相接）合法
        Issue it;
        it.category = "punctuation";
        it.severity = "error";
        uint32_t end = i + 2;
        while (end < n && index.at(end) == a) ++end;
        it.anchor.span = {i, end};
        it.original = index.slice(i, end);
        it.suggestion = index.slice(i, i + 1);
        it.explanation = "同一标点连续重复，疑似多打一个";
        out.push_back(std::move(it));
        i = end - 1; // 一个连续重复区间只产一条建议，副本一次修正
    }
    return out;
}

}  // namespace proofreader::rules
