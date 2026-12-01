#pragma once
#include "proofreader/api/types.h"
#include "rules/blockCheckCache.h"
#include "export/exportCommon.h"
#include "rules/termDictionary.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <map>
#include <algorithm>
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
            return variant.status == "historical";
        }), variants.end());
        if (std::none_of(variants.begin(), variants.end(), [&](const auto& variant) { return variant.name == entry.canonical; }))
            variants.push_back({entry.canonical, "protected", {}, {}});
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
                                    const rules::TermDictionary& protection) {
    std::map<std::string, std::vector<rules::TermDictionary::Match>> matches;
    std::set<std::string> relevant;
    for (const auto& issue : issues)
        if (issue.sourceId == "LANG.EXPRESSION" && issue.fixKind != FixKind::ReviewOnly) relevant.insert(issue.anchor.blockId);
    for (const auto& block : blocks)
        if (relevant.count(block.id)) matches[block.id] = protection.match(block.textUtf8, false);
    issues.erase(std::remove_if(issues.begin(), issues.end(), [&](const auto& issue) {
        return issue.sourceId == "LANG.EXPRESSION" && issue.fixKind != FixKind::ReviewOnly &&
            overlapsProtectedTerm(issue, matches[issue.anchor.blockId]);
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

inline std::vector<Issue> cachedModelSuggestions(ICscBackend& backend, const TextBlock& block,
        rules::BlockCheckCache* cache, const std::string& resourceKey, int* hits = nullptr) {
    const QJsonArray fields{QString::fromStdString(resourceKey), QString::fromStdString(backend.modelId()),
        QString::fromStdString(backend.modelVersion()), QString::fromStdString(block.id),
        QString::fromStdString(block.role), QString::fromStdString(block.textUtf8), block.readOnly, block.unsupportedForPatch};
    const auto key = QString::fromStdString(exporter::sha256Hex(QJsonDocument(fields).toJson(QJsonDocument::Compact).toStdString()));
    if (cache) {
        auto result = cache->get(key);
        if (result) { if (hits) ++*hits; return std::move(*result); }
    }
    auto result = backend.suggest(block);
    if (cache && backend.available()) cache->put(key, result);
    return result;
}
}
