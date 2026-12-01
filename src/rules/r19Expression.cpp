#include "rules/detectors.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QString>
#include <set>
#include "expressionJson.inc"

namespace proofreader::rules {
namespace {
struct Pattern { QRegularExpression expression; QString replacement, explanation; bool reviewOnly; std::string category; };
const std::vector<Pattern>& patterns() {
    static const auto compiled = [] {
        std::vector<Pattern> result;
        for (const auto& value : QJsonDocument::fromJson(kExpressionPatterns).object()["patterns"].toArray()) {
            const auto row = value.toObject();
            result.push_back({QRegularExpression(row["pattern"].toString()), row["replacement"].toString(),
                              row["explanation"].toString(), row["review_only"].toBool(), row["category"].toString("grammar").toStdString()});
        }
        return result;
    }();
    return compiled;
}
}
std::vector<Issue> R19Expression::check(const TextBlock& block, const std::vector<TextBlock>&) const {
    const auto text = QString::fromStdString(block.textUtf8);
    std::vector<uint32_t> offsets(static_cast<size_t>(text.size()) + 1);
    uint32_t cp = 0;
    for (int i = 0; i < text.size(); ++i) {
        offsets[i] = cp;
        if (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) offsets[++i] = cp;
        ++cp;
    }
    offsets[text.size()] = cp;
    std::vector<Issue> result;
    std::set<std::pair<uint32_t, uint32_t>> seen;
    for (const auto& pattern : patterns()) {
        auto matches = pattern.expression.globalMatch(text);
        while (matches.hasNext()) {
            const auto match = matches.next();
            const auto start = offsets[match.capturedStart(1)], end = offsets[match.capturedEnd(1)];
            if (!seen.insert({start, end}).second) continue;
            Issue issue;
            issue.anchor.blockId = block.id;
            issue.anchor.span = {start, end};
            issue.original = match.captured(1).toStdString();
            issue.suggestion = pattern.replacement.toStdString();
            issue.explanation = pattern.explanation.toStdString();
            issue.severity = "suggestion";
            issue.category = pattern.category;
            issue.fixKind = pattern.reviewOnly ? FixKind::ReviewOnly : (issue.suggestion.empty() ? FixKind::Delete : FixKind::Replace);
            issue.advisoryHint = pattern.reviewOnly ? issue.explanation : "表达建议，请结合上下文确认后接受";
            if (pattern.reviewOnly && !issue.suggestion.empty()) {
                issue.advisoryHint += "；可考虑“" + issue.suggestion + "”等表述";
                issue.suggestion.clear();
            }
            issue.safeToOfferApply = false;
            result.push_back(std::move(issue));
        }
    }
    return result;
}
}
