#pragma once
#include "proofreader/api/types.h"
#include "rules/blockCheckCache.h"
#include "export/exportCommon.h"
#include "rules/termDictionary.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <map>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
namespace proofreader::inference {
// Protect declared names, accepted abbreviations and explicit user words. Old
// names remain available to the terminology rule instead of suppressing it.
inline rules::TermDictionary modelProtectionDictionary(const rules::TermDictionary& terms,
                                                       const std::vector<std::string>& words) {
    auto entries = terms.entries();
    for (auto& entry : entries) {
        auto& variants = entry.variants;
        variants.erase(std::remove_if(variants.begin(), variants.end(), [](const auto& variant) {
            return variant.status == "historical" || variant.status == "forbidden";
        }), variants.end());
        if (std::none_of(variants.begin(), variants.end(), [&](const auto& variant) { return variant.name == entry.canonical; }))
            variants.push_back({entry.canonical, "protected", {}, {}});
    }
    for (const auto& word : words) {
        if (!word.empty()) entries.push_back({"user-word", word, {}, {{word, "protected", {}, {}}}});
    }
    return rules::TermDictionary::load(rules::TermDictionary::toJson(entries));
}

// 用户显式保护词与词典 protected 项：屏蔽中文字词规则（R13/R17/R19/R21）与专名模糊检错的同类误报
inline rules::TermDictionary explicitUserProtectionDictionary(const rules::TermDictionary& terms,
                                                              const std::vector<std::string>& words) {
    std::vector<rules::TermEntry> entries;
    for (const auto& entry : terms.entries()) {
        std::vector<rules::TermVariant> pvars;
        for (const auto& v : entry.variants) {
            if (v.status == "protected" && !v.name.empty()) pvars.push_back(v);
        }
        if (!pvars.empty()) {
            entries.push_back({entry.id, entry.canonical, {}, std::move(pvars)});
        }
    }
    for (const auto& word : words) {
        if (!word.empty()) entries.push_back({"user-word", word, {}, {{word, "protected", {}, {}}}});
    }
    return rules::TermDictionary::load(rules::TermDictionary::toJson(entries));
}

inline bool overlapsProtectedTerm(const Issue& issue, const std::vector<rules::TermDictionary::Match>& matches) {
    return std::any_of(matches.begin(), matches.end(), [&](const auto& match) {
        return issue.anchor.span.startCp < match.endCp && match.startCp < issue.anchor.span.endCp;
    });
}

inline void protectExpressionIssues(const std::vector<TextBlock>& blocks, std::vector<Issue>& issues,
                                    const rules::TermDictionary& protection,
                                    const rules::TermDictionary* explicitUserProtection = nullptr) {
    std::map<std::string, std::vector<rules::TermDictionary::Match>> matches;
    std::map<std::string, std::vector<rules::TermDictionary::Match>> explicitMatches;
    std::set<std::string> relevantExpr;
    std::set<std::string> relevantExplicit;

    auto isUserSuppressibleRule = [](const Issue& iss) {
        if (iss.fixKind == FixKind::ReviewOnly) return false;
        return iss.sourceId == "SPELL.CHINESE" ||
               iss.sourceId == "OFFICIAL.WORDING" ||
               iss.sourceId == "CHAR.TRADITIONAL_NORM" ||
               iss.sourceId == "LANG.EXPRESSION" ||
               (iss.sourceId == "TERM.PROPER_NAME" && iss.suppressAutoApply);
    };

    for (const auto& issue : issues) {
        if (issue.sourceId == "LANG.EXPRESSION" && issue.fixKind != FixKind::ReviewOnly) {
            relevantExpr.insert(issue.anchor.blockId);
        }
        if (explicitUserProtection && isUserSuppressibleRule(issue)) {
            relevantExplicit.insert(issue.anchor.blockId);
        }
    }
    for (const auto& block : blocks) {
        if (relevantExpr.count(block.id)) matches[block.id] = protection.match(block.textUtf8, false);
        if (explicitUserProtection && relevantExplicit.count(block.id)) {
            explicitMatches[block.id] = explicitUserProtection->match(block.textUtf8, false);
        }
    }
    issues.erase(std::remove_if(issues.begin(), issues.end(), [&](const auto& issue) {
        if (issue.sourceId == "LANG.EXPRESSION" && issue.fixKind != FixKind::ReviewOnly &&
            overlapsProtectedTerm(issue, matches[issue.anchor.blockId])) {
            return true;
        }
        if (explicitUserProtection && isUserSuppressibleRule(issue) &&
            overlapsProtectedTerm(issue, explicitMatches[issue.anchor.blockId])) {
            return true;
        }
        return false;
    }), issues.end());
}

// Rules identify explicit phrase/sentence relationships; a small general MLM
// adds a contextual preference. It does not veto findings or invent sentences.
inline int refineExpressionIssues(ICscBackend& context, const std::vector<TextBlock>& blocks,
        std::vector<Issue>& issues, rules::BlockCheckCache* cache, const std::string& resourceKey,
        const std::function<bool()>& shouldCancel = {}) {
    std::map<std::string, std::vector<size_t>> grouped;
    for (size_t i = 0; i < issues.size(); ++i)
        if (issues[i].sourceId == "LANG.EXPRESSION" && issues[i].fixKind != FixKind::ReviewOnly)
            grouped[issues[i].anchor.blockId].push_back(i);
    int scored = 0;
    for (const auto& block : blocks) {
        const auto group = grouped.find(block.id);
        if (group == grouped.end()) continue;
        if (shouldCancel && shouldCancel()) return scored;
        QJsonArray fields{QString::fromStdString(resourceKey), QString::fromStdString(block.id), QString::fromStdString(block.textUtf8)};
        std::vector<Issue> candidates;
        for (const auto index : group->second) {
            const auto& issue = issues[index];
            candidates.push_back(issue);
            fields.append(QJsonArray{QString::fromStdString(issue.id), QString::fromStdString(issue.anchor.part),
                static_cast<int>(issue.anchor.span.startCp), static_cast<int>(issue.anchor.span.endCp),
                QString::fromStdString(issue.original), QString::fromStdString(issue.suggestion),
                QString::fromStdString(issue.sourceVersion), QString::fromStdString(issue.severity),
                QString::fromStdString(issue.explanation)});
        }
        const auto key = QString::fromStdString("expression:" + exporter::sha256Hex(QJsonDocument(fields).toJson(QJsonDocument::Compact).toStdString()));
        auto cached = cache ? cache->get(key) : std::nullopt;
        if (cached) candidates = std::move(*cached);
        else {
            for (auto& issue : candidates) {
                if (shouldCancel && shouldCancel()) return scored;
                const auto score = context.replacementLogRatio(block, issue);
                if (!score) continue;
                ++scored;
                issue.evidence += "; context=" + context.modelId() + "@" + context.modelVersion() + "; mean_log_ratio=" + std::to_string(*score);
                const auto proposal = issue.fixKind == FixKind::Delete ? "删除“" + issue.original + "”" : "“" + issue.suggestion + "”";
                issue.explanation += *score > 0
                    ? "；上下文模型更倾向" + proposal + "，请结合文意确认"
                    : "；上下文模型未支持该改动，可保留原文并结合文意判断";
            }
            if (cache && context.available()) cache->put(key, candidates);
        }
        for (size_t i = 0; i < group->second.size(); ++i) issues[group->second[i]] = std::move(candidates[i]);
        if (!context.available()) return scored;
    }
    return scored;
}
// Whole document is the default. Faster scope is explicit and includes neighbor blocks.
inline std::vector<bool> modelBlockSelection(const std::vector<TextBlock>& blocks,
                                             const std::vector<Issue>& issues, bool suspectOnly) {
    std::vector<bool> selected(blocks.size(), !suspectOnly);
    if (!suspectOnly) return selected;
    std::map<std::string, size_t> positions;
    for (size_t i = 0; i < blocks.size(); ++i) positions[blocks[i].id] = i;
    for (const auto& issue : issues) {
        if (issue.category == "structure" || issue.category == "consistency") continue;
        const auto found = positions.find(issue.anchor.blockId);
        if (found == positions.end()) continue;
        const size_t i = found->second;
        selected[i] = true;
        if (i > 0) selected[i - 1] = true;
        if (i + 1 < blocks.size()) selected[i + 1] = true;
    }
    return selected;
}

inline std::vector<Issue> verifyCscCandidatesWithContext(
        const std::vector<Issue>& rawCandidates,
        const TextBlock& block,
        ICscBackend* contextBackend,
        const std::string& accuracyProfile = "balanced") {
    std::vector<Issue> kept;
    kept.reserve(rawCandidates.size());
    const bool hasCtx = (contextBackend && contextBackend->available());
    const bool strict = (accuracyProfile == "precision_guard");
    const bool explore = (accuracyProfile == "recall_explore");

    auto parseProbTag = [](const std::string& ev) -> double {
        const auto p = ev.find("csc_prob=");
        if (p == std::string::npos) return 0.85;
        return std::strtod(ev.c_str() + p + 9, nullptr);
    };

    for (const auto& cand : rawCandidates) {
        const bool needsConfirm = (cand.evidence.find("needs_mlm_confirm=1") != std::string::npos);
        const bool isExt = (cand.evidence.find("tier=ext") != std::string::npos);
        const bool isPair = (cand.evidence.find("local-csc-pair") != std::string::npos);
        if (!hasCtx) {
            if (!needsConfirm) kept.push_back(cand);
            continue;
        }
        const auto gainOpt = contextBackend->replacementLogRatio(block, cand);
        if (!gainOpt.has_value()) {
            if (!needsConfirm) kept.push_back(cand);
            continue;
        }
        const double gain = *gainOpt;
        const double cscProb = parseProbTag(cand.evidence);

        if (needsConfirm) {
            // Extended 边缘混淆对只需 MLM 正向背书（> 0.35~1.2）；低置信救援项需明确正向增益
            double reqGain = 1.6;
            if (isExt) {
                reqGain = strict ? 1.10 : (explore ? 0.15 : 0.45);
            } else if (isPair) {
                reqGain = strict ? 1.80 : (explore ? 0.90 : 1.35);
            } else if (cscProb >= 0.85) {
                // 已过 0.85 的结构助词（的/地/得），只要无偏语言模型认可新字优于原字即可放行
                reqGain = strict ? 0.60 : 0.15;
            } else {
                reqGain = strict ? 2.60 : (explore ? 1.50 : 2.05);
            }
            if (gain < reqGain) continue;
        } else {
            // 已过主模型高置信门槛的核心同音候选：仅在无偏语言模型显著倾向保留原字时才否决（避免同句多错点互扰误杀）
            double vetoFloor = strict ? -0.90 : (explore ? -2.60 : -1.80);
            if (isExt) {
                vetoFloor = strict ? 0.35 : (explore ? -0.60 : -0.10);
            } else if (cscProb >= 0.94) {
                vetoFloor = strict ? -1.80 : -3.00;
            }
            if (gain < vetoFloor) continue;
        }

        Issue verified = cand;
        char tagBuf[128];
        std::snprintf(tagBuf, sizeof(tagBuf), "; context_mlm=%s; mlm_gain=%.2f",
                      contextBackend->modelId().c_str(), gain);
        verified.evidence += tagBuf;
        if (gain >= 1.2) {
            char expBuf[96];
            std::snprintf(expBuf, sizeof(expBuf), "；上下文模型双向复核支持（增益 +%.1f）", gain);
            verified.explanation += expBuf;
        }
        kept.push_back(std::move(verified));
    }
    return kept;
}

inline std::vector<Issue> cachedModelSuggestions(ICscBackend& backend, const TextBlock& block,
        rules::BlockCheckCache* cache, const std::string& resourceKey, int* hits = nullptr,
        ICscBackend* contextBackend = nullptr, const std::string& accuracyProfile = "balanced") {
    const std::string ctxId = (contextBackend && contextBackend->available()) ? contextBackend->modelId() : "";
    const QJsonArray fields{QString::fromStdString(resourceKey), QString::fromStdString(backend.modelId()),
        QString::fromStdString(backend.modelVersion()), QString::fromStdString(ctxId),
        QString::fromStdString(accuracyProfile), QString::fromStdString(block.id),
        QString::fromStdString(block.role), QString::fromStdString(block.textUtf8), block.readOnly, block.unsupportedForPatch};
    const auto key = QString::fromStdString(exporter::sha256Hex(QJsonDocument(fields).toJson(QJsonDocument::Compact).toStdString()));
    if (cache) {
        auto result = cache->get(key);
        if (result) { if (hits) ++*hits; return std::move(*result); }
    }
    auto raw = backend.suggest(block);
    auto result = verifyCscCandidatesWithContext(raw, block, contextBackend, accuracyProfile);
    if (cache && backend.available()) cache->put(key, result);
    return result;
}
}
