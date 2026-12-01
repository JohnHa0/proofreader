// 一致性引擎公共抽取（T4）：机构名提及 / 日期提及 / 数字与单位事实。
// 全部为纯离线启发式（非 NER），只供规则提示，不构成事实判定。
#include "consistency/consistency.h"
#include "common/unicode.h"
#include <QRegularExpression>
#include <QString>

namespace proofreader::consistency {

std::vector<uint32_t> buildUtf16ToCpMap(const QString& text) {
    std::vector<uint32_t> map;
    map.reserve(text.size());
    uint32_t cpIndex = 0;
    for (int i = 0; i < text.size(); ++i) {
        const uint16_t u = text.at(i).unicode();
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < text.size()) {
            const uint16_t lo = text.at(i + 1).unicode();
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
    map.push_back(cpIndex); // terminal boundary for matches ending at the paragraph end
    return map;
}

namespace {

bool isHanU16(uint16_t u) { return u >= 0x4E00 && u <= 0x9FFF; }

// 机构名：2–30 个汉字 + 机构后缀（备选按长度降序，PCRE 取最左最长）
const QRegularExpression& orgRe() {
    static const QRegularExpression re(QStringLiteral(
        "[一-鿿]{2,30}"
        "(?:委员会|人民政府|管理总局|管理局|研究所|研究院|基金会|事务所|出版社|"
        "集团|银行|协会|学会|大学|学院|中心|公司|医院|报社|"
        "总局|局|委|办|司|厅|院|部|社|台|署)"));
    return re;
}

// 句内主体：取句内首个机构名提及
std::string firstOrgInSentence(const QString& sentence) {
    const auto m = orgRe().match(sentence);
    if (!m.hasMatch()) return std::string();
    return m.captured().toStdString();
}

// 指标：数字前紧邻的汉字串（≤8 字），剥离开头的系动词/副词尾巴
std::string indicatorBeforeNumber(const QString& sentence, int u16Pos) {
    int i = u16Pos - 1;
    while (i >= 0 && (sentence.at(i) == ' ' || sentence.at(i) == QChar(0x3000))) --i;
    int end = i + 1;
    while (i >= 0 && isHanU16(sentence.at(i).unicode()) && end - i <= 8) --i;
    QString run = sentence.mid(i + 1, end - (i + 1));
    static const QString kStrip = QStringLiteral("为达约共计是有超近至仅共");
    while (run.length() > 2 && kStrip.contains(run.at(run.length() - 1)))
        run.chop(1);
    if (run.length() < 2) return std::string();
    return run.toStdString();
}

double unitScale(const QString& unit) {
    if (unit == QStringLiteral("亿元")) return 1e8;
    if (unit == QStringLiteral("万元")) return 1e4;
    if (unit == QStringLiteral("千元")) return 1e3;
    return 1.0;
}

}  // namespace

std::vector<OrgMention> extractOrgMentions(const std::vector<TextBlock>& doc) {
    std::vector<OrgMention> out;
    for (const TextBlock& b : doc) {
        const QString text = QString::fromUtf8(b.textUtf8.c_str());
        const std::vector<uint32_t> cpMap = buildUtf16ToCpMap(text);
        auto toCp = [&](int u16) -> uint32_t {
            if (u16 < 0 || u16 >= int(cpMap.size())) return 0;
            return cpMap[u16];
        };
        auto it = orgRe().globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            OrgMention om;
            om.blockId = b.id;
            om.startCp = toCp(m.capturedStart());
            om.endCp = toCp(m.capturedEnd());
            om.name = m.captured().toStdString();
            out.push_back(std::move(om));
        }
    }
    return out;
}

std::vector<DateMention> extractDateMentions(const std::vector<TextBlock>& doc) {
    std::vector<DateMention> out;
    const QRegularExpression fullYMD(
        QStringLiteral("(?<!\\d)(\\d{4})年(\\d{1,2})月(\\d{1,2})日"));
    const QRegularExpression fullNumeric(
        QStringLiteral("(?<!\\d)(\\d{4})[./\\-](\\d{1,2})[./\\-](\\d{1,2})(?!\\d)"));
    const QRegularExpression yearMonth(
        QStringLiteral("(?<!\\d)(\\d{4})年(\\d{1,2})月(?![日\\d])"));
    for (const TextBlock& b : doc) {
        const QString text = QString::fromUtf8(b.textUtf8.c_str());
        const std::vector<uint32_t> cpMap = buildUtf16ToCpMap(text);
        auto toCp = [&](int u16) -> uint32_t {
            if (u16 < 0 || u16 >= int(cpMap.size())) return 0;
            return cpMap[u16];
        };
        auto run = [&](const QRegularExpression& re, bool hasDay) {
            auto it = re.globalMatch(text);
            while (it.hasNext()) {
                const auto m = it.next();
                DateMention dm;
                dm.blockId = b.id;
                dm.startCp = toCp(m.capturedStart());
                dm.endCp = toCp(m.capturedEnd());
                dm.y = m.captured(1).toInt();
                dm.mo = m.captured(2).toInt();
                dm.d = hasDay ? m.captured(3).toInt() : -1;
                dm.hasYear = true;
                dm.form = m.captured().toStdString();
                out.push_back(std::move(dm));
            }
        };
        run(fullYMD, true);
        run(fullNumeric, true);
        run(yearMonth, false);
    }
    return out;
}

std::vector<NumericFact> extractNumericFacts(const std::vector<TextBlock>& doc) {
    std::vector<NumericFact> out;
    const QRegularExpression numRe(QStringLiteral(
        "((?:\\d{1,3}(?:,\\d{3})+|\\d+)(?:\\.\\d+)?)\\s*(亿元|万元|千元|人次|％|元|人|个|项|件|次|%)"));
    const QRegularExpression periodRe(QStringLiteral("(\\d{4})年(?:(\\d{1,2})月)?"));
    const QRegularExpression splitRe(QStringLiteral("[。；;！!？?\\n]"));
    for (const TextBlock& b : doc) {
        const QString text = QString::fromUtf8(b.textUtf8.c_str());
        const std::vector<uint32_t> cpMap = buildUtf16ToCpMap(text);
        auto toCp = [&](int u16) -> uint32_t {
            if (u16 < 0 || u16 >= int(cpMap.size())) return 0;
            return cpMap[u16];
        };
        // 按句子切分（切分点为单码元字符，UTF-16 下标即码元下标）
        int sentStart = 0;
        auto sit = splitRe.globalMatch(text);
        std::vector<std::pair<int, int>> sentences;  // [start, end)
        while (sit.hasNext()) {
            const auto m = sit.next();
            sentences.emplace_back(sentStart, m.capturedStart());
            sentStart = m.capturedEnd();
        }
        if (sentStart < text.size()) sentences.emplace_back(sentStart, text.size());
        for (const auto& [s, e] : sentences) {
            if (e <= s) continue;
            const QString sentence = text.mid(s, e - s);
            auto nit = numRe.globalMatch(sentence);
            while (nit.hasNext()) {
                const auto m = nit.next();
                NumericFact f;
                f.blockId = b.id;
                f.startCp = toCp(s + m.capturedStart());
                f.endCp = toCp(s + m.capturedEnd());
                const QString rawNum = m.captured(1);
                f.surface = rawNum.toStdString();
                f.unit = m.captured(2).toStdString();
                f.original = m.captured().toStdString();
                f.dimension = (f.unit == "亿元" || f.unit == "万元" || f.unit == "千元") ? "元" :
                              f.unit == "％" ? "%" : f.unit;
                const QString plain = QString(rawNum).replace(",", "");
                f.value = plain.toDouble() * unitScale(m.captured(2));
                f.subject = firstOrgInSentence(sentence);
                f.indicator = indicatorBeforeNumber(sentence, m.capturedStart(1));
                const auto pm = periodRe.match(sentence);
                if (pm.hasMatch()) f.period = QString("%1年").arg(pm.captured(1).toInt()).toStdString() +
                    (pm.captured(2).isEmpty() ? "" : QString("%1月").arg(pm.captured(2).toInt()).toStdString());
                out.push_back(std::move(f));
            }
        }
    }
    return out;
}

}  // namespace proofreader::consistency
