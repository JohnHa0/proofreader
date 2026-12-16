#include "export/reportSarif.h"

#include "common/unicode.h"
#include "export/reportJson.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <map>
#include <unordered_map>

namespace proofreader::exporter {

namespace {

QString sarifLevel(const std::string& sev) {
    if (sev == "error") return QStringLiteral("error");
    if (sev == "warning") return QStringLiteral("warning");
    return QStringLiteral("note");
}

struct LineColPos {
    int startLine = 1;
    int startCol = 1;
    int endLine = 1;
    int endCol = 2;
};

LineColPos computeTxtLineCol(const DocumentSnapshot& snap, const Issue& iss) {
    LineColPos pos;
    const auto startIt = snap.textBlockStartsU16.find(iss.anchor.blockId);
    if (startIt == snap.textBlockStartsU16.end()) return pos;

    const TextBlock* targetBlk = nullptr;
    for (const auto& b : snap.blocks) {
        if (b.id == iss.anchor.blockId) { targetBlk = &b; break; }
    }
    if (!targetBlk) return pos;

    const QString fullQ = QString::fromUtf8(snap.textUtf8.data(), static_cast<int>(snap.textUtf8.size()));
    const int blkBaseU16 = startIt->second;
    const int relStartU16 = QString::fromStdString(
        unicode::sliceCp(targetBlk->textUtf8, 0, iss.anchor.span.startCp)).size();
    const int relEndU16 = QString::fromStdString(
        unicode::sliceCp(targetBlk->textUtf8, 0, iss.anchor.span.endCp)).size();
    const int absStart = std::clamp(blkBaseU16 + relStartU16, 0, fullQ.size());
    const int absEnd = std::clamp(blkBaseU16 + relEndU16, absStart, fullQ.size());

    auto calcAt = [&](int idxU16) -> std::pair<int, int> {
        int line = 1;
        int col = 1;
        for (int i = 0; i < idxU16 && i < fullQ.size(); ++i) {
            if (fullQ[i] == QLatin1Char('\n')) {
                ++line;
                col = 1;
            } else if (fullQ[i] != QLatin1Char('\r')) {
                ++col;
            }
        }
        return {line, col};
    };

    const auto [sl, sc] = calcAt(absStart);
    const auto [el, ec] = calcAt(absEnd);
    pos.startLine = sl;
    pos.startCol = sc;
    pos.endLine = el;
    pos.endCol = std::max(ec, sc + 1);
    return pos;
}

}  // namespace

std::string renderSarifReport(const ReportMeta& meta,
                              const DocumentSnapshot& snap,
                              const std::vector<Issue>& issues) {
    QJsonObject driver;
    driver[QStringLiteral("name")] = QStringLiteral("proofreader");
    driver[QStringLiteral("version")] = QString::fromStdString(meta.softwareVersion);
    driver[QStringLiteral("informationUri")] = QStringLiteral("https://localhost/proofreader-offline");

    // 汇总本次触发的规则元数据表（reportingDescriptor）
    std::map<std::string, size_t> ruleIndexById;
    QJsonArray rulesArr;
    for (const auto& iss : issues) {
        const std::string rid = iss.sourceId.empty() ? iss.category : iss.sourceId;
        if (ruleIndexById.count(rid)) continue;
        ruleIndexById[rid] = static_cast<size_t>(rulesArr.size());

        QJsonObject desc;
        desc[QStringLiteral("id")] = QString::fromStdString(rid);
        QJsonObject shortDesc;
        shortDesc[QStringLiteral("text")] = QString::fromStdString(
            iss.explanation.empty() ? rid : iss.explanation);
        desc[QStringLiteral("shortDescription")] = shortDesc;

        QJsonObject defCfg;
        defCfg[QStringLiteral("level")] = sarifLevel(iss.severity);
        desc[QStringLiteral("defaultConfiguration")] = defCfg;

        QJsonObject props;
        props[QStringLiteral("category")] = QString::fromStdString(iss.category);
        props[QStringLiteral("sourceKind")] = QString::fromStdString(iss.sourceKind);
        if (!iss.sourceVersion.empty())
            props[QStringLiteral("sourceVersion")] = QString::fromStdString(iss.sourceVersion);
        desc[QStringLiteral("properties")] = props;
        rulesArr.append(desc);
    }
    driver[QStringLiteral("rules")] = rulesArr;

    std::unordered_map<std::string, int> blockLineNo;
    for (size_t bi = 0; bi < snap.blocks.size(); ++bi) {
        blockLineNo[snap.blocks[bi].id] = static_cast<int>(bi + 1);
    }

    const QString artifactUri = meta.sourcePath.empty()
        ? QStringLiteral("clipboard.txt")
        : QString::fromStdString(meta.sourcePath);

    QJsonArray resultsArr;
    for (const auto& iss : issues) {
        const std::string rid = iss.sourceId.empty() ? iss.category : iss.sourceId;
        QJsonObject res;
        res[QStringLiteral("ruleId")] = QString::fromStdString(rid);
        res[QStringLiteral("ruleIndex")] = static_cast<int>(ruleIndexById[rid]);
        res[QStringLiteral("level")] = sarifLevel(iss.severity);

        QString msg = QString::fromStdString(iss.explanation);
        if (iss.fixKind == FixKind::Replace && !iss.suggestion.empty()) {
            msg += QString::fromUtf8("（建议将“%1”更正为“%2”）")
                       .arg(QString::fromStdString(iss.original),
                            QString::fromStdString(iss.suggestion));
        } else if (iss.fixKind == FixKind::Delete) {
            msg += QString::fromUtf8("（建议删除“%1”）")
                       .arg(QString::fromStdString(iss.original));
        } else if (!iss.advisoryHint.empty()) {
            msg += QString::fromUtf8("（核阅提示：%1）")
                       .arg(QString::fromStdString(iss.advisoryHint));
        }
        QJsonObject msgObj;
        msgObj[QStringLiteral("text")] = msg;
        res[QStringLiteral("message")] = msgObj;

        QJsonObject region;
        if (snap.kind == "txt" && !snap.textBlockStartsU16.empty()) {
            const auto lc = computeTxtLineCol(snap, iss);
            region[QStringLiteral("startLine")] = lc.startLine;
            region[QStringLiteral("startColumn")] = lc.startCol;
            region[QStringLiteral("endLine")] = lc.endLine;
            region[QStringLiteral("endColumn")] = lc.endCol;
        } else {
            const int blkLine = blockLineNo.count(iss.anchor.blockId)
                                    ? blockLineNo[iss.anchor.blockId]
                                    : 1;
            region[QStringLiteral("startLine")] = blkLine;
            region[QStringLiteral("startColumn")] = static_cast<int>(iss.anchor.span.startCp + 1);
            region[QStringLiteral("endLine")] = blkLine;
            region[QStringLiteral("endColumn")] =
                static_cast<int>(std::max(iss.anchor.span.endCp, iss.anchor.span.startCp + 1) + 1);
        }
        QJsonObject snippet;
        snippet[QStringLiteral("text")] = QString::fromStdString(iss.original);
        region[QStringLiteral("snippet")] = snippet;

        QJsonObject artifactLoc;
        artifactLoc[QStringLiteral("uri")] = artifactUri;

        QJsonObject physLoc;
        physLoc[QStringLiteral("artifactLocation")] = artifactLoc;
        physLoc[QStringLiteral("region")] = region;

        QJsonObject loc;
        loc[QStringLiteral("physicalLocation")] = physLoc;
        QJsonArray logicalLocs;
        QJsonObject logicalLoc;
        logicalLoc[QStringLiteral("name")] = QString::fromStdString(iss.anchor.blockId);
        logicalLoc[QStringLiteral("kind")] = QStringLiteral("paragraph");
        logicalLocs.append(logicalLoc);
        loc[QStringLiteral("logicalLocations")] = logicalLocs;

        QJsonArray locsArr;
        locsArr.append(loc);
        res[QStringLiteral("locations")] = locsArr;

        // 提供标准 SARIF fixes 建议（供编辑器与代码审阅系统预览）
        if (iss.fixKind != FixKind::ReviewOnly &&
            (iss.fixKind == FixKind::Delete || !iss.suggestion.empty())) {
            QJsonObject inserted;
            inserted[QStringLiteral("text")] = QString::fromStdString(
                iss.fixKind == FixKind::Delete ? std::string() : iss.suggestion);
            QJsonObject repl;
            repl[QStringLiteral("deletedRegion")] = region;
            repl[QStringLiteral("insertedContent")] = inserted;
            QJsonArray repls;
            repls.append(repl);

            QJsonObject artChange;
            artChange[QStringLiteral("artifactLocation")] = artifactLoc;
            artChange[QStringLiteral("replacements")] = repls;
            QJsonArray changes;
            changes.append(artChange);

            QJsonObject fixDesc;
            fixDesc[QStringLiteral("text")] = iss.fixKind == FixKind::Delete
                ? QString::fromUtf8("删除“%1”").arg(QString::fromStdString(iss.original))
                : QString::fromUtf8("替换为“%1”").arg(QString::fromStdString(iss.suggestion));
            QJsonObject fixObj;
            fixObj[QStringLiteral("description")] = fixDesc;
            fixObj[QStringLiteral("artifactChanges")] = changes;
            QJsonArray fixesArr;
            fixesArr.append(fixObj);
            res[QStringLiteral("fixes")] = fixesArr;
        }

        QJsonObject props;
        props[QStringLiteral("issueId")] = QString::fromStdString(iss.id);
        props[QStringLiteral("safeToOfferApply")] = iss.safeToOfferApply;
        props[QStringLiteral("blockId")] = QString::fromStdString(iss.anchor.blockId);
        res[QStringLiteral("properties")] = props;

        resultsArr.append(res);
    }

    QJsonObject toolObj;
    toolObj[QStringLiteral("driver")] = driver;

    QJsonObject runProps;
    runProps[QStringLiteral("runMode")] = QString::fromStdString(meta.runMode);
    runProps[QStringLiteral("rulesPackVersion")] = QString::fromStdString(meta.rulesPackVersion);
    runProps[QStringLiteral("fileSha256")] = QString::fromStdString(meta.fileSha256);

    QJsonObject runObj;
    runObj[QStringLiteral("tool")] = toolObj;
    runObj[QStringLiteral("results")] = resultsArr;
    runObj[QStringLiteral("columnKind")] = QStringLiteral("unicodeCodePoints");
    runObj[QStringLiteral("properties")] = runProps;

    QJsonArray runsArr;
    runsArr.append(runObj);

    QJsonObject root;
    root[QStringLiteral("$schema")] =
        QStringLiteral("https://json.schemastore.org/sarif-2.1.0.json");
    root[QStringLiteral("version")] = QStringLiteral("2.1.0");
    root[QStringLiteral("runs")] = runsArr;

    return QJsonDocument(root).toJson(QJsonDocument::Indented).toStdString();
}

std::string renderUnifiedDiffReport(const ReportMeta& meta,
                                    const DocumentSnapshot& snap,
                                    const std::vector<Issue>& issues) {
    const std::string label = meta.sourcePath.empty() ? "clipboard.txt" : meta.sourcePath;
    std::unordered_map<std::string, std::vector<const Issue*>> byBlock;
    for (const auto& iss : issues) {
        byBlock[iss.anchor.blockId].push_back(&iss);
    }

    std::string out;
    out += "--- a/" + label + "\n";
    out += "+++ b/" + label + "\n";

    int hunkCount = 0;
    for (size_t bi = 0; bi < snap.blocks.size(); ++bi) {
        const auto& blk = snap.blocks[bi];
        const auto it = byBlock.find(blk.id);
        if (it == byBlock.end() || it->second.empty()) continue;

        auto blkIssues = it->second;
        std::sort(blkIssues.begin(), blkIssues.end(),
                  [](const Issue* a, const Issue* b) {
            if (a->anchor.span.startCp != b->anchor.span.startCp)
                return a->anchor.span.startCp < b->anchor.span.startCp;
            return a->anchor.span.endCp > b->anchor.span.endCp;
        });

        std::vector<const Issue*> autoEdits;
        std::vector<const Issue*> advisories;
        uint32_t lastEndCp = 0;
        const uint32_t blkLenCp = unicode::countCodePoints(blk.textUtf8);
        for (const Issue* iss : blkIssues) {
            const bool canPatch = iss->safeToOfferApply &&
                                  iss->fixKind != FixKind::ReviewOnly &&
                                  (iss->fixKind == FixKind::Delete || !iss->suggestion.empty()) &&
                                  iss->anchor.span.endCp > iss->anchor.span.startCp &&
                                  iss->anchor.span.endCp <= blkLenCp &&
                                  iss->anchor.span.startCp >= lastEndCp;
            if (canPatch) {
                autoEdits.push_back(iss);
                lastEndCp = iss->anchor.span.endCp;
            } else {
                advisories.push_back(iss);
            }
        }

        std::string revised = blk.textUtf8;
        if (!autoEdits.empty()) {
            revised.clear();
            uint32_t curCp = 0;
            for (const Issue* ed : autoEdits) {
                revised += unicode::sliceCp(blk.textUtf8, curCp, ed->anchor.span.startCp);
                if (ed->fixKind == FixKind::Replace) revised += ed->suggestion;
                curCp = ed->anchor.span.endCp;
            }
            revised += unicode::sliceCp(blk.textUtf8, curCp, blkLenCp);
        }

        const int lineNo = static_cast<int>(bi + 1);
        out += "@@ -" + std::to_string(lineNo) + ",1 +" + std::to_string(lineNo) +
               ",1 @@ [" + blk.id + "]\n";
        ++hunkCount;
        if (revised != blk.textUtf8) {
            out += "-" + blk.textUtf8 + "\n";
            out += "+" + revised + "\n";
        } else {
            out += " " + blk.textUtf8 + "\n";
        }
        for (const Issue* adv : advisories) {
            out += "# [待人工确认 " + adv->sourceId + "] “" + adv->original + "”";
            if (adv->fixKind != FixKind::ReviewOnly && !adv->suggestion.empty()) {
                out += " -> 建议：“" + adv->suggestion + "”";
            } else if (!adv->advisoryHint.empty()) {
                out += " (" + adv->advisoryHint + ")";
            }
            out += " — " + adv->explanation + "\n";
        }
    }

    if (hunkCount == 0) {
        out += "# 未检出需要更正或人工核阅的问题。\n";
    }
    return out;
}

}  // namespace proofreader::exporter
