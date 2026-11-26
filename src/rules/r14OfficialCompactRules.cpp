// R14–R18 精悍公文与商业审校内置规则集（零外部依赖、单遍高速扫描、纯字面更正）
// 包含：
//   - R14DocNoFormat     (DOCNO.FORMAT)     : 发文字号六角括号〔〕、去“第”字与前导零规范
//   - R15NumRangePercent (NUM.RANGE_PERCENT): 百分数区间补齐 %、相邻概数去顿号、减少用倍语病提示
//   - R16PunctStandard   (PUNCT.STANDARD)   : 残缺省略号/破折号归一、顿号连词赘余、冲突点号误打
//   - R17OfficialWording (OFFICIAL.WORDING) : 公文规范用词与句式杂糅（超过…以上、法治/法制、报到/报道等）
//   - R18UnitSymbolNorm  (UNIT.SYMBOL_NORM) : 法定计量单位与常见专名缩写大小写规范（km/kg/kW/kWh/GDP等）
#include "rules/detectors.h"

#include <QRegularExpression>
#include <QString>

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace proofreader::rules {

namespace {

std::vector<uint32_t> buildU16ToCp(const QString& q) {
    std::vector<uint32_t> map;
    map.reserve(static_cast<size_t>(q.size()) + 1);
    uint32_t cp = 0;
    for (int i = 0; i < q.size(); ++i) {
        const uint16_t u = q.at(i).unicode();
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < q.size()) {
            const uint16_t lo = q.at(i + 1).unicode();
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                map.push_back(cp);
                map.push_back(cp);
                ++cp;
                ++i;
                continue;
            }
        }
        map.push_back(cp);
        ++cp;
    }
    map.push_back(cp);
    return map;
}

bool isDocNoAgencyTail(QChar ch) {
    static const QString kTails = QString::fromUtf8("发函字令办政党通决复纪规督委局厅部院");
    return kTails.contains(ch);
}

bool isAllHan(const QString& s) {
    if (s.size() < 2 || s.size() > 14) return false;
    for (int i = 0; i < s.size(); ++i) {
        if (!isHan(s.at(i).unicode())) return false;
    }
    return true;
}

int stripLeadingLeadInWords(QString& prefix) {
    static const char* kMulti[] = {
        "详见", "按照", "根据", "依据", "参照", "贯彻", "执行", "落实", "印发", "转发", "废止"
    };
    static const QString kSingle = QString::fromUtf8("见按依据与和及或为系由自在对将把");
    int stripped = 0;
    bool changed = true;
    while (changed && prefix.size() > 2) {
        changed = false;
        for (const char* w : kMulti) {
            const QString qw = QString::fromUtf8(w);
            if (prefix.size() - qw.size() >= 2 && prefix.startsWith(qw)) {
                prefix.remove(0, qw.size());
                stripped += qw.size();
                changed = true;
                break;
            }
        }
        if (!changed && prefix.size() > 2 && kSingle.contains(prefix.at(0))) {
            prefix.remove(0, 1);
            stripped += 1;
            changed = true;
        }
    }
    return stripped;
}

}  // namespace

// =============================================================================
// R14 发文字号格式规范
// =============================================================================
std::vector<Issue> R14DocNoFormat::check(const TextBlock& block,
                                         const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    if (block.textUtf8.empty()) return out;
    const QString q = QString::fromUtf8(block.textUtf8.c_str());
    const auto cpMap = buildU16ToCp(q);

    static const QRegularExpression kDocNoRe(
        QString::fromUtf8("([一-龥]{2,14})([ 　]*)[\\[\\(（【〔［](19\\d{2}|20\\d{2})[\\]\\)）】〕］]([ 　]*)(第?)(0*)([1-9]\\d{0,4})([ 　]*)号"));

    auto it = kDocNoRe.globalMatch(q);
    while (it.hasNext()) {
        const auto m = it.next();
        QString prefix = m.captured(1);
        const int leadLen = stripLeadingLeadInWords(prefix);
        if (!isAllHan(prefix) || !isDocNoAgencyTail(prefix.at(prefix.size() - 1))) {
            continue;
        }
        const int matchStartU16 = m.capturedStart(0) + leadLen;
        const int matchEndU16 = m.capturedEnd(0);
        const QString year = m.captured(3);
        const QString seq = m.captured(7);
        const QString matched = q.mid(matchStartU16, matchEndU16 - matchStartU16);
        const QString canonical = prefix + QChar(0x3014) + year + QChar(0x3015) + seq + QString::fromUtf8("号");
        if (matched == canonical) continue;

        const uint32_t sCp = cpMap[static_cast<size_t>(matchStartU16)];
        const uint32_t eCp = cpMap[static_cast<size_t>(matchEndU16)];
        Issue iss;
        iss.category = "format";
        iss.severity = "error";
        iss.fixKind = FixKind::Replace;
        iss.anchor.blockId = block.id;
        iss.anchor.span = {sCp, eCp};
        iss.original = matched.toStdString();
        iss.suggestion = canonical.toStdString();
        iss.explanation = QString::fromUtf8(
            "发文字号格式不规范：年份应使用六角括号“〔〕”，序号不加“第”字且不编虚位（前导0），应写作“%1”")
            .arg(canonical)
            .toStdString();
        out.push_back(std::move(iss));
    }
    return out;
}

