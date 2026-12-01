#include "rules/detectors.h"

#include <QDateTime>
#include <set>

namespace proofreader {
namespace rules {

R09Terminology::R09Terminology(TermDictionary dict)
    : dict_(std::move(dict))
{
}

std::vector<Issue> R09Terminology::check(const TextBlock& block, const std::vector<TextBlock>& doc) const
{
    auto all = checkDocument(doc.empty() ? std::vector<TextBlock>{block} : doc);
    std::vector<Issue> filtered;
    for (auto& issue : *all) if (issue.anchor.blockId == block.id) filtered.push_back(std::move(issue));
    return filtered;
}

std::optional<std::vector<Issue>> R09Terminology::checkDocument(const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    if (dict_.empty())
        return out;
    std::set<std::string> seenCanonical;
    for (const auto& block : doc) {
    const auto matches = dict_.match(block.textUtf8);
    for (const auto& m : matches) {
        const TermEntry& e = dict_.entry(m.entryIndex);
        const TermVariant& v = dict_.variant(m.entryIndex, m.variantIndex);
        if (v.name == e.canonical) seenCanonical.insert(e.canonical);
        if (v.status == "abbreviation" && seenCanonical.count(e.canonical)) continue;
        if (v.status == "current" || v.status == "protected")
            continue; // 现行规范名与用户保护词不提示
        Issue iss;
        iss.anchor.blockId = block.id;
        iss.anchor.span = Span{m.startCp, m.endCp};
        iss.original = blockSlice(block, m.startCp, m.endCp);
        iss.suggestion = e.canonical;
        const bool historical = (v.status == "historical");
        QString eff;
        if (!v.validFrom.empty() || !v.validTo.empty()) {
            eff = QString("，规范使用期 %1 至 %2")
                      .arg(v.validFrom.empty() ? QStringLiteral("未注明") : QString::fromUtf8(v.validFrom.c_str()),
                           v.validTo.empty() ? QStringLiteral("未注明") : QString::fromUtf8(v.validTo.c_str()));
        }
        iss.explanation = QString("%1：%2%3，建议核对后使用现规范名称“%4”。词典关联提示，非违规判定。")
                              .arg(historical ? QStringLiteral("历史名称") : QStringLiteral("简称/非规范名称"),
                                   QString::fromUtf8(v.name.c_str()),
                                   eff,
                                   QString::fromUtf8(e.canonical.c_str()))
                              .toStdString();
        if (!e.notes.empty())
            iss.explanation += "（备注：" + e.notes + "）";
        out.push_back(std::move(iss));
    }
    }
    return out;
}

std::unique_ptr<IRuleChecker> makeTermDetector(TermDictionary dict)
{
    return std::unique_ptr<IRuleChecker>(new R09Terminology(std::move(dict)));
}

} // namespace rules
} // namespace proofreader
