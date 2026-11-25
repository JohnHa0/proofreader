#pragma once
// 规则元数据与规则包加载（implement.md §P2.1）
// 无效规则跳过并告警，绝不导致崩溃。autofix_safe 默认 false。
#include <map>
#include <string>
#include <vector>

namespace proofreader::rules {

struct Rule {
    std::string ruleId;
    std::string version;
    std::string category;
    std::string severity;                 // error / warning / suggestion
    std::vector<std::string> documentTypes;  // ["all"] 或 docx/txt
    std::vector<std::string> scope;            // body/title/table/header/footer
    std::string detector;                 // 检测器注册名
    std::string sourceType;               // product-rule / national-standard / ...
    std::string sourceTitle;
    std::string sourceClause;
    std::string effectiveFrom;
    std::string effectiveTo;              // 空 = 无截止
    bool autofixSafe = false;             // 默认 false
    bool enabled = true;
    bool severityOverridden = false;      // 用户是否显式覆盖严重度

    bool appliesToDocType(const std::string& docType) const;
    bool appliesToScope(const std::string& blockRole) const;
};

struct RulePack {
    std::string packageVersion;
    std::vector<Rule> rules;
    std::vector<std::string> warnings;  // 被跳过的无效规则说明
};

// 解析规则包 JSON；单条无效只跳过+告警，不崩溃、不返回 false。
RulePack loadRulePack(const std::string& jsonText);

// 内置规则包 JSON（由 resources/rules/builtin_rules.json 构建期生成嵌入）。
const char* builtInRulesJson();

// 规则包解析：优先显式路径 > $PROOFREADER_RULES_DIR/builtin_rules.json >
// 可执行文件同目录 builtin_rules.json > 内置嵌入。找不到外部文件时用内置。
// 返回 JSON 文本；warnings 记录来源/跳过信息。
std::string resolveRulesJson(const std::string& explicitPath,
                             std::vector<std::string>& warnings);

// 用户规则覆盖配置（启停开关与严重度覆盖）
struct RuleOverride {
    bool enabled = true;
    std::string severity;  // 空表示沿用规则默认；否则 error/warning/suggestion
};

std::map<std::string, RuleOverride> loadRuleOverrides(const std::string& jsonText,
                                                      std::vector<std::string>& warnings);
void applyRuleOverrides(RulePack& pack, const std::map<std::string, RuleOverride>& overrides);
std::string ruleOverridesToJson(const std::map<std::string, RuleOverride>& overrides);

}  // namespace proofreader::rules