// =============================================================================
// R15 数值区间、百分数范围与概数/倍数规范
// =============================================================================
std::vector<Issue> R15NumRangePercent::check(const TextBlock& block,
                                             const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    if (block.textUtf8.empty()) return out;
    const QString q = QString::fromUtf8(block.textUtf8.c_str());
    const auto cpMap = buildU16ToCp(q);

    // 1) 百分数范围前值漏写 %（如 10~20% / 15-25% / 5至10% → 10%～20% / 5%至10%）
    static const QRegularExpression kPctRangeRe(
        QString::fromUtf8("(?<![\\d.%/-])(\\d+(?:\\.\\d+)?)\\s*([~～\\-—]|至|到)\\s*(\\d+(?:\\.\\d+)?)%"));
    {
        auto it = kPctRangeRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const int sU16 = m.capturedStart(0);
            if (sU16 > 0) {
                const QChar prev = q.at(sU16 - 1);
                if (prev == QChar(0x7B2C) || prev == QChar(0x5E74) || prev == QChar(0x6708)) continue;
            }
            const QString n1 = m.captured(1);
            const QString conn = m.captured(2);
            const QString n2 = m.captured(3);
            const double v1 = n1.toDouble();
            const double v2 = n2.toDouble();
            if (v1 <= 0.0 || v2 <= 0.0 || v1 == v2) continue;

            const QString normConn = (conn == QString::fromUtf8("至") || conn == QString::fromUtf8("到"))
                                         ? conn
                                         : QString::fromUtf8("～");
            const QString canonical = n1 + QStringLiteral("%") + normConn + n2 + QStringLiteral("%");

            Issue iss;
            iss.category = "consistency";
            iss.severity = "warning";
            iss.fixKind = FixKind::Replace;
            iss.anchor.blockId = block.id;
            iss.anchor.span = {cpMap[static_cast<size_t>(sU16)],
                               cpMap[static_cast<size_t>(m.capturedEnd(0))]};
            iss.original = m.captured(0).toStdString();
            iss.suggestion = canonical.toStdString();
            iss.explanation = QString::fromUtf8(
                "百分数区间表达不规范：前一个数值不能省略百分号，应写作“%1”")
                .arg(canonical)
                .toStdString();
            out.push_back(std::move(iss));
        }
    }

    // 2) 邻近汉字数字表概数误加顿号（如“三、四天”“五、六十人”“七、八成” → “三四天”“五六十人”）
    // 保守排除“第”及条款序号并列语境，也不匹配常用于序数简写的“一、二”。
    static const QRegularExpression kApproxDunRe(
        QString::fromUtf8("(?<![第卷章节条款项（(一二三四五六七八九十百千万\\d])(二、三|三、四|四、五|五、六|六、七|七、八|八、九)(?=[十百千万亿成天年月日周岁人个名位项条份家种次批倍米里元])"));
    {
        auto it = kApproxDunRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString orig = m.captured(1);
            QString fixed = orig;
            fixed.remove(QChar(0x3001));  // 移除顿号
            Issue iss;
            iss.category = "punctuation";
            iss.severity = "warning";
            iss.fixKind = FixKind::Replace;
            iss.anchor.blockId = block.id;
            iss.anchor.span = {cpMap[static_cast<size_t>(m.capturedStart(1))],
                               cpMap[static_cast<size_t>(m.capturedEnd(1))]};
            iss.original = orig.toStdString();
            iss.suggestion = fixed.toStdString();
            iss.explanation = QString::fromUtf8(
                "标点误用：邻近数字连用表示概数时中间不加顿号，应写作“%1”")
                .arg(fixed)
                .toStdString();
            out.push_back(std::move(iss));
        }
    }

    // 3) 数量减少误用“倍”（如“减少了2倍”“下降3倍” → 人工核阅提示，不自动瞎改数值）
    static const QRegularExpression kReduceTimesRe(
        QString::fromUtf8("(减少|下降|降低|缩减)了?([一二三四五六七八九十两\\d]+(?:\\.\\d+)?)倍"));
    {
        auto it = kReduceTimesRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            Issue iss;
            iss.category = "consistency";
            iss.severity = "error";
            iss.fixKind = FixKind::ReviewOnly;
            iss.anchor.blockId = block.id;
            iss.anchor.span = {cpMap[static_cast<size_t>(m.capturedStart(0))],
                               cpMap[static_cast<size_t>(m.capturedEnd(0))]};
            iss.original = m.captured(0).toStdString();
            iss.suggestion = "";
            iss.advisoryHint = QString::fromUtf8("改为百分比或分数（如“减少50%”或“减少一半”）").toStdString();
            iss.explanation = QString::fromUtf8(
                "逻辑语病：数量减少、降低不能用“倍”表示，请核实实际比例后改为百分数或分数")
                .toStdString();
            out.push_back(std::move(iss));
        }
    }

    return out;
}

