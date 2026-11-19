// R03 重复字词：单字连续重复（功能词）与双字词连续重复。
// 合法叠词保护：天天/人人等 AA 型名词，及研究研究/商量商量等 VV 型动词。
#include "detectors.h"
#include <set>
#include <string>

namespace proofreader::rules {

namespace {
// 允许 AA 型的叠词（名词/形容词叠用）
bool inProtectAA(const std::string& word) {
    static const std::set<std::string> s = {
        "天天", "人人", "常常", "往往", "刚刚", "明明", "稍稍", "频频",
        "纷纷", "悄悄", "默默", "静静", "缓缓", "匆匆", "渐渐", "慢慢",
        "快快", "好好", "处处", "事事", "时时", "年年", "夜夜", "代代",
        "步步", "等等", "大家",
        "姐姐", "哥哥", "妈妈", "爸爸", "奶奶", "爷爷", "叔叔", "阿姨",
        "弟弟", "妹妹", "婆婆", "公公", "舅舅", "姑姑", "嫂嫂", "哎哎",
        "节节", "节节高",
    };
    return s.count(word) > 0;
}
// 允许 VV 型的动词重叠
bool inProtectVV(const std::string& word) {
    static const std::set<std::string> s = {
        "研究", "商量", "考虑", "打听", "调查", "整理", "安排", "落实",
        "讨论", "学习", "宣传", "培训", "检查", "核实", "了解", "掌握",
        "分析", "体会", "休息", "活动", "参观", "访问", "联系", "沟通",
        "锻炼",
        "协调", "汇报", "汇总", "核查", "梳理", "推进", "推动", "跟踪",
        "开展", "实施", "执行", "统筹", "协同", "部署", "明确", "细化",
        "优化", "强化", "深化", "健全", "完善",
    };
    return s.count(word) > 0;
}
// 单字重复只在功能词集合内报（避免“人人”“天天”误报）
bool isFunctionChar(uint32_t cp) {
    static const std::set<uint32_t> s = [] {
        std::set<uint32_t> m;
        const std::string words = "的了地得是在和与及或把被将对为以中上下之其此该各每就都也还又再而但并";
        for (uint32_t k = 0; k < words.size(); ) {
            const char* p = words.c_str() + k;
            uint32_t cpv = 0; int len = 0;
            unsigned char b = (unsigned char)p[0];
            if (b < 0x80) { cpv = b; len = 1; }
            else if (b < 0xE0) { cpv = ((b & 0x1F) << 6) | (p[1] & 0x3F); len = 2; }
            else { cpv = ((b & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); len = 3; }
            m.insert(cpv);
            k += len;
        }
        return m;
    }();
    return s.count(cp) > 0;
}
std::string utf8Of(uint32_t cp) {
    std::string s;
    if (cp < 0x80) s.push_back(char(cp));
    else if (cp < 0x800) {
        s.push_back(char(0xC0 | (cp >> 6)));
        s.push_back(char(0x80 | (cp & 0x3F)));
    } else {
        s.push_back(char(0xE0 | (cp >> 12)));
        s.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back(char(0x80 | (cp & 0x3F)));
    }
    return s;
}
}  // namespace

std::vector<Issue> R03RepeatedWords::check(const TextBlock& block,
                                           const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    const unicode::TextIndex index(block.textUtf8);
    const uint32_t n = index.size();
    uint32_t i = 0;
    while (i < n) {
        // 1) 双字词重复：[i,i+2) == [i+2,i+4)，且两字均为汉字
        if (i + 4 <= n && isHan(index.at(i)) &&
            isHan(index.at(i + 1)) &&
            index.at(i) == index.at(i + 2) &&
            index.at(i + 1) == index.at(i + 3)) {
            const std::string unit = index.slice(i, i + 2);
            if (!inProtectAA(unit) && !inProtectVV(unit)) {
                Issue it;
                it.category = "word";
                it.severity = "error";
                it.anchor.span = {i, i + 4};
                it.original = index.slice(i, i + 4);
                it.suggestion = unit;
                it.explanation = "词语“" + unit + "”连续重复";
                out.push_back(std::move(it));
                i += 4;
                continue;
            }
            i += 2;
            continue;
        }
        // 2) 单字重复：仅功能词
        if (i + 1 < n) {
            const uint32_t a = index.at(i);
            const uint32_t b = index.at(i + 1);
            if (a == b && isFunctionChar(a)) {
                Issue it;
                it.category = "word";
                it.severity = "error";
                it.anchor.span = {i, i + 2};
                it.original = index.slice(i, i + 2);
                it.suggestion = index.slice(i, i + 1);
                it.explanation = "字词“" + index.slice(i, i + 1) +
                                 "”连续重复";
                out.push_back(std::move(it));
                i += 2;
                continue;
            }
        }
        ++i;
    }
    return out;
}

}  // namespace proofreader::rules
