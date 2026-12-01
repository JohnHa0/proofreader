#pragma once
#include "proofreader/api/types.h"
#include "rules/blockCheckCache.h"
#include "export/exportCommon.h"
#include "rules/termDictionary.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <map>
#include <algorithm>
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
