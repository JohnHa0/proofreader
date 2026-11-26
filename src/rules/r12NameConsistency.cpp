// R12 名称使用一致性（T4）：两个“一方为另一方前缀”的机构名同时出现时，
// 提示核对是否同一实体（正式名/简称）或不同实体。
// 合法简称、确属不同实体均不算错——仅 suggestion 级提示，绝不自动修改。
#include "detectors.h"
#include "consistency/consistency.h"
#include <set>

namespace proofreader::rules {

namespace {
bool isPrefixName(const std::string& shorter, const std::string& longer) {
    if (shorter.size() < 4 || longer.size() <= shorter.size()) return false;
    return longer.compare(0, shorter.size(), shorter) == 0;
}
}  // namespace

std::vector<Issue> R12NameConsistency::check(const TextBlock& block, const std::vector<TextBlock>& doc) const {
    std::vector<Issue> result;
    auto all = checkDocument(doc);
    for (auto& issue : *all)
        if (issue.anchor.blockId == block.id) result.push_back(std::move(issue));
    return result;
}

std::optional<std::vector<Issue>> R12NameConsistency::checkDocument(const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    const auto mentions = consistency::extractOrgMentions(doc);
    // 各名称首次出现位置（按文档顺序）
    std::set<std::string> seen;
    std::vector<std::pair<std::string, size_t>> firstPos;  // (名称, 首次序号)
    for (size_t i = 0; i < mentions.size(); ++i) {
        if (!seen.count(mentions[i].name)) {
            seen.insert(mentions[i].name);
            firstPos.emplace_back(mentions[i].name, i);
        }
    }
    std::set<std::string> reported;  // (块id|span|名称) 去重
    for (size_t i = 0; i < mentions.size(); ++i) {
        const auto& m = mentions[i];
        for (const auto& [other, firstIdx] : firstPos) {
            if (other == m.name) continue;
            const std::string* shorter = &m.name;
            const std::string* longer = &other;
            if (m.name.size() > other.size()) {
                shorter = &other;
                longer = &m.name;
            }
            if (!isPrefixName(*shorter, *longer)) continue;
            if (firstIdx >= i) continue;  // 对方更晚出现，不在本提示范围
            const std::string key =
                m.blockId + "|" + std::to_string(m.startCp) + "|" + m.name;
            if (reported.count(key)) continue;
            reported.insert(key);
            Issue issue;
            issue.category = "consistency";
            issue.severity = "suggestion";
            issue.fixKind = FixKind::ReviewOnly;
            issue.anchor.blockId = m.blockId;
            issue.anchor.span = {m.startCp, m.endCp};
            issue.original = m.name;
            issue.suggestion = "";
            issue.advisoryHint = (m.name == *shorter)
                ? ("核对是否统一为“" + *longer + "”")
                : ("核对是否与前文“" + *shorter + "”为同一实体");
            issue.explanation =
                "名称“" + other + "”与“" + m.name +
                "”同时出现（一方为另一方前缀），请核对是否为同一实体的"
                "正式名与简称（合法简称或不同实体不算错）";
            out.push_back(std::move(issue));
        }
    }
    return out;
}

}  // namespace proofreader::rules
