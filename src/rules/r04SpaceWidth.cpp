// R04 空白与全半角：中文文本中多余空格、中文间半角空格、汉字间半角标点。
// 例外：文号（国发〔2026〕1号）、英文/数字相邻（OpenAI 的、42%、Windows 11）。
#include "detectors.h"
#include <string>

namespace proofreader::rules {

std::vector<Issue> R04SpaceWidth::check(const TextBlock& block,
                                        const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    const unicode::TextIndex index(block.textUtf8);
    const uint32_t n = index.size();
    const bool isTitle = block.role == "title";

    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t c = index.at(i);

        // (a) 段首/段尾空格 → 直接删除
        if (c == 0x20 && (i == 0 || i + 1 == n)) {
            uint32_t j = i + 1;
            if (i == 0) {
                while (j < n && index.at(j) == 0x20) ++j;
            }
            Issue it;
            it.category = "format";
            it.severity = isTitle ? "warning" : "suggestion";
            it.fixKind = FixKind::Delete;
            it.anchor.span = {i, j};
            it.original = index.slice(i, j);
            it.suggestion = "";
            it.advisoryHint = "删除首尾多余空格";
            it.explanation = isTitle ? "标题首尾存在多余空格" : "段落首尾存在多余空格";
            out.push_back(std::move(it));
            i = j - 1;
            continue;
        }

        // (b) 连续多个空格 → 两侧为汉字则全部删除，否则合并为单个空格
        if (c == 0x20 && i + 1 < n && index.at(i + 1) == 0x20) {
            uint32_t j = i;
            while (j < n && index.at(j) == 0x20) ++j;
            const bool surroundedByHan =
                (i > 0 && j < n && isHan(index.at(i - 1)) && isHan(index.at(j)));
            const bool atTail = (j == n);
            Issue it;
            it.category = "format";
            it.severity = "warning";
            it.anchor.span = {i, j};
            it.original = index.slice(i, j);
            if (surroundedByHan || atTail) {
                it.fixKind = FixKind::Delete;
                it.suggestion = "";
                it.advisoryHint = "删除多余连续空格";
                it.explanation = surroundedByHan ? "中文之间不应有连续空格" : "段尾存在多余连续空格";
            } else {
                it.fixKind = FixKind::Replace;
                it.suggestion = " ";
                it.explanation = "存在连续多个半角空格，建议合并为单个空格";
            }
            out.push_back(std::move(it));
            i = j - 1;
            continue;
        }

        // (c) 汉字之间半角空格（两侧均为汉字；数字/字母相邻则保留） → 直接删除空格
        if (c == 0x20 && i > 0 && i + 1 < n) {
            const uint32_t L = index.at(i - 1);
            const uint32_t R = index.at(i + 1);
            if (isHan(L) && isHan(R)) {
                Issue it;
                it.category = "format";
                it.severity = "warning";
                it.fixKind = FixKind::Delete;
                it.anchor.span = {i, i + 1};
                it.original = " ";
                it.suggestion = "";
                it.advisoryHint = "删除中文间多余空格";
                it.explanation = "中文字符之间不应有空格（紧缩为“" +
                                 index.slice(i - 1, i) + index.slice(i + 1, i + 2) + "”）";
                out.push_back(std::move(it));
                continue;
            }
        }

        // (d) 汉字两侧的半角标点 → 建议全角
        uint32_t full = 0;
        std::string name;
        switch (c) {
            case ',': full = 0xFF0C; name = "，"; break;
            case ';': full = 0xFF1B; name = "；"; break;
            case ':': full = 0xFF1A; name = "："; break;
            case '!': full = 0xFF01; name = "！"; break;
            case '?': full = 0xFF1F; name = "？"; break;
            case '.': full = 0x3002; name = "。"; break;
            case '(': full = 0xFF08; name = "（"; break;
            case ')': full = 0xFF09; name = "）"; break;
            default: break;
        }
        if (full != 0 && i > 0 && i + 1 < n) {
            const uint32_t L = index.at(i - 1);
            const uint32_t R = index.at(i + 1);
            if (isHan(L) && isHan(R)) {
                Issue it;
                it.category = "format";
                it.severity = "suggestion";
                it.anchor.span = {i, i + 1};
                it.original = std::string(1, char(c));
                it.suggestion = name;
                it.explanation = "中文语境下建议使用全角标点";
                out.push_back(std::move(it));
            }
        }
    }
    return out;
}

}  // namespace proofreader::rules
