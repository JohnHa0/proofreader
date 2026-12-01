#pragma once
#include "proofreader/api/types.h"
#include <QCache>
#include <QString>
#include <optional>

namespace proofreader::rules {
// Session-owned, worker-thread-only LRU. Cost is measured in KiB, including strings.
class BlockCheckCache {
public:
    explicit BlockCheckCache(int maxKiB = 8192) : entries_(maxKiB) {}
    std::optional<std::vector<Issue>> get(const QString& key) {
        auto* value = entries_.object(key);
        return value ? std::optional<std::vector<Issue>>(*value) : std::nullopt;
    }
    void put(const QString& key, const std::vector<Issue>& issues) {
        size_t bytes = sizeof(issues) + key.size() * 2;
        for (const auto& i : issues) bytes += sizeof(Issue) + i.id.size() + i.original.size() +
            i.suggestion.size() + i.advisoryHint.size() + i.explanation.size() + i.sourceId.size() +
            i.sourceKind.size() + i.sourceVersion.size() + i.evidence.size() + i.anchor.part.size() + i.anchor.blockId.size();
        const size_t cost = 1 + bytes / 1024;
        if (cost <= static_cast<size_t>(entries_.maxCost())) entries_.insert(key, new std::vector<Issue>(issues), static_cast<int>(cost));
    }
    int costKiB() const { return entries_.totalCost(); }
    void clear() { entries_.clear(); }
private:
    QCache<QString, std::vector<Issue>> entries_;
};
}
