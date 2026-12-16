#pragma once
// R01–R12 检测器声明（implement.md §P2.2 / §P2.4）
// 所有 span 均为块内 Unicode 码点半开区间 [startCp, endCp)。
#include "proofreader/api/types.h"
#include "common/unicode.h"
#include "consistency/consistency.h"
#include "rules/hunspellEngine.h"
#include "rules/termDictionary.h"
#include <memory>
#include <unordered_set>
#include <cstdint>
#include <string>
#include <vector>

namespace proofreader::rules {
class R19Expression : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "expression"; }
    std::vector<Issue> check(const TextBlock& block, const std::vector<TextBlock>& doc) const override;
};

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
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "duplicate-punct"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R02 成对符号（书名号、引用层级例外）
class R02PairedSymbols : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "paired-symbols"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R03 重复字词（合法叠词保护）
class R03RepeatedWords : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "repeated-words"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R04 空白与全半角（文号、英文名称例外）
class R04SpaceWidth : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "space-width"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R05 日期表达（不同年度不硬判错；同一日期不同形式提示）
class R05DateExpression : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "date-expression"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R06 标题编号跳号（章节作用域）
class R06HeadingNumber : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "heading-number"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R09 专名检查：词典命中只关联提示（历史名/简称 → 建议现规范名），不报错。
class R09Terminology : public IRuleChecker {
public:
    explicit R09Terminology(TermDictionary dict);
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "term-proper-name"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;

private:
    TermDictionary dict_;
};

// R10 英文 typo：Hunspell 词典 + 内置白名单 + 用户词典；缺功能时零问题、不崩溃。
class R10EnglishTypo : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    explicit R10EnglishTypo(const HunspellEngine& engine, std::vector<std::string> userWords = {});
    std::string ruleId() const override { return "english-typo"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;

private:
    const HunspellEngine& engine_;
    std::unordered_set<std::string> userWords_; // 小写存储
};

// R07 附件引用一致性（T4，文档级：正文引用 vs 附件清单）
class R07Attachment : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "attachment-reference"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R08 公文结构要素（T4，文档级：标题/文号/主送/落款/日期）
class R08OfficialStructure : public IRuleChecker {
public:
    std::string ruleId() const override { return "official-structure"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R11 数字与单位一致性（T4，文档级：可比性护栏 + 口径归一）
class R11NumericUnit : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "numeric-unit-consistency"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R12 名称使用一致性（T4，文档级：前缀名对提示，合法简称不算错）
class R12NameConsistency : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "name-consistency"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R13 中文错别字、漏字与公文常见语病检查（纯本地 AC 自动机 + 上下文边界守卫，无需大模型）
class R13ChineseTypo : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "chinese-typo"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R14 发文字号格式规范（六角括号〔〕、去前导零与多余“第”字）
class R14DocNoFormat : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "docno-format"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R15 数值区间、百分数范围与概数/倍数规范（10~20%→10%～20%、概数去顿号、减少N倍提示）
class R15NumRangePercent : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "num-range"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R16 标点进阶规范（残缺省略号/破折号、顿号连词赘余、相邻冲突点号）
class R16PunctStandard : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "punct-standard"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R17 公文规范用语与句式杂糅（法制/法治、报道/报到、考查/考察、超过…以上等）
class R17OfficialWording : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "official-wording"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R18 法定计量单位与常见专名缩写大小写规范（km/kg/kW/kWh/GDP/CPI/IPv6/5G等）
class R18UnitSymbolNorm : public IRuleChecker {
public:
    bool blockLocal() const override { return true; }
    std::string ruleId() const override { return "unit-symbol"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R20 数理逻辑与人民币大写金额核验（表格横纵合计、句内总分闭合、大小写金额互校）
class R20NumericArithmetic : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "numeric-arithmetic"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// R21 繁简异体混用与公文规范字词检查（《通用规范汉字表》零歧义繁转简、异形词、法律慎用词）
class R21TraditionalRedline : public IRuleChecker {
public:
    std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>& doc) const override;
    std::string ruleId() const override { return "traditional-norm"; }
    std::vector<Issue> check(const TextBlock& block,
                             const std::vector<TextBlock>& doc) const override;
};

// 构造全部内置检测器（R01–R08、R11–R21，无外部依赖）。
std::vector<std::unique_ptr<IRuleChecker>> makeBuiltInDetectors();

// R09/R10 需要外部资源（词典/Hunspell），由调用方构造后单独注册。
std::unique_ptr<IRuleChecker> makeTermDetector(TermDictionary dict);
std::unique_ptr<IRuleChecker> makeEnglishTypoDetector(const HunspellEngine& engine,
                                                      std::vector<std::string> userWords = {});

}  // namespace proofreader::rules