// =============================================================================
// R16 标点进阶规范（省略号/破折号/顿号连词/冲突点号）
// =============================================================================
std::vector<Issue> R16PunctStandard::check(const TextBlock& block,
                                           const std::vector<TextBlock>&) const {
    std::vector<Issue> out;
    const unicode::TextIndex idx(block.textUtf8);
    const uint32_t n = idx.size();
    if (n == 0) return out;

    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t c = idx.at(i);

        // 1) 非成对中文省略号：单独 1 个“…”或 ≥3 个“………”，规范应为双字符“……”
        if (c == 0x2026) {
            uint32_t j = i + 1;
            while (j < n && idx.at(j) == 0x2026) ++j;
            const uint32_t len = j - i;
            // 段首单个“…接着说”常见于节选引文，保守豁免段首 0 号位单省略号
            if (len != 2 && !(len == 1 && i == 0)) {
                Issue iss;
                iss.category = "punctuation";
                iss.severity = "warning";
                iss.fixKind = FixKind::Replace;
                iss.anchor.span = {i, j};
                iss.original = idx.slice(i, j);
                iss.suggestion = "……";
                iss.explanation = (len == 1)
                    ? "中文省略号不完整：标准中文省略号应占两个字位置（“……”）"
                    : "中文省略号过长：标准中文省略号应为“……”";
                out.push_back(std::move(iss));
            }
            i = j - 1;
            continue;
        }

        // 2) 中文语境下的西文三点省略号 "..." → "……"
        if (c == '.' && i + 2 < n && idx.at(i + 1) == '.' && idx.at(i + 2) == '.') {
            uint32_t j = i + 3;
            while (j < n && idx.at(j) == '.') ++j;
            const bool leftCn = (i > 0 && isHan(idx.at(i - 1)));
            const bool rightCn = (j < n && isHan(idx.at(j)));
            if (leftCn || rightCn) {
                Issue iss;
                iss.category = "punctuation";
                iss.severity = "warning";
                iss.fixKind = FixKind::Replace;
                iss.anchor.span = {i, j};
                iss.original = idx.slice(i, j);
                iss.suggestion = "……";
                iss.explanation = "中文语境下不宜使用半角英文句点充当省略号，应改为“……”";
                out.push_back(std::move(iss));
            }
            i = j - 1;
            continue;
        }

        // 3) 中文语境下连续半角短横 "--" 或超长破折号 "———" → "——"
        if (c == '-' && i + 1 < n && idx.at(i + 1) == '-') {
            uint32_t j = i + 2;
            while (j < n && idx.at(j) == '-') ++j;
            if (i > 0 && j < n && isHan(idx.at(i - 1)) && isHan(idx.at(j))) {
                Issue iss;
                iss.category = "punctuation";
                iss.severity = "warning";
                iss.fixKind = FixKind::Replace;
                iss.anchor.span = {i, j};
                iss.original = idx.slice(i, j);
                iss.suggestion = "——";
                iss.explanation = "中文破折号应使用占两字位置的全角“——”";
                out.push_back(std::move(iss));
            }
            i = j - 1;
            continue;
        }
        if (c == 0x2014) {  // —
            uint32_t j = i + 1;
            while (j < n && idx.at(j) == 0x2014) ++j;
            const uint32_t len = j - i;
            if (len >= 3) {
                Issue iss;
                iss.category = "punctuation";
                iss.severity = "warning";
                iss.fixKind = FixKind::Replace;
                iss.anchor.span = {i, j};
                iss.original = idx.slice(i, j);
                iss.suggestion = "——";
                iss.explanation = "破折号过长，标准中文破折号应为“——”";
                out.push_back(std::move(iss));
            }
            i = j - 1;
            continue;
        }

        // 4) 顿号后紧接连词“以及”（“、以及” → “以及”）
        if (c == 0x3001 && i + 2 < n && idx.at(i + 1) == 0x4EE5 && idx.at(i + 2) == 0x53CA) {
            Issue iss;
            iss.category = "punctuation";
            iss.severity = "warning";
            iss.fixKind = FixKind::Replace;
            iss.anchor.span = {i, i + 3};
            iss.original = "、以及";
            iss.suggestion = "以及";
            iss.explanation = "标点赘余：连词“以及”前一般不再加顿号";
            out.push_back(std::move(iss));
            i += 2;
            continue;
        }

        // 5) 句内括号内外重复句号“。）。” → “）。”，以及相邻冲突点号“，、”“、，”“。，”
        if (c == 0x3002 && i + 2 < n && idx.at(i + 1) == 0xFF09 && idx.at(i + 2) == 0x3002) {
            Issue iss;
            iss.category = "punctuation";
            iss.severity = "error";
            iss.fixKind = FixKind::Replace;
            iss.anchor.span = {i, i + 3};
            iss.original = "。）。";
            iss.suggestion = "）。";
            iss.explanation = "括号内外重复使用句号，句内括注末尾不加句号";
            out.push_back(std::move(iss));
            i += 2;
            continue;
        }
        if (i + 1 < n) {
            const uint32_t next = idx.at(i + 1);
            if ((c == 0xFF0C && next == 0x3001) || (c == 0x3001 && next == 0xFF0C) ||
                (c == 0x3002 && next == 0xFF0C) || (c == 0xFF1B && next == 0xFF0C)) {
                Issue iss;
                iss.category = "punctuation";
                iss.severity = "error";
                iss.fixKind = FixKind::Replace;
                iss.anchor.span = {i, i + 2};
                iss.original = idx.slice(i, i + 2);
                iss.suggestion = idx.slice(i, i + 1);
                iss.explanation = "相邻点号连用冲突，疑似误触多打标点";
                out.push_back(std::move(iss));
                ++i;
                continue;
            }
        }
    }
    return out;
}

