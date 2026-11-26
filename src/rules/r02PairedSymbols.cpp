// R02 成对符号：括号/书名号/引号配对检查。
// 例外：书名号可嵌套〈〉；引号可跨段（段首未闭合右引号、段尾未闭合左引号不硬判错）。
#include "detectors.h"
#include <string>
#include <vector>

namespace proofreader::rules {

namespace {
struct PairInfo {
    uint32_t open;
    uint32_t close;
    bool isQuote;
};
// 全宽+半宽括号、书名号（一级二级）、弯引号、直引号
const std::vector<PairInfo>& pairs() {
    static const std::vector<PairInfo> v = {
        {0xFF08, 0xFF09, false},  // （）
        {'(', ')', false},
        {0x3014, 0x3015, false},  // 【】
        {'[', ']', false},
        {0x300A, 0x300B, false},  // 《》
        {0x3010, 0x3011, false},  // 〈〉
        {0x201C, 0x201D, true},   // “”
        {0x2018, 0x2019, true},   // ‘’
        {'"', '"', true},
        {'\'', '\'', true},
    };
    return v;
}
const PairInfo* findPair(uint32_t cp, bool wantOpen) {
    for (const auto& p : pairs()) {
        if (wantOpen ? cp == p.open : cp == p.close) return &p;
    }
    return nullptr;
}
std::string cpToUtf8(uint32_t cp) {
    std::string s;
    if (cp < 0x80) {
        s.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        s.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        s.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        s.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return s;
}
}  // namespace

std::vector<Issue> R02PairedSymbols::check(const TextBlock& block,
                                           const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    const unicode::TextIndex index(block.textUtf8);
    const uint32_t n = index.size();
    std::vector<std::pair<uint32_t, uint32_t>> stack;  // (openCp, cpIndex)
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t c = index.at(i);
        if (const PairInfo* po = findPair(c, true)) {
            stack.emplace_back(po->open, i);
        } else if (const PairInfo* pc = findPair(c, false)) {
            bool matched = false;
            if (pc->isQuote) {
                // 引号：自栈顶向下找对应开引号（允许跨内容）
                for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
                    if (it->first == pc->open) {
                        stack.erase(stack.begin() + (it - stack.rbegin()), stack.end());
                        matched = true;
                        break;
                    }
                    // 遇到非引号开括号：引号不应包住括号外层，停止
                    // （保守处理：继续找，避免误报）
                }
            } else {
                if (!stack.empty() && stack.back().first == pc->open) {
                    stack.pop_back();
                    matched = true;
                }
            }
            uint32_t mismatchedOpenCp = 0;
            uint32_t mismatchedOpenIdx = 0;
            bool hasMismatchedOpen = false;
            if (!matched && !pc->isQuote && !stack.empty()) {
                // 与栈顶左括号错配：错配本身已说明问题，弹出该左括号，
                // 避免段末再重复报一条“未闭合”（控制误报/重复提示）。
                mismatchedOpenCp = stack.back().first;
                mismatchedOpenIdx = stack.back().second;
                hasMismatchedOpen = true;
                stack.pop_back();
            }
            if (matched) continue;
            if (pc->isQuote && i == 0) continue;  // 段首右引号：引用层级例外（跨段引用）
            Issue it;
            it.category = "punctuation";
            it.anchor.span = {i, i + 1};
            it.original = index.slice(i, i + 1);
            if (pc->isQuote) {
                it.severity = "warning";
                it.fixKind = FixKind::ReviewOnly;
                it.explanation = "右引号未找到对应左引号（若非跨段引用请检查）";
                it.advisoryHint = "确认是否缺少左引号，或删去多余“" + it.original + "”";
            } else {
                it.severity = "error";
                if (hasMismatchedOpen) {
                    const PairInfo* op = findPair(mismatchedOpenCp, true);
                    const std::string expectedClose = op ? cpToUtf8(op->close) : "";
                    it.explanation = "括号不匹配：最近的未闭合左括号为“" +
                                     index.slice(mismatchedOpenIdx, mismatchedOpenIdx + 1) +
                                     "”，此处误用“" + it.original + "”";
                    if (!expectedClose.empty()) {
                        it.fixKind = FixKind::Replace;
                        it.suggestion = expectedClose;
                    } else {
                        it.fixKind = FixKind::ReviewOnly;
                        it.advisoryHint = "核对括号配对";
                    }
                } else {
                    it.explanation = "右括号“" + it.original + "”前文没有对应的左括号";
                    it.fixKind = FixKind::Delete;
                    it.suggestion = "";
                    it.advisoryHint = "删除多余右括号“" + it.original + "”";
                }
            }
            out.push_back(std::move(it));
        }
    }
    // 段末未闭合
    for (auto& op : stack) {
        const PairInfo* po = findPair(op.first, true);
        const bool quote = po && po->isQuote;
        Issue it;
        it.category = "punctuation";
        it.severity = quote ? "suggestion" : "warning";
        it.fixKind = FixKind::ReviewOnly;
        it.anchor.span = {op.second, op.second + 1};
        it.original = index.slice(op.second, op.second + 1);
        const std::string closeChar = po ? cpToUtf8(po->close) : "";
        if (quote) {
            it.explanation = "左引号在本段内未闭合（若为跨段引用请忽略）";
            it.advisoryHint = closeChar.empty()
                ? "确认引用是否延续到下一段"
                : ("核对并补充闭合“" + closeChar + "”（跨段引用可忽略）");
        } else {
            it.explanation = "左括号在本段内未闭合";
            it.advisoryHint = closeChar.empty()
                ? "在对应位置补充右括号"
                : ("在对应位置补充“" + closeChar + "”");
        }
        out.push_back(std::move(it));
    }
    return out;
}

}  // namespace proofreader::rules
