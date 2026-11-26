// R11 数字与单位一致性（T4）：同一 主体+指标+期间+单位 下数值不一致时提示人工核对。
// 可比性护栏：主体/指标/期间/单位 全部齐备且相等才比较；任一缺失则不提示（保守）。
// 口径归一：万元×1e4、亿元×1e8、千元×1e3；“10万元”与“100000元”视为一致。
// 仅提示（review_required），绝不自动修改（autofix_safe=false）；无网络请求。
#include "detectors.h"
#include "consistency/consistency.h"
#include <cmath>
#include <set>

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
    std::set<size_t> flagged;  // 第二次出现的事实索引（每个最多提示一次）
    for (size_t i = 0; i < facts.size(); ++i) {
        if (flagged.count(i)) continue;
        for (size_t j = i + 1; j < facts.size(); ++j) {
            const auto& a = facts[i];
            const auto& b = facts[j];
            if (a.subject.empty() || a.indicator.empty() || a.period.empty() ||
                a.unit.empty())
                continue;  // 可比性护栏：任一维度缺失则不比
            if (a.subject != b.subject || a.indicator != b.indicator ||
                a.period != b.period || a.unit != b.unit)
                continue;
            const double scale = a.value == 0.0 ? 1.0 : std::fabs(a.value);
            if (std::fabs(a.value - b.value) > 1e-9 * scale) {
                {
                    Issue issue;
                    issue.category = "consistency";
                    issue.severity = "warning";
                    issue.fixKind = FixKind::ReviewOnly;
                    issue.anchor.blockId = b.blockId;
                    issue.anchor.span = {b.startCp, b.endCp};
                    issue.original = b.surface + b.unit;
                    issue.suggestion = "";
                    issue.advisoryHint = "核对前后文数值（前文为“" + a.surface + a.unit + "”）";
                    issue.explanation =
                        "同一主体/指标/期间（" + a.subject + " " + a.indicator +
                        " " + a.period + "）数值不一致：前文为“" + a.surface + a.unit +
                        "”，此处为“" + b.surface + b.unit +
                        "”，请核对哪个正确（review_required；口径确属不同则忽略）";
                    out.push_back(std::move(issue));
                }
                flagged.insert(j);
                break;  // 每个后出现事实只提示一次
            }
        }
    }
    return out;
}

}  // namespace proofreader::rules
