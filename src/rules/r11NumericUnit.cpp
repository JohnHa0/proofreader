// R11 数字与单位一致性（T4）：同一 主体+指标+期间+单位 下数值不一致时提示人工核对。
// 可比性护栏：主体/指标/期间/单位 全部齐备且相等才比较；任一缺失则不提示（保守）。
// 口径归一：万元×1e4、亿元×1e8、千元×1e3；“10万元”与“100000元”视为一致。
// 仅提示（review_required），绝不自动修改（autofix_safe=false）；无网络请求。
#include "detectors.h"
#include "consistency/consistency.h"
#include <cmath>
#include <map>
#include <tuple>
#include <algorithm>

namespace proofreader::rules {

std::vector<Issue> R11NumericUnit::check(const TextBlock& block, const std::vector<TextBlock>& doc) const {
    std::vector<Issue> result;
    auto all = checkDocument(doc);
    for (auto& issue : *all)
        if (issue.anchor.blockId == block.id) result.push_back(std::move(issue));
    return result;
}

std::optional<std::vector<Issue>> R11NumericUnit::checkDocument(const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    const auto facts = consistency::extractNumericFacts(doc);
    using Key = std::tuple<std::string, std::string, std::string, std::string>;
    std::map<Key, const consistency::NumericFact*> first;
    for (const auto& fact : facts) {
        if (fact.subject.empty() || fact.indicator.empty() || fact.period.empty()) continue;
        Key key{fact.subject, fact.indicator, fact.period, fact.dimension};
        auto inserted = first.emplace(key, &fact);
        if (inserted.second) continue;
        const auto& previous = *inserted.first->second;
        const double scale = std::max({1.0, std::fabs(previous.value), std::fabs(fact.value)});
        if (std::fabs(previous.value - fact.value) <= 1e-9 * scale) continue;
        Issue issue;
        issue.category = "consistency";
        issue.severity = "warning";
        issue.fixKind = FixKind::ReviewOnly;
        issue.anchor.blockId = fact.blockId;
        issue.anchor.span = {fact.startCp, fact.endCp};
        issue.original = fact.original;
        issue.advisoryHint = "核对前后文数值（前文为“" + previous.original + "”）";
        issue.explanation = "同一主体/指标/期间（" + fact.subject + " " + fact.indicator + " " + fact.period +
            "）数值不一致：前文为“" + previous.original + "”，此处为“" + fact.original +
            "”，请核对统计口径与数值。前文位置：" + previous.blockId;
        out.push_back(std::move(issue));
    }
    return out;
}

}  // namespace proofreader::rules
