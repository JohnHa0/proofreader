#pragma once
// 规则引擎（implement.md §P2.1）：按文种/规则组/范围启停；
// IssueAggregator 去重、按 anchor 排序、severity 归并。
#include "proofreader/api/types.h"
#include "ruleMetadata.h"
#include "blockCheckCache.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace proofreader::rules {

struct IssueAggregator {
    // 去重（同规则+同 span+同原文保留最高 severity），按 (块序, startCp, 规则ID) 排序。
    static std::vector<Issue> aggregate(std::vector<Issue> issues);
};

// 校审观察者：供 GUI 工作线程上报进度与响应取消（implement.md §P3.1 / T5）。
// 默认构造 = 无进度、不取消（保持既有引擎调用行为不变）。
struct CheckObserver {
    BlockCheckCache* cache = nullptr;
    std::string cacheNamespace;
    int* cacheHits = nullptr;
    int* cacheMisses = nullptr;
    // 每处理一个 (规则, 块) 调用；参数为 0 起索引与总数。可为空。
    std::function<void(int ruleIdx, int ruleTotal, int blockIdx, int blockTotal)> onProgress;
    // 返回 true 表示请求取消；引擎尽快返回（结果不完整）。可为空。
    std::function<bool()> shouldCancel;
};

class RuleEngine {
public:
    void registerDetector(std::unique_ptr<IRuleChecker> det);
    // 加载规则包；无效规则跳过并记录告警（不崩溃）。重复 detector 名：先注册者生效并告警。
    void loadRules(const RulePack& pack);
    const std::vector<std::string>& warnings() const { return warnings_; }
    const std::vector<Rule>& rules() const { return rules_; }
    // docType: "docx"/"txt"；partHint 仅用于报告定位（如 word/document.xml）。
    // obs 为空 = 无进度/不可取消（既有行为）。
    std::vector<Issue> check(const std::vector<TextBlock>& blocks,
                             const std::string& docType,
                             const std::string& partHint = "document",
                             const CheckObserver& obs = {}) const;
private:
    std::map<std::string, std::unique_ptr<IRuleChecker>> detectors_;
    std::vector<Rule> rules_;
    std::vector<std::string> warnings_;
};

}  // namespace proofreader::rules