// =============================================================================
// R17 公文规范用语与句式杂糅
// =============================================================================
std::vector<Issue> R17OfficialWording::check(const TextBlock& block,
                                             const std::vector<TextBlock>&) const {
    if (block.textUtf8.empty()) return {};
    const QString q = QString::fromUtf8(block.textUtf8.c_str());
    const auto cpMap = buildU16ToCp(q);

    struct Cand {
        uint32_t s = 0;
        uint32_t e = 0;
        std::string orig;
        std::string sug;
        std::string exp;
        std::string sev;
    };
    std::vector<Cand> cands;

    struct PhraseRule {
        const char* bad;
        const char* good;
        const char* exp;
        const char* sev;
    };
    static const PhraseRule kPhrases[] = {
        {"法制国家", "法治国家", "规范政治与公文表述：依法治国语境下应写作“法治国家”", "error"},
        {"法制政府", "法治政府", "规范政治与公文表述：应写作“法治政府”", "error"},
        {"法制社会", "法治社会", "规范政治与公文表述：应写作“法治社会”", "error"},
        {"人民赋予的权利", "人民赋予的权力", "词义误用：国家机关公权来源于人民赋予，应写作“人民赋予的权力”", "error"},
        {"前来报道", "前来报到", "同音词误用：到单位/学校登记签到应写作“报到”", "error"},
        {"按时报道", "按时报到", "同音词误用：按规定时间签到应写作“按时报到”", "error"},
        {"准时报道", "准时报到", "同音词误用：应写作“准时报到”", "error"},
        {"新生报道", "新生报到", "同音词误用：应写作“新生报到”", "error"},
        {"逾期不报道", "逾期不报到", "同音词误用：应写作“逾期不报到”", "error"},
        {"实地考查", "实地考察", "词义搭配：深入现场调查研究应写作“实地考察”", "error"},
        {"出国考查", "出国考察", "词义搭配：应写作“出国考察”", "error"},
        {"考查团", "考察团", "词义搭配：应写作“考察团”", "error"},
        {"渡过春节", "度过春节", "用字规范：时间节假日的经过应写作“度过”", "error"},
        {"渡过假期", "度过假期", "用字规范：时间节假日的经过应写作“度过”", "error"},
        {"渡过晚年", "度过晚年", "用字规范：时间阶段应写作“度过晚年”", "error"},
        {"厉害关系", "利害关系", "同音词误用：利益与害处关系应写作“利害关系”", "error"},
        {"厉害得失", "利害得失", "同音词误用：应写作“利害得失”", "error"},
        {"厉害冲突", "利害冲突", "同音词误用：应写作“利害冲突”", "error"},
        {"收悉了", "收悉", "公文用语赘余：“收悉”本身已含收到并知悉之意，不加“了”", "warning"},
        {"此定于", "兹定于", "公文开端用语误写：应写作“兹定于”", "error"},
        {"截止到目前为止", "截至目前", "句式杂糅：“截止到…”与“到…为止”杂糅，建议改为“截至目前”", "warning"},
        {"本着以人为本为原则", "本着以人为本的原则", "句式杂糅：“本着…的原则”与“以…为原则”杂糅", "warning"},
        {"深受广大群众所欢迎", "深受广大群众欢迎", "句式杂糅：“深受…欢迎”与“为…所欢迎”杂糅，删去“所”", "warning"},
    };

    for (const auto& pr : kPhrases) {
        const QString pat = QString::fromUtf8(pr.bad);
        int pos = 0;
        while ((pos = q.indexOf(pat, pos)) >= 0) {
            cands.push_back(Cand{
                cpMap[static_cast<size_t>(pos)],
                cpMap[static_cast<size_t>(pos + pat.size())],
                pr.bad, pr.good, pr.exp, pr.sev});
            pos += pat.size();
        }
    }

    // 句式赘余：“超过 / 至少 / 高达 + 数量词 + 以上” → 删去末尾“以上”
    static const QRegularExpression kOverAboveRe(
        QString::fromUtf8("(超过|至少|高达)(\\d+(?:\\.\\d+)?%|[一二三四五六七八九十百千万亿两\\d]+(?:\\.\\d+)?)([一-龥]{0,2})以上"));
    {
        auto it = kOverAboveRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString head = m.captured(1);
            const QString num = m.captured(2);
            const QString unit = m.captured(3);
            if (unit.contains(QString::fromUtf8("以"))) continue;
            const QString fixed = head + num + unit;
            cands.push_back(Cand{
                cpMap[static_cast<size_t>(m.capturedStart(0))],
                cpMap[static_cast<size_t>(m.capturedEnd(0))],
                m.captured(0).toStdString(),
                fixed.toStdString(),
                QString::fromUtf8("语义赘余：“%1”已表下限或极值，不宜再与“以上”连用，应写作“%2”")
                    .arg(head, fixed)
                    .toStdString(),
                "warning"});
        }
    }

    if (cands.empty()) return {};
    std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        if (a.s != b.s) return a.s < b.s;
        return (a.e - a.s) > (b.e - b.s);
    });

    std::vector<Issue> out;
    uint32_t covered = 0;
    for (auto& c : cands) {
        if (c.s < covered) continue;
        covered = c.e;
        Issue iss;
        iss.category = "typo";
        iss.severity = c.sev;
        iss.fixKind = FixKind::Replace;
        iss.anchor.blockId = block.id;
        iss.anchor.span = {c.s, c.e};
        iss.original = std::move(c.orig);
        iss.suggestion = std::move(c.sug);
        iss.explanation = std::move(c.exp);
        out.push_back(std::move(iss));
    }
    return out;
}

