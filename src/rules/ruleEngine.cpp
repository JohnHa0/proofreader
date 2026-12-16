// 规则引擎实现
#include "ruleEngine.h"
#include <algorithm>
#include <map>
#include <tuple>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>

namespace proofreader::rules {

namespace {
int severityRank(const std::string& s) {
    if (s == "error") return 3;
    if (s == "warning") return 2;
    if (s == "suggestion") return 1;
    return 0;
}
}  // namespace

std::vector<Issue> IssueAggregator::aggregate(std::vector<Issue> issues) {
    // 1) 按文档块序稳定排序：块序由调用方保证（issues 已按块序产生），
    //    这里按 (blockId 出现序不可知) → 使用插入序索引保持块序，再按 startCp。
    std::vector<size_t> order(issues.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const Issue& x = issues[a];
        const Issue& y = issues[b];
        if (x.anchor.blockId != y.anchor.blockId)
            return x.anchor.blockId < y.anchor.blockId;
        if (x.anchor.span.startCp != y.anchor.span.startCp)
            return x.anchor.span.startCp < y.anchor.span.startCp;
        return x.sourceId < y.sourceId;
    });
    std::vector<Issue> out;
    out.reserve(issues.size());
    using Key = std::tuple<std::string, std::string, std::string,
                           uint32_t, uint32_t, std::string>;
    std::map<Key, size_t> seen;
    for (size_t idx : order) {
        Issue it = std::move(issues[idx]);
        Key key{it.anchor.part, it.anchor.blockId, it.sourceId,
                it.anchor.span.startCp, it.anchor.span.endCp, it.original};
        const auto found = seen.find(key);
        if (found != seen.end()) {
            auto& prev = out[found->second];
            if (severityRank(it.severity) > severityRank(prev.severity))
                prev.severity = std::move(it.severity);
        } else {
            seen.emplace(std::move(key), out.size());
            out.push_back(std::move(it));
        }
    }
    return out;
}

void RuleEngine::registerDetector(std::unique_ptr<IRuleChecker> det) {
    const std::string id = det->ruleId();
    if (detectors_.count(id)) {
        warnings_.push_back("检测器重复注册，忽略：" + id);
        return;
    }
    detectors_[id] = std::move(det);
}

void RuleEngine::loadRules(const RulePack& pack) {
    for (const auto& w : pack.warnings) warnings_.push_back(w);
    for (const auto& r : pack.rules) {
        if (!detectors_.count(r.detector)) {
            warnings_.push_back("规则 " + r.ruleId + " 无已注册检测器（detector=" +
                                r.detector + "），跳过");
            continue;
        }
        rules_.push_back(r);
    }
}

std::vector<Issue> RuleEngine::check(const std::vector<TextBlock>& blocks,
                                     const std::string& docType,
                                     const std::string& partHint,
                                     const CheckObserver& obs) const {
    std::vector<Issue> all;
    const int blockTotal = static_cast<int>(blocks.size());
    int ruleIdx = 0;
    const int ruleTotal = static_cast<int>(rules_.size());
    for (const auto& rule : rules_) {
        if (!rule.enabled) { ++ruleIdx; continue; }
        auto dit = detectors_.find(rule.detector);
        if (dit == detectors_.end()) { ++ruleIdx; continue; }
        const IRuleChecker& det = *dit->second;
        if (!rule.appliesToDocType(docType)) { ++ruleIdx; continue; }
        if (obs.shouldCancel && obs.shouldCancel()) return {};
        auto documentIssues = det.checkDocument(blocks);
        std::map<std::string, std::vector<Issue>> byBlock;
        if (documentIssues)
            for (auto& issue : *documentIssues) byBlock[issue.anchor.blockId].push_back(std::move(issue));
        int blockIdx = 0;
        for (const auto& block : blocks) {
            if (obs.shouldCancel && obs.shouldCancel()) return {};  // 请求取消：尽快返回
            if (obs.onProgress)
                obs.onProgress(ruleIdx, ruleTotal, blockIdx, blockTotal);
            ++blockIdx;
            if (!rule.appliesToScope(block.role)) continue;
            std::vector<Issue> detected;
            if (documentIssues) detected = std::move(byBlock[block.id]);
            else if (obs.cache && det.blockLocal()) {
                const QJsonArray fields{QString::fromStdString(obs.cacheNamespace), QString::fromStdString(rule.detector),
                    QString::fromStdString(rule.version), QString::fromStdString(block.role), QString::fromStdString(block.textUtf8)};
                const auto key = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(fields).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
                auto cached = obs.cache->get(key);
                if (cached) { detected = std::move(*cached); if (obs.cacheHits) ++*obs.cacheHits; }
                else {
                    detected = det.check(block, blocks);
                    obs.cache->put(key, detected);
                    if (obs.cacheMisses) ++*obs.cacheMisses;
                }
            } else detected = det.check(block, blocks);
            for (Issue issue : detected) {
                // 引擎统一补全可追溯元信息
                issue.anchor.blockId = block.id;
                issue.anchor.part = partHint;
                if (issue.category.empty()) issue.category = rule.category;
                if (rule.severityOverridden || issue.severity.empty())
                    issue.severity = rule.severity;
                issue.sourceKind = "rule";
                issue.sourceId = rule.ruleId;
                issue.sourceVersion = rule.version;
                if (rule.sourceTitle.empty() && rule.sourceClause.empty())
                    issue.evidence = rule.sourceType;
                else {
                    issue.evidence = rule.sourceType + "：" + rule.sourceTitle;
                    if (!rule.sourceClause.empty()) issue.evidence += " " + rule.sourceClause;
                }
                issue.safeToOfferApply =
                    rule.autofixSafe && !issue.suppressAutoApply &&
                    (issue.fixKind != FixKind::ReviewOnly) &&
                    (issue.fixKind == FixKind::Delete || !issue.suggestion.empty());
                issue.id = rule.ruleId + "#" + block.id + "#" +
                           std::to_string(issue.anchor.span.startCp);
                all.push_back(std::move(issue));
            }
        }
        ++ruleIdx;
    }
    auto result = IssueAggregator::aggregate(std::move(all));
    // Prefer an existing concrete wording correction to a generic expression
    // proposal on the same text, so accepting a group cannot apply both.
    std::map<std::string, std::vector<Span>> concreteWording;
    for (const auto& issue : result)
        if ((issue.sourceId == "SPELL.CHINESE" || issue.sourceId == "OFFICIAL.WORDING") && issue.fixKind != FixKind::ReviewOnly)
            concreteWording[issue.anchor.blockId].push_back(issue.anchor.span);
    result.erase(std::remove_if(result.begin(), result.end(), [&](const auto& issue) {
        if (issue.sourceId != "LANG.EXPRESSION" || issue.fixKind == FixKind::ReviewOnly) return false;
        const auto found = concreteWording.find(issue.anchor.blockId);
        return found != concreteWording.end() && std::any_of(found->second.begin(), found->second.end(), [&](const auto& span) {
            return issue.anchor.span.startCp < span.endCp && span.startCp < issue.anchor.span.endCp;
        });
    }), result.end());
    std::map<std::string, size_t> blockOrder;
    for (size_t i = 0; i < blocks.size(); ++i) blockOrder[blocks[i].id] = i;
    std::stable_sort(result.begin(), result.end(), [&](const Issue& a, const Issue& b) {
        return std::make_tuple(blockOrder.at(a.anchor.blockId), a.anchor.span.startCp, a.sourceId)
             < std::make_tuple(blockOrder.at(b.anchor.blockId), b.anchor.span.startCp, b.sourceId);
    });
    return result;
}

}  // namespace proofreader::rules
