// 导出层公共实现（T6/P3）。完全离线，无网络访问。
#include "export/exportCommon.h"
#include "common/unicode.h"

#include <QCryptographicHash>
#include <QFile>

#include <algorithm>

namespace proofreader::exporter {

std::string sha256Hex(const std::string& bytes) {
    const QByteArray in(bytes.data(), static_cast<qsizetype>(bytes.size()));
    return QCryptographicHash::hash(in, QCryptographicHash::Sha256).toHex()
        .toStdString();
}

std::string fileSha256Hex(const std::string& path) {
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return std::string();
    QCryptographicHash h(QCryptographicHash::Sha256);
    const bool ok = h.addData(&f);
    f.close();
    if (!ok) return std::string();
    return h.result().toHex().toStdString();
}

bool isPatchLocationSafe(const DocumentSnapshot& snap, const Issue& iss) {
    // 块必须存在且非只读/保护区。
    const TextBlock* blk = nullptr;
    for (const auto& b : snap.blocks) {
        if (b.id == iss.anchor.blockId) { blk = &b; break; }
    }
    if (!blk) return false;
    if (blk->readOnly || blk->unsupportedForPatch) return false;
    if (snap.kind == "txt") {
        const auto span = iss.anchor.span;
        return span.endCp > span.startCp && span.endCp <= unicode::countCodePoints(blk->textUtf8) &&
               unicode::sliceCp(blk->textUtf8, span.startCp, span.endCp) == iss.original;
    }
    // 跨度必须落在单一 w:t 内且码点连续（V1 白名单）。
    const SourceMap* map = snap.mapFor(iss.anchor.blockId);
    if (!map || map->empty()) return false;
    const uint32_t s = iss.anchor.span.startCp;
    const uint32_t e = iss.anchor.span.endCp;
    if (e <= s) return false;
    if (map->size() < e) return false;
    const WtPosition p0 = map->at(s);
    for (uint32_t i = s; i < e; ++i) {
        const WtPosition p = map->at(i);
        if (p.part != p0.part || p.wtIndex != p0.wtIndex) return false;
        if (p.cpOffset != p0.cpOffset + (i - s)) return false;
    }
    return true;
}

bool isApplySupported(const DocumentSnapshot& snap, const Issue& iss) {
    if (!iss.safeToOfferApply) return false;
    if (iss.fixKind == FixKind::ReviewOnly) return false;
    if (iss.fixKind == FixKind::Replace && iss.suggestion.empty()) return false;
    return isPatchLocationSafe(snap, iss);
}

std::vector<std::string> collectUncheckedStructures(const DocumentSnapshot& snap) {
    std::vector<std::string> acc;
    for (const auto& b : snap.blocks) {
        for (const auto& n : b.notes) acc.push_back(n);
        if (b.role == "header" || b.role == "footer" || b.role == "footnote")
            acc.push_back(b.role + "：已解析预览，内置规则未覆盖此范围");
    }
    for (const auto& w : snap.warnings) acc.push_back(w);
    std::sort(acc.begin(), acc.end());
    acc.erase(std::unique(acc.begin(), acc.end()), acc.end());
    return acc;
}

}  // namespace proofreader::exporter