// =============================================================================
// R18 法定计量单位与常见专名缩写大小写规范
// =============================================================================
std::vector<Issue> R18UnitSymbolNorm::check(const TextBlock& block,
                                            const std::vector<TextBlock>&) const {
    if (block.textUtf8.empty()) return {};
    const QString q = QString::fromUtf8(block.textUtf8.c_str());
    const auto cpMap = buildU16ToCp(q);
    std::vector<Issue> out;

    // 1) 紧跟数值后的法定计量单位大小写误写（跳过 URL/路径上下文）
    static const QRegularExpression kUnitRe(
        QStringLiteral("(?<=\\d)[ \\t]*(KM|Km|KG|Kg|KW|KWh|KWH|kwh|mhz|MHZ|ghz|GHZ)(?![A-Za-z0-9_/.-])"));
    {
        auto it = kUnitRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString u = m.captured(1);
            QString norm;
            if (u == QLatin1String("KM") || u == QLatin1String("Km")) norm = QStringLiteral("km");
            else if (u == QLatin1String("KG") || u == QLatin1String("Kg")) norm = QStringLiteral("kg");
            else if (u == QLatin1String("KW")) norm = QStringLiteral("kW");
            else if (u.compare(QLatin1String("kwh"), Qt::CaseInsensitive) == 0) norm = QStringLiteral("kWh");
            else if (u.compare(QLatin1String("mhz"), Qt::CaseInsensitive) == 0) norm = QStringLiteral("MHz");
            else if (u.compare(QLatin1String("ghz"), Qt::CaseInsensitive) == 0) norm = QStringLiteral("GHz");
            if (norm.isEmpty() || norm == u) continue;

            Issue iss;
            iss.category = "format";
            iss.severity = "suggestion";
            iss.fixKind = FixKind::Replace;
            iss.anchor.blockId = block.id;
            iss.anchor.span = {cpMap[static_cast<size_t>(m.capturedStart(1))],
                               cpMap[static_cast<size_t>(m.capturedEnd(1))]};
            iss.original = u.toStdString();
            iss.suggestion = norm.toStdString();
            iss.explanation = QString::fromUtf8(
                "计量单位大小写不规范：标准国际单位制符号应写作“%1”")
                .arg(norm)
                .toStdString();
            out.push_back(std::move(iss));
        }
    }

    // 2) 公文高频经济/科技缩写大小写规范（排除 URL、路径、代码标识符）
    static const QRegularExpression kAcronymRe(
        QString::fromUtf8("(?<![A-Za-z0-9_/:.-])(gdp|cpi|ppi|ipv4|ipv6|IPv4|IPv6|5g(?=网络|基站|通信|技术|时代|专网|应用|建设))(?![A-Za-z0-9_./-])"));
    {
        auto it = kAcronymRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString w = m.captured(1);
            QString norm;
            if (w == QLatin1String("gdp")) norm = QStringLiteral("GDP");
            else if (w == QLatin1String("cpi")) norm = QStringLiteral("CPI");
            else if (w == QLatin1String("ppi")) norm = QStringLiteral("PPI");
            else if (w == QLatin1String("ipv4")) norm = QStringLiteral("IPv4");
            else if (w == QLatin1String("ipv6")) norm = QStringLiteral("IPv6");
            else if (w == QLatin1String("5g")) norm = QStringLiteral("5G");
            if (norm.isEmpty() || norm == w) continue;

            Issue iss;
            iss.category = "format";
            iss.severity = "suggestion";
            iss.fixKind = FixKind::Replace;
            iss.anchor.blockId = block.id;
            iss.anchor.span = {cpMap[static_cast<size_t>(m.capturedStart(1))],
                               cpMap[static_cast<size_t>(m.capturedEnd(1))]};
            iss.original = w.toStdString();
            iss.suggestion = norm.toStdString();
            iss.explanation = QString::fromUtf8(
                "专名缩写大小写不规范：标准写法为“%1”")
                .arg(norm)
                .toStdString();
            out.push_back(std::move(iss));
        }
    }

    return out;
}

}  // namespace proofreader::rules
