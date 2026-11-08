#pragma once
// R01–R06 检测器声明（implement.md §P2.2 第一期）
// 所有 span 均为块内 Unicode 码点半开区间 [startCp, endCp)。
#include "proofreader/api/types.h"
#include "common/unicode.h"
#include <memory>
#include <cstdint>
#include <string>
#include <vector>

namespace proofreader::rules {

// ---- 共享码点工具（对块文本 UTF-8） ----
inline uint32_t blockCpCount(const TextBlock& b) {
    return unicode::countCodePoints(b.textUtf8);
}
inline uint32_t blockCpAt(const TextBlock& b, uint32_t i) {
    return unicode::codePointAt(b.textUtf8, i);
}
inline std::string blockSlice(const TextBlock& b, uint32_t s, uint32_t e) {
    return unicode::sliceCp(b.textUtf8, s, e);
}
inline bool isHan(uint32_t cp) {
    return cp >= 0x4E00 && cp <= 0x9FFF;  // CJK 统一表意文字（基本区）
}
inline bool isAsciiDigit(uint32_t cp) { return cp >= '0' && cp <= '9'; }
inline bool isAsciiLetter(uint32_t cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
}

struct DetectorIssue {
    Span span;
    std::string original;
    std::string suggestion;
    std::string explanation;
    std::string severity;  // 空则取规则默认
};

// R01 连续异常标点（引号/省略号例外）
class R01DuplicatePunct : public IRuleChecker {
public:
    std::string ruleId() const override { return "duplicate-punct"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R02 成对符号（书名号、引用层级例外）
class R02PairedSymbols : public IRuleChecker {
public:
    std::string ruleId() const override { return "paired-symbols"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R03 重复字词（合法叠词保护）
class R03RepeatedWords : public IRuleChecker {
public:
    std::string ruleId() const override { return "repeated-words"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R04 空白与全半角（文号、英文名称例外）
class R04SpaceWidth : public IRuleChecker {
public:
    std::string ruleId() const override { return "space-width"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R05 日期表达（不同年度不硬判错；同一日期不同形式提示）
class R05DateExpression : public IRuleChecker {
public:
    std::string ruleId() const override { return "date-expression"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R06 标题编号跳号（章节作用域）
class R06HeadingNumber : public IRuleChecker {
public:
    std::string ruleId() const override { return "heading-number"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// 构造全部内置检测器（R01–R06）。
std::vector<std::unique_ptr<IRuleChecker>> makeBuiltInDetectors();

}  // namespace proofreader::rules
