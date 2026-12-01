// R05 日期表达：校验年月日有效性（含闰年），并提示同一日期多种写法。
// 不同年度视为不同日期，绝不硬判错；引用语中的无效日期同样提示。
// 跨写法比较为全文档范围：同一 (年,月,日) 出现不同表面形式时提示统一。
#include "detectors.h"
#include <QRegularExpression>
#include <QString>
#include <map>
#include <tuple>

namespace proofreader::rules {

namespace {
const QRegularExpression& datePattern(const QString& pattern) {
    thread_local std::map<QString, QRegularExpression> expressions;
    return expressions.try_emplace(pattern, pattern).first->second;
}
bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int daysInMonth(int y, int m) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && isLeap(y)) return 29;
    return kDays[m - 1];
}

struct DateOccurrence {
    uint32_t start;
    uint32_t end;
    int y, mo, d;
    bool hasYear;
    std::string form;
};

// 将 UTF-16 下标映射为 codepoint 下标（含代理对的块也能正确换算）
std::vector<uint32_t> buildUtf16ToCpMap(const QString& q) {
    std::vector<uint32_t> map;
    map.reserve(q.size());
    uint32_t cpIndex = 0;
    for (int i = 0; i < q.size(); ++i) {
        const uint16_t u = q.at(i).unicode();
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < q.size()) {
            const uint16_t lo = q.at(i + 1).unicode();
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                map.push_back(cpIndex);
                map.push_back(cpIndex);
                ++cpIndex;
                ++i;
                continue;
            }
        }
        map.push_back(cpIndex);
        ++cpIndex;
    }
    map.push_back(cpIndex);
    return map;
}

std::vector<DateOccurrence> collectDates(const QString& text) {
    std::vector<DateOccurrence> occ;
    const std::vector<uint32_t> cpMap = buildUtf16ToCpMap(text);
    auto toCp = [&](int u16) -> uint32_t {
        if (u16 < 0 || u16 >= int(cpMap.size())) return 0;
        return cpMap[u16];
    };
    auto run = [&](const QRegularExpression& re, bool hasYear) {
        QRegularExpressionMatchIterator it = re.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            DateOccurrence o;
            o.hasYear = hasYear;
            o.y = hasYear ? m.captured(1).toInt() : -1;
            o.mo = m.captured(hasYear ? 2 : 1).toInt();
            o.d = m.captured(hasYear ? 3 : 2).toInt();
            o.start = toCp(m.capturedStart());
            o.end = toCp(m.capturedEnd());
            o.form = m.captured().toStdString();
            occ.push_back(std::move(o));
        }
    };
    run(datePattern(
             QStringLiteral("(?<!\\d)(\\d{4})年(\\d{1,2})月(\\d{1,2})日")),
        true);
    run(datePattern(
             QStringLiteral("(?<!\\d)(\\d{4})[./\\-](\\d{1,2})[./\\-](\\d{1,2})(?!\\d)")),
        true);
    // (?<!\d年)：排除完整年月日中内嵌的“M月D日”（如“2026年13月1日”），避免重复提示
    run(datePattern(QStringLiteral("(?<!\\d年)(?<![\\d./\\-])(\\d{1,2})月(\\d{1,2})日")),
        false);
    return occ;
}
}  // namespace

std::vector<Issue> R05DateExpression::check(const TextBlock& block, const std::vector<TextBlock>& doc) const {
    std::vector<Issue> result;
    auto all = checkDocument(doc);
    for (auto& issue : *all)
        if (issue.anchor.blockId == block.id) result.push_back(std::move(issue));
    return result;
}

std::optional<std::vector<Issue>> R05DateExpression::checkDocument(const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;

    // 全文档第一遍：记录每个 (年,月,日) 的首次出现形式
    std::map<std::tuple<int,int,int>, std::string> firstForm;
    for (const TextBlock& b : doc) {
        const QString text = QString::fromUtf8(b.textUtf8.c_str());
        for (const DateOccurrence& o : collectDates(text)) {
            if (!o.hasYear) continue;
            const auto key = std::make_tuple(o.y, o.mo, o.d);
            if (!firstForm.count(key)) firstForm[key] = o.form;
        }
    }
    // 本块第二遍：有效性 + 跨写法
    for (const auto& block : doc) {
        const QString text = QString::fromUtf8(block.textUtf8.c_str());
        for (const DateOccurrence& o : collectDates(text)) {
            std::string why;
            if (o.mo < 1 || o.mo > 12) {
                why = "不存在的月份";
            } else if (o.hasYear && o.y >= 1000 && o.y <= 9999) {
                if (o.d < 1 || o.d > daysInMonth(o.y, o.mo)) why = "不存在的日期";
            } else if (o.d < 1 || o.d > 31) {
                why = "不存在的日期";
            }
            if (!why.empty()) {
                Issue issue;
                issue.category = "date";
                issue.severity = "error";
                issue.fixKind = FixKind::ReviewOnly;
                issue.anchor.blockId = block.id;
                issue.anchor.span = {o.start, o.end};
                issue.original = o.form;
                issue.suggestion = "";
                issue.advisoryHint = "核实并更正日期";
                issue.explanation = why;
                out.push_back(std::move(issue));
            }
            if (o.hasYear && why.empty()) {
                const auto key = std::make_tuple(o.y, o.mo, o.d);
                const auto it = firstForm.find(key);
                if (it != firstForm.end() && it->second != o.form) {
                    Issue issue;
                    issue.category = "date";
                    issue.severity = "warning";
                    issue.fixKind = FixKind::Replace;
                    issue.anchor.blockId = block.id;
                    issue.anchor.span = {o.start, o.end};
                    issue.original = o.form;
                    issue.suggestion = it->second;
                    issue.explanation = "同一日期存在不同写法，建议统一为“" + it->second + "”";
                    out.push_back(std::move(issue));
                }
            }
        }
        // 无“日”的“YYYY年M月”仅做月份有效性检查
        // (?!日|\d{1,2}日|[./\-]\d)：排除完整日期/点分日期语境，
        // 避免“2026年13月1日”被完整日期与独立月份两条规则重复提示
        thread_local const QRegularExpression re(
            QStringLiteral("(?<!\\d)(\\d{4})年(\\d{1,2})月(?!日|\\d{1,2}日|[./\\-]\\d)"));
        QRegularExpressionMatchIterator it = re.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const int y = m.captured(1).toInt();
            const int mo = m.captured(2).toInt();
            if (mo < 1 || mo > 12) {
                const std::vector<uint32_t> cpMap = buildUtf16ToCpMap(text);
                auto toCp = [&](int u16) -> uint32_t {
                    if (u16 < 0 || u16 >= int(cpMap.size())) return 0;
                    return cpMap[u16];
                };
                Issue issue;
                issue.category = "date";
                issue.severity = "error";
                issue.fixKind = FixKind::ReviewOnly;
                issue.anchor.blockId = block.id;
                issue.anchor.span = {toCp(m.capturedStart()), toCp(m.capturedEnd())};
                issue.original = m.captured().toStdString();
                issue.suggestion = "";
                issue.advisoryHint = "核实并更正月份";
                issue.explanation = "不存在的月份";
                out.push_back(std::move(issue));
            }
        }
    }
    return out;
}

}  // namespace proofreader::rules
