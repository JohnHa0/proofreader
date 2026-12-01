#pragma once
#include "proofreader/api/types.h"
#include "rules/blockCheckCache.h"
#include "export/exportCommon.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <map>
namespace proofreader::inference {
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
    if (cache) cache->put(key, result);
    return result;
}
}
