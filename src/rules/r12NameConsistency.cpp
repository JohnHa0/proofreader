// R12 名称使用一致性（T4）：两个“一方为另一方前缀”的机构名同时出现时，
// 提示核对是否同一实体（正式名/简称）或不同实体。
// 合法简称、确属不同实体均不算错——仅 suggestion 级提示，绝不自动修改。
#include "detectors.h"
#include "consistency/consistency.h"
#include <map>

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
    std::map<std::string, size_t> firstPos;
    for (size_t i = 0; i < mentions.size(); ++i) firstPos.emplace(mentions[i].name, i);
    for (size_t i = 0; i < mentions.size(); ++i) {
        const auto& m = mentions[i];
        const std::pair<const std::string, size_t>* match = nullptr;
        // All earlier shorter prefixes, then earlier longer names with this prefix.
        const unicode::TextIndex index(m.name);
        for (uint32_t n = 2; n < index.size(); ++n) {
            auto found = firstPos.find(index.slice(0, n));
            if (found != firstPos.end() && found->second < i && (!match || found->second < match->second)) match = &*found;
        }
        for (auto it = firstPos.upper_bound(m.name); it != firstPos.end() && isPrefixName(m.name, it->first); ++it)
            if (it->second < i && (!match || it->second < match->second)) match = &*it;
        if (!match) continue;
        Issue issue;
        issue.category = "consistency";
        issue.severity = "suggestion";
        issue.fixKind = FixKind::ReviewOnly;
        issue.anchor.blockId = m.blockId;
        issue.anchor.span = {m.startCp, m.endCp};
        issue.original = m.name;
        issue.advisoryHint = "核对与前文“" + match->first + "”是否为同一实体";
        issue.explanation = "名称“" + match->first + "”与“" + m.name +
            "”同时出现（一方为另一方前缀），请核对正式名与简称。合法简称或不同实体不算错；前文位置：" + mentions[match->second].blockId;
        out.push_back(std::move(issue));
    }
    return out;
}

}  // namespace proofreader::rules
