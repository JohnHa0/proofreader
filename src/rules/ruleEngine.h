#pragma once
// 规则引擎（implement.md §P2.1）：按文种/规则组/范围启停；
// IssueAggregator 去重、按 anchor 排序、severity 归并。
#include "proofreader/api/types.h"
#include "ruleMetadata.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace proofreader::rules {

struct IssueAggregator {
    // 去重（同规则+同 span+同原文保留最高 severity），按 (块序, startCp, 规则ID) 排序。
    static std::vector<Issue> aggregate(std::vector<Issue> issues);
};

class RuleEngine {
public:
    void registerDetector(std::unique_ptr<IRuleChecker> det);
    // 加载规则包；无效规则跳过并记录告警（不崩溃）。重复 detector 名：先注册者生效并告警。
    void loadRules(const RulePack& pack);
    const std::vector<std::string>& warnings() const { return warnings_; }
    const std::vector<Rule>& rules() const { return rules_; }
    // docType: "docx"/"txt"；partHint 仅用于报告定位（如 word/document.xml）。
    std::vector<Issue> check(const std::vector<TextBlock>& blocks,
                             const std::string& docType,
                             const std::string& partHint = "document") const;
private:
    std::map<std::string, std::unique_ptr<IRuleChecker>> detectors_;
    std::vector<Rule> rules_;
    std::vector<std::string> warnings_;
};

}  // namespace proofreader::rules
