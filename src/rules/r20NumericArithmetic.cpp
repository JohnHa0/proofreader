// R20 数理逻辑与大写金额核验规则（NUMERIC.ARITHMETIC）：
// 借鉴政企公文/财审开源流水线，100% 确定性无幻觉，一律输出 FixKind::ReviewOnly 人工核阅提示：
//   1. 人民币大写金额与阿拉伯数字金额精确到“分”双向互校；
//   2. DOCX 原生二维表格横向/纵向“合计 / 总计 / 小计”自动加总核验；
//   3. 正文句内“分项列举 + 合计/总计”及资金/面积构成“总计 = 其中各分项之和”核验。
#include "rules/detectors.h"

#include <QRegularExpression>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace proofreader::rules {

namespace {

std::vector<uint32_t> buildU16ToCp(const QString& q) {
    std::vector<uint32_t> map;
    map.reserve(static_cast<size_t>(q.size()) + 1);
    uint32_t cp = 0;
    for (int i = 0; i < q.size(); ++i) {
        map.push_back(cp);
        if (q.at(i).isHighSurrogate() && i + 1 < q.size() && q.at(i + 1).isLowSurrogate()) {
            map.push_back(cp);
            ++i;
        }
        ++cp;
    }
    map.push_back(cp);
    return map;
}

int upperDigitValue(QChar ch, bool* isStrictUpper = nullptr) {
    switch (ch.unicode()) {
        case 0x96F6: case 0x3007: return 0; // 零 〇
        case 0x58F9: if (isStrictUpper) *isStrictUpper = true; return 1; // 壹
        case 0x8CB3: case 0x8D30: if (isStrictUpper) *isStrictUpper = true; return 2; // 貳 贰
        case 0x53C1: case 0x53C2: case 0x53C3: if (isStrictUpper) *isStrictUpper = true; return 3; // 叁 参 參
        case 0x8086: if (isStrictUpper) *isStrictUpper = true; return 4; // 肆
        case 0x4F0D: if (isStrictUpper) *isStrictUpper = true; return 5; // 伍
        case 0x9646: case 0x9678: if (isStrictUpper) *isStrictUpper = true; return 6; // 陆 陸
        case 0x67D2: if (isStrictUpper) *isStrictUpper = true; return 7; // 柒
        case 0x634C: if (isStrictUpper) *isStrictUpper = true; return 8; // 捌
        case 0x7396: if (isStrictUpper) *isStrictUpper = true; return 9; // 玖
        default: return -1;
    }
}

bool parseChineseUpperCents(const QString& rawInput, int64_t* centsOut) {
    QString s = rawInput.trimmed();
    if (s.isEmpty()) return false;

    bool sawStrictUpper = false;
    int64_t yiTotal = 0;
    int64_t wanTotal = 0;
    int64_t sectionVal = 0;
    int64_t totalYuan = 0;
    int64_t jiao = 0;
    int64_t fen = 0;
    int curDigit = 0;
    bool hasCurDigit = false;
    bool seenYuan = false;
    bool seenJiao = false;
    bool seenFen = false;
    bool seenZheng = false;

    for (int i = 0; i < s.size(); ++i) {
        const QChar ch = s.at(i);
        if (ch.isSpace()) continue;
        if (seenZheng) return false; // “整/正”只能出现在末尾

        bool strictDig = false;
        const int d = upperDigitValue(ch, &strictDig);
        if (d >= 0) {
            if (strictDig) sawStrictUpper = true;
            if (d == 0) {
                // “零”仅作占位分隔，不清零尚未乘单位的数字但复位当前零
                if (!hasCurDigit) {
                    curDigit = 0;
                }
                continue;
            }
            if (hasCurDigit) return false;
            curDigit = d;
            hasCurDigit = true;
            continue;
        }

        const ushort u = ch.unicode();
        if (u == 0x62FE || u == 0x4F70 || u == 0x4EDF) { // 拾 佰 仟
            if (seenYuan) return false;
            sawStrictUpper = true;
            const int64_t mult = (u == 0x62FE) ? 10 : ((u == 0x4F70) ? 100 : 1000);
            const int64_t factor = hasCurDigit ? curDigit : ((u == 0x62FE) ? 1 : -1);
            if (factor < 0) return false;
            sectionVal += factor * mult;
            hasCurDigit = false;
            curDigit = 0;
            continue;
        }
        if (u == 0x4E07 || u == 0x842C) { // 万 萬
            if (seenYuan) return false;
            sectionVal += (hasCurDigit ? curDigit : 0);
            hasCurDigit = false;
            curDigit = 0;
            if (sectionVal == 0 && wanTotal == 0 && yiTotal == 0) return false;
            wanTotal += sectionVal * 10000LL;
            sectionVal = 0;
            continue;
        }
        if (u == 0x4EBF || u == 0x5104) { // 亿 億
            if (seenYuan) return false;
            sectionVal += (hasCurDigit ? curDigit : 0);
            hasCurDigit = false;
            curDigit = 0;
            const int64_t base = wanTotal + sectionVal;
            if (base == 0) return false;
            yiTotal += base * 100000000LL;
            wanTotal = 0;
            sectionVal = 0;
            continue;
        }
        if (u == 0x5143 || u == 0x5706 || u == 0x5713) { // 元 圆 圓
            if (seenYuan) return false;
            if (u != 0x5143) sawStrictUpper = true;
            totalYuan = yiTotal + wanTotal + sectionVal + (hasCurDigit ? curDigit : 0);
            yiTotal = 0;
            wanTotal = 0;
            sectionVal = 0;
            hasCurDigit = false;
            curDigit = 0;
            seenYuan = true;
            continue;
        }
        if (u == 0x89D2) { // 角
            if (seenJiao || seenFen || !hasCurDigit) return false;
            if (!seenYuan) {
                totalYuan = yiTotal + wanTotal + sectionVal;
                yiTotal = wanTotal = sectionVal = 0;
                seenYuan = true;
            }
            jiao = curDigit;
            hasCurDigit = false;
            curDigit = 0;
            seenJiao = true;
            continue;
        }
        if (u == 0x5206) { // 分
            if (seenFen || !hasCurDigit) return false;
            if (!seenYuan) {
                totalYuan = yiTotal + wanTotal + sectionVal;
                yiTotal = wanTotal = sectionVal = 0;
                seenYuan = true;
            }
            fen = curDigit;
            hasCurDigit = false;
            curDigit = 0;
            seenFen = true;
            continue;
        }
        if (u == 0x6574 || u == 0x6B63) { // 整 正
            if (!seenYuan && !seenJiao) return false;
            seenZheng = true;
            continue;
        }
        return false;
    }

    if (!sawStrictUpper || !seenYuan || hasCurDigit) return false;
    if (totalYuan < 0 || totalYuan > 90000000000000LL) return false;
    if (centsOut) *centsOut = totalYuan * 100LL + jiao * 10LL + fen;
    return true;
}

QString formatFourDigitUpper(int group) {
    static const char* kDig[] = {"零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"};
    static const char* kUnit[] = {"", "拾", "佰", "仟"};
    const int divs[4] = {1000, 100, 10, 1};
    const int upos[4] = {3, 2, 1, 0};
    QString out;
    bool zeroPending = false;
    for (int i = 0; i < 4; ++i) {
        const int d = (group / divs[i]) % 10;
        if (d == 0) {
            if (!out.isEmpty()) zeroPending = true;
        } else {
            if (zeroPending) {
                out += QString::fromUtf8("零");
                zeroPending = false;
            }
            out += QString::fromUtf8(kDig[d]) + QString::fromUtf8(kUnit[upos[i]]);
        }
    }
    return out;
}

QString formatChineseUpperCents(int64_t cents) {
    if (cents <= 0) return QString::fromUtf8("零元整");
    static const char* kDig[] = {"零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"};
    const int64_t yuan = cents / 100LL;
    const int jiao = static_cast<int>((cents / 10LL) % 10LL);
    const int fen = static_cast<int>(cents % 10LL);

    QString res;
    const int yi = static_cast<int>(yuan / 100000000LL);
    const int wan = static_cast<int>((yuan / 10000LL) % 10000LL);
    const int one = static_cast<int>(yuan % 10000LL);

    if (yi > 0) {
        res += formatFourDigitUpper(yi) + QString::fromUtf8("亿");
    }
    if (wan > 0) {
        if (yi > 0 && wan < 1000) res += QString::fromUtf8("零");
        res += formatFourDigitUpper(wan) + QString::fromUtf8("万");
    }
    if (one > 0) {
        if ((yi > 0 && wan == 0) || (wan > 0 && one < 1000)) res += QString::fromUtf8("零");
        res += formatFourDigitUpper(one);
    }
    if (yuan > 0) {
        res += QString::fromUtf8("元");
    }
    if (jiao == 0 && fen == 0) {
        res += QString::fromUtf8("整");
    } else {
        if (jiao > 0) {
            res += QString::fromUtf8(kDig[jiao]) + QString::fromUtf8("角");
        } else if (yuan > 0 && fen > 0) {
            res += QString::fromUtf8("零");
        }
        if (fen > 0) {
            res += QString::fromUtf8(kDig[fen]) + QString::fromUtf8("分");
        }
    }
    return res;
}

bool parseArabicAmountCents(const QString& numPart, const QString& unitPart, int64_t* centsOut) {
    QString clean = numPart;
    clean.remove(',');
    clean.remove(QChar(0xFF0C));
    bool ok = false;
    const double val = clean.toDouble(&ok);
    if (!ok || val < 0.0 || !std::isfinite(val)) return false;

    double mult = 100.0; // 元 -> 分
    if (unitPart.startsWith(QString::fromUtf8("万"))) {
        mult = 1000000.0;
    } else if (unitPart.startsWith(QString::fromUtf8("亿"))) {
        mult = 10000000000.0;
    } else if (unitPart.startsWith(QString::fromUtf8("千")) || unitPart.startsWith(QString::fromUtf8("仟"))) {
        mult = 100000.0;
    }
    const double rawCents = val * mult;
    if (rawCents > 9.0e15) return false;
    if (centsOut) *centsOut = static_cast<int64_t>(std::llround(rawCents));
    return true;
}

QString formatYuanFromCents(int64_t cents) {
    const int64_t y = cents / 100LL;
    const int rem = static_cast<int>(cents % 100LL);
    if (rem == 0) return QString::number(y);
    return QStringLiteral("%1.%2").arg(y).arg(rem, 2, 10, QChar('0'));
}

void checkRmbUpperLowerInBlock(const TextBlock& block, std::vector<Issue>& out) {
    if (block.textUtf8.empty()) return;
    const QString q = QString::fromUtf8(block.textUtf8.c_str());
    const auto cpMap = buildU16ToCp(q);

    // 模式 A：阿拉伯数字金额在前，括号/说明内跟人民币大写，例如：125,000元（大写：壹拾贰万叁仟元整）
    static const QRegularExpression kArabFirstRe(QString::fromUtf8(
        "(?:人民币\\s*)?[¥￥]?\\s*(\\d{1,3}(?:,\\d{3})+|\\d+)(?:\\.\\d{1,6})?\\s*(亿元|万元|千元|元)?\\s*"
        "[（\\(]\\s*(?:人民币)?(?:大写)?[：:\\s]*([零〇壹贰貳叁参參肆伍陆陸柒捌玖拾佰仟万萬亿億圆圓元角分整正]+)\\s*[）\\)]"));

    // 模式 B：中文大写金额在前，括号内跟阿拉伯数字金额，例如：人民币伍拾万元整（¥50,000.00元）
    static const QRegularExpression kUpperFirstRe(QString::fromUtf8(
        "(?:人民币)?(?:大写)?[：:\\s]*([零〇壹贰貳叁参參肆伍陆陸柒捌玖拾佰仟万萬亿億圆圓元角分整正]{3,})\\s*"
        "[（\\(]\\s*(?:人民币|小写)?[：:\\s]*[¥￥]?\\s*((\\d{1,3}(?:,\\d{3})+|\\d+)(?:\\.\\d{1,6})?)\\s*(亿元|万元|千元|元)?\\s*[）\\)]"));

    std::set<std::pair<uint32_t, uint32_t>> emitted;

    auto processMatch = [&](int startU16, int endU16,
                            const QString& arabRaw, const QString& arabUnit,
                            const QString& upperRaw) {
        int64_t arabCents = 0;
        int64_t upperCents = 0;
        if (!parseArabicAmountCents(arabRaw, arabUnit, &arabCents)) return;
        if (!parseChineseUpperCents(upperRaw, &upperCents)) return;
        if (arabCents == upperCents) return;

        const uint32_t sCp = cpMap[static_cast<size_t>(startU16)];
        const uint32_t eCp = cpMap[static_cast<size_t>(endU16)];
        if (!emitted.insert({sCp, eCp}).second) return;

        const QString expectedUpper = formatChineseUpperCents(arabCents);
        Issue iss;
        iss.category = "consistency";
        iss.severity = "error";
        iss.fixKind = FixKind::ReviewOnly;
        iss.safeToOfferApply = false;
        iss.anchor.blockId = block.id;
        iss.anchor.span = {sCp, eCp};
        iss.original = q.mid(startU16, endU16 - startU16).toStdString();
        iss.advisoryHint = QString::fromUtf8("核对大小写金额（按阿拉伯金额换算标准大写为“%1”）")
                               .arg(expectedUpper)
                               .toStdString();
        iss.explanation = QString::fromUtf8(
            "人民币大写金额“%1”（折合 %2 元）与阿拉伯数字金额“%3%4”（折合 %5 元）不一致；"
            "若以阿拉伯数字为准，标准大写应为“%6”，请人工核实真实金额。")
            .arg(upperRaw,
                 formatYuanFromCents(upperCents),
                 arabRaw,
                 arabUnit,
                 formatYuanFromCents(arabCents),
                 expectedUpper)
            .toStdString();
        out.push_back(std::move(iss));
    };

    {
        static const QRegularExpression kExtractNumRe(QStringLiteral("[¥￥]?\\s*([\\d,]+(?:\\.\\d+)?)"));
        auto it = kArabFirstRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString full = m.captured(0);
            // 取左括号前的完整数字部分（含小数）
            const int parenPos = std::max(full.indexOf(QChar('(')), full.indexOf(QChar(0xFF08)));
            const QString leftPart = parenPos > 0 ? full.left(parenPos) : full;
            const auto nm = kExtractNumRe.match(leftPart);
            if (!nm.hasMatch()) continue;
            const QString numStr = nm.captured(1);
            const QString unitStr = m.captured(2);
            // 若阿拉伯侧既无货币符号也无“元/万元”单位，避免误匹配普通编号
            if (unitStr.isEmpty() && !leftPart.contains(QChar(0x00A5)) &&
                !leftPart.contains(QChar(0xFFE5)) &&
                !leftPart.contains(QString::fromUtf8("人民币"))) {
                continue;
            }
            processMatch(m.capturedStart(0), m.capturedEnd(0), numStr, unitStr, m.captured(3));
        }
    }
    {
        auto it = kUpperFirstRe.globalMatch(q);
        while (it.hasNext()) {
            const auto m = it.next();
            const QString full = m.captured(0);
            const QString unitStr = m.captured(4);
            if (unitStr.isEmpty() && !full.contains(QChar(0x00A5)) &&
                !full.contains(QChar(0xFFE5)) &&
                !full.contains(QString::fromUtf8("元"))) {
                continue;
            }
            processMatch(m.capturedStart(0), m.capturedEnd(0), m.captured(2), unitStr, m.captured(1));
        }
    }
}

struct ParsedNumericCell {
    bool isNumeric = false;
    double value = 0.0;
    int decimals = 0;
    QString unit;
    const TextBlock* primaryBlock = nullptr;
    QString rawText;
};

bool parseSingleCellNumber(const QString& cellText, ParsedNumericCell& out) {
    QString s = cellText.trimmed();
    if (s.isEmpty()) return false;
    if (s == QStringLiteral("-") || s == QString::fromUtf8("—") || s == QString::fromUtf8("——")) {
        // 统计表中以短横表示 0
        out.isNumeric = true;
        out.value = 0.0;
        out.decimals = 0;
        out.unit.clear();
        return true;
    }
    static const QRegularExpression kCellNumRe(QString::fromUtf8(
        "^([+-]?(?:\\d{1,3}(?:,\\d{3})+|\\d+)(?:\\.(\\d+))?)\\s*(%|亿元|万元|千元|元|万人|人|项|个|件|台|套|公顷|亩)?$"));
    const auto m = kCellNumRe.match(s);
    if (!m.hasMatch()) return false;
    QString numClean = m.captured(1);
    numClean.remove(',');
    bool ok = false;
    const double v = numClean.toDouble(&ok);
    if (!ok || !std::isfinite(v)) return false;
    out.isNumeric = true;
    out.value = v;
    out.decimals = m.captured(2).size();
    out.unit = m.captured(3);
    return true;
}

QString normalizeHeaderLabel(const QString& s) {
    QString t = s;
    t.remove(QRegularExpression(QStringLiteral("\\s+")));
    t.remove(QChar(0x3000));
    return t;
}

bool isTotalLabel(const QString& norm) {
    return norm == QString::fromUtf8("合计") || norm == QString::fromUtf8("总计");
}

bool isSubtotalOrBreakdownLabel(const QString& norm) {
    return norm.contains(QString::fromUtf8("小计")) ||
           norm.startsWith(QString::fromUtf8("其中")) ||
           norm.contains(QString::fromUtf8("平均")) ||
           norm.contains(QString::fromUtf8("均值"));
}

QString formatCleanDouble(double v, int decimals) {
    const int d = std::clamp(decimals, 0, 6);
    QString s = QString::number(v, 'f', d);
    if (d > 0) {
        while (s.endsWith(QChar('0'))) s.chop(1);
        if (s.endsWith(QChar('.'))) s.chop(1);
    }
    return s;
}

void checkTablesArithmetic(const std::vector<TextBlock>& doc, std::vector<Issue>& out) {
    struct CellRecord {
        QString text;
        int gridSpan = 1;
        const TextBlock* block = nullptr;
    };
    std::map<int, std::map<std::pair<int, int>, CellRecord>> tables;
    std::set<int> unsafeTables;

    for (const auto& b : doc) {
        if (b.role != "table" || b.tableId <= 0) continue;
        for (const auto& nt : b.notes) {
            if (nt.find("vMerge") != std::string::npos || nt.find("嵌套表格") != std::string::npos) {
                unsafeTables.insert(b.tableId);
            }
        }
        auto& cell = tables[b.tableId][{b.tableRow, b.tableCol}];
        const QString qt = QString::fromUtf8(b.textUtf8.c_str()).trimmed();
        if (!cell.block) {
            cell.block = &b;
            cell.gridSpan = std::max(1, b.gridSpan);
            cell.text = qt;
        } else if (!qt.isEmpty()) {
            if (!cell.text.isEmpty()) cell.text += QChar(' ');
            cell.text += qt;
        }
    }

    for (const auto& tblKv : tables) {
        const int tblId = tblKv.first;
        if (unsafeTables.count(tblId)) continue;
        const auto& grid = tblKv.second;
        int maxRow = 0, maxCol = 0;
        for (const auto& cKv : grid) {
            maxRow = std::max(maxRow, cKv.first.first);
            maxCol = std::max(maxCol, cKv.first.second + cKv.second.gridSpan - 1);
        }
        if (maxRow < 2 || maxCol < 1) continue;

        auto getCell = [&](int r, int c) -> const CellRecord* {
            const auto it = grid.find({r, c});
            return (it == grid.end()) ? nullptr : &it->second;
        };

        // (A) 纵向列合计核验：查找首列为“合计 / 总计”的汇总行
        for (int rTot = 2; rTot <= maxRow; ++rTot) {
            const CellRecord* lblCell = getCell(rTot, 0);
            if (!lblCell) continue;
            const QString normLbl = normalizeHeaderLabel(lblCell->text);
            if (!isTotalLabel(normLbl)) continue;
            const int dataColStart = std::max(1, lblCell->gridSpan);

            // 检查上方数据行是否含“小计/其中/均值”避免双重累加误报
            bool hasSubRow = false;
            for (int r = 1; r < rTot; ++r) {
                if (const CellRecord* rc0 = getCell(r, 0)) {
                    if (isSubtotalOrBreakdownLabel(normalizeHeaderLabel(rc0->text))) {
                        hasSubRow = true;
                        break;
                    }
                }
            }
            if (hasSubRow) continue;

            for (int c = dataColStart; c <= maxCol; ++c) {
                // 若表头明确标注为“占比/同比/环比/增幅/率/均价/单价/序号”，不适用简单求和（占比 100% 除外）
                QString colHdr;
                if (const CellRecord* hc = getCell(0, c)) colHdr = normalizeHeaderLabel(hc->text);
                if (colHdr.contains(QString::fromUtf8("序号")) ||
                    colHdr.contains(QString::fromUtf8("编号")) ||
                    colHdr.contains(QString::fromUtf8("同比")) ||
                    colHdr.contains(QString::fromUtf8("环比")) ||
                    colHdr.contains(QString::fromUtf8("增幅")) ||
                    colHdr.contains(QString::fromUtf8("增长率")) ||
                    colHdr.contains(QString::fromUtf8("平均")) ||
                    colHdr.contains(QString::fromUtf8("单价"))) {
                    continue;
                }

                const CellRecord* totCell = getCell(rTot, c);
                if (!totCell || !totCell->block || totCell->gridSpan != 1) continue;
                ParsedNumericCell totNum;
                if (!parseSingleCellNumber(totCell->text, totNum) || totCell->text.trimmed() == QStringLiteral("-")) {
                    continue;
                }

                // 若第 0 行也是同单位纯数字且 (0,0) 非表头词，则从第 0 行起累加，否则从第 1 行起累加
                int rStart = 1;
                if (const CellRecord* r0c = getCell(0, c)) {
                    ParsedNumericCell n0;
                    const CellRecord* r00 = getCell(0, 0);
                    const QString h00 = r00 ? normalizeHeaderLabel(r00->text) : QString();
                    if (parseSingleCellNumber(r0c->text, n0) &&
                        !h00.contains(QString::fromUtf8("项目")) &&
                        !h00.contains(QString::fromUtf8("部门")) &&
                        !h00.contains(QString::fromUtf8("单位")) &&
                        !h00.contains(QString::fromUtf8("类别")) &&
                        !h00.contains(QString::fromUtf8("名称")) &&
                        !h00.contains(QString::fromUtf8("指标"))) {
                        rStart = 0;
                    }
                }
                if (rTot - rStart < 2) continue;

                double sum = 0.0;
                int maxDec = totNum.decimals;
                bool allValid = true;
                int nonZeroAddends = 0;
                for (int r = rStart; r < rTot; ++r) {
                    const CellRecord* itemCell = getCell(r, c);
                    if (!itemCell || itemCell->gridSpan != 1) { allValid = false; break; }
                    ParsedNumericCell itemNum;
                    if (!parseSingleCellNumber(itemCell->text, itemNum)) { allValid = false; break; }
                    if (!itemNum.unit.isEmpty() && !totNum.unit.isEmpty() && itemNum.unit != totNum.unit) {
                        allValid = false;
                        break;
                    }
                    sum += itemNum.value;
                    maxDec = std::max(maxDec, itemNum.decimals);
                    if (std::fabs(itemNum.value) > 1e-12) ++nonZeroAddends;
                }
                if (!allValid || nonZeroAddends == 0) continue;

                const bool isPctCol = (totNum.unit == QStringLiteral("%") ||
                                       colHdr.contains(QString::fromUtf8("占比")) ||
                                       colHdr.contains(QString::fromUtf8("比重")));
                const int nRows = rTot - rStart;
                const double tol = (isPctCol ? std::max(1, nRows) : 1) * 0.51 * std::pow(10.0, -maxDec);
                const double diff = sum - totNum.value;
                if (std::fabs(diff) <= tol) continue;

                const uint32_t cpLen = blockCpCount(*totCell->block);
                if (cpLen == 0) continue;

                const QString sumStr = formatCleanDouble(sum, maxDec) + totNum.unit;
                const QString diffStr = (diff > 0 ? QStringLiteral("+") : QString()) +
                                        formatCleanDouble(diff, maxDec) + totNum.unit;
                Issue iss;
                iss.category = "consistency";
                iss.severity = "warning";
                iss.fixKind = FixKind::ReviewOnly;
                iss.safeToOfferApply = false;
                iss.anchor.blockId = totCell->block->id;
                iss.anchor.span = {0, cpLen};
                iss.original = totCell->block->textUtf8;
                iss.advisoryHint = QString::fromUtf8("核对列合计（上方 %1 项累加实为 %2，差额 %3）")
                                       .arg(nRows)
                                       .arg(sumStr, diffStr)
                                       .toStdString();
                iss.explanation = QString::fromUtf8(
                    "表格第 %1 列“%2”行的汇总值（%3）与上方 %4 行分项数值累加结果（%5）不符（差额 %6），请人工核对表格数据。")
                    .arg(c + 1)
                    .arg(normLbl,
                         totCell->text.trimmed())
                    .arg(nRows)
                    .arg(sumStr, diffStr)
                    .toStdString();
                out.push_back(std::move(iss));
            }
        }

        // (B) 横向行合计核验：若表头末列（maxCol >= 2）为“合计 / 总计”
        if (maxCol >= 2) {
            const CellRecord* rightHdr = getCell(0, maxCol);
            if (rightHdr && isTotalLabel(normalizeHeaderLabel(rightHdr->text))) {
                int cStart = 1;
                if (const CellRecord* h0 = getCell(0, 0)) {
                    const QString nh0 = normalizeHeaderLabel(h0->text);
                    if (nh0.contains(QString::fromUtf8("序号")) || nh0 == QString::fromUtf8("编号")) {
                        cStart = 2; // 跳过序号列与名称列
                    }
                }
                bool hasSubCol = false;
                for (int c = cStart; c < maxCol; ++c) {
                    if (const CellRecord* hc = getCell(0, c)) {
                        const QString nh = normalizeHeaderLabel(hc->text);
                        if (isSubtotalOrBreakdownLabel(nh) || nh.contains(QString::fromUtf8("占比")) ||
                            nh.contains(QString::fromUtf8("同比")) || nh.contains(QString::fromUtf8("增幅"))) {
                            hasSubCol = true;
                            break;
                        }
                    }
                }
                if (!hasSubCol && maxCol - cStart >= 2) {
                    for (int r = 1; r <= maxRow; ++r) {
                        const CellRecord* totCell = getCell(r, maxCol);
                        if (!totCell || !totCell->block || totCell->gridSpan != 1) continue;
                        ParsedNumericCell totNum;
                        if (!parseSingleCellNumber(totCell->text, totNum) ||
                            totCell->text.trimmed() == QStringLiteral("-")) {
                            continue;
                        }
                        double sum = 0.0;
                        int maxDec = totNum.decimals;
                        bool allValid = true;
                        for (int c = cStart; c < maxCol; ++c) {
                            const CellRecord* ic = getCell(r, c);
                            if (!ic || ic->gridSpan != 1) { allValid = false; break; }
                            ParsedNumericCell inum;
                            if (!parseSingleCellNumber(ic->text, inum)) { allValid = false; break; }
                            if (!inum.unit.isEmpty() && !totNum.unit.isEmpty() && inum.unit != totNum.unit) {
                                allValid = false;
                                break;
                            }
                            sum += inum.value;
                            maxDec = std::max(maxDec, inum.decimals);
                        }
                        if (!allValid) continue;
                        const double tol = 0.51 * std::pow(10.0, -maxDec);
                        const double diff = sum - totNum.value;
                        if (std::fabs(diff) <= tol) continue;

                        const uint32_t cpLen = blockCpCount(*totCell->block);
                        if (cpLen == 0) continue;
                        const QString sumStr = formatCleanDouble(sum, maxDec) + totNum.unit;
                        Issue iss;
                        iss.category = "consistency";
                        iss.severity = "warning";
                        iss.fixKind = FixKind::ReviewOnly;
                        iss.safeToOfferApply = false;
                        iss.anchor.blockId = totCell->block->id;
                        iss.anchor.span = {0, cpLen};
                        iss.original = totCell->block->textUtf8;
                        iss.advisoryHint = QString::fromUtf8("核对行合计（同行分项累加实为 %1）")
                                               .arg(sumStr)
                                               .toStdString();
                        iss.explanation = QString::fromUtf8(
                            "表格第 %1 行末列“合计”值（%2）与同行左侧 %3 项数值累加结果（%4）不符，请人工核对。")
                            .arg(r + 1)
                            .arg(totCell->text.trimmed())
                            .arg(maxCol - cStart)
                            .arg(sumStr)
                            .toStdString();
                        out.push_back(std::move(iss));
                    }
                }
            }
        }
    }
}

void checkProseBreakdownSums(const TextBlock& block, std::vector<Issue>& out) {
    if (block.role == "table" || block.textUtf8.empty()) return;
    const QString q = QString::fromUtf8(block.textUtf8.c_str());
    const auto cpMap = buildU16ToCp(q);

    // 按句号/分号/问号/叹号/换行切分单句，只在单句封闭总分结构内核对
    static const QRegularExpression kSentSplitRe(QString::fromUtf8("[^。；！？\\n]+[。；！？]?"));
    static const QRegularExpression kPreTotalRe(QString::fromUtf8(
        "(总投资|总预算|总经费|总金额|资金总额|总面积|合计|总计|共计)\\s*(?:为|达)?\\s*"
        "(\\d+(?:\\.\\d+)?)\\s*(亿元|万元|千元|元|公顷|万亩|亩|平方米)"
        "[^。；]*?，\\s*其中[：:\\s]*([^。；]+)"));
    static const QRegularExpression kPostTotalRe(QString::fromUtf8(
        "([^。；]+?)，\\s*(合计|总计|共计)\\s*(?:为)?\\s*(\\d+(?:\\.\\d+)?)\\s*(亿元|万元|千元|元|公顷|万亩|亩|平方米|万人|人|名|项|个|台|套|件|家|所|辆|%)"));
    static const QRegularExpression kApproxOrOpenRe(QString::fromUtf8(
        "(等|其余|其他|其它|约|左右|以上|以下|余|近|超|逾|至少|不足|含|包括)"));

    auto sentIt = kSentSplitRe.globalMatch(q);
    while (sentIt.hasNext()) {
        const auto sm = sentIt.next();
        const QString sent = sm.captured(0);
        const int sentBaseU16 = sm.capturedStart(0);

        // (1) 前置总数 + “，其中 A x1 <unit>、B x2 <unit>”（限定资金/面积等互斥量纲，且无“等/其余/约”开放词）
        auto m1 = kPreTotalRe.match(sent);
        if (m1.hasMatch()) {
            const QString breakdown = m1.captured(4);
            if (!kApproxOrOpenRe.match(m1.captured(0)).hasMatch()) {
                const QString unit = m1.captured(3);
                const QString totStr = m1.captured(2);
                const double totVal = totStr.toDouble();
                const int totDec = totStr.contains('.') ? (totStr.size() - totStr.indexOf('.') - 1) : 0;

                const QRegularExpression itemRe(
                    QStringLiteral("(\\d+(?:\\.(\\d+))?)\\s*") + QRegularExpression::escape(unit));
                // 检查分项段内是否混有其他不同单位或裸数字（如年份/占比），若有则跳过以防误判
                static const QRegularExpression kAnyNumRe(QStringLiteral("\\d+(?:\\.\\d+)?"));
                int unitItemCount = 0;
                int rawNumCount = 0;
                auto anyIt = kAnyNumRe.globalMatch(breakdown);
                while (anyIt.hasNext()) { anyIt.next(); ++rawNumCount; }

                double sum = 0.0;
                int maxDec = totDec;
                auto itItem = itemRe.globalMatch(breakdown);
                while (itItem.hasNext()) {
                    const auto im = itItem.next();
                    sum += im.captured(1).toDouble();
                    maxDec = std::max(maxDec, im.captured(2).size());
                    ++unitItemCount;
                }
                if (unitItemCount >= 2 && unitItemCount == rawNumCount) {
                    const double tol = 0.51 * std::pow(10.0, -maxDec);
                    if (std::fabs(sum - totVal) > tol) {
                        const int sU16 = sentBaseU16 + m1.capturedStart(2);
                        const int eU16 = sentBaseU16 + m1.capturedEnd(3);
                        const QString sumStr = formatCleanDouble(sum, maxDec) + unit;
                        Issue iss;
                        iss.category = "consistency";
                        iss.severity = "warning";
                        iss.fixKind = FixKind::ReviewOnly;
                        iss.safeToOfferApply = false;
                        iss.anchor.blockId = block.id;
                        iss.anchor.span = {cpMap[static_cast<size_t>(sU16)], cpMap[static_cast<size_t>(eU16)]};
                        iss.original = q.mid(sU16, eU16 - sU16).toStdString();
                        iss.advisoryHint = QString::fromUtf8("核对总分加总（后文 %1 项分项之和为 %2）")
                                               .arg(unitItemCount)
                                               .arg(sumStr)
                                               .toStdString();
                        iss.explanation = QString::fromUtf8(
                            "句内总分数值不闭合：前文总数为“%1%2”，但“其中”列出的 %3 项分项累加之和为 %4，请核实是否有遗漏分项或数值笔误。")
                            .arg(totStr, unit)
                            .arg(unitItemCount)
                            .arg(sumStr)
                            .toStdString();
                        out.push_back(std::move(iss));
                        continue;
                    }
                }
            }
        }

        // (2) 后置汇总：“A x1 <unit>、B x2 <unit>、C x3 <unit>，合计/总计/共计 X <unit>”
        auto m2 = kPostTotalRe.match(sent);
        if (m2.hasMatch() && !kApproxOrOpenRe.match(m2.captured(1)).hasMatch()) {
            const QString listPart = m2.captured(1);
            const QString unit = m2.captured(4);
            const QString totStr = m2.captured(3);
            const double totVal = totStr.toDouble();
            const int totDec = totStr.contains('.') ? (totStr.size() - totStr.indexOf('.') - 1) : 0;

            const QRegularExpression itemRe(
                QStringLiteral("(\\d+(?:\\.(\\d+))?)\\s*") + QRegularExpression::escape(unit));
            static const QRegularExpression kAnyNumRe(QStringLiteral("\\d+(?:\\.\\d+)?"));
            int unitItemCount = 0;
            int rawNumCount = 0;
            auto anyIt = kAnyNumRe.globalMatch(listPart);
            while (anyIt.hasNext()) { anyIt.next(); ++rawNumCount; }

            double sum = 0.0;
            int maxDec = totDec;
            auto itItem = itemRe.globalMatch(listPart);
            while (itItem.hasNext()) {
                const auto im = itItem.next();
                sum += im.captured(1).toDouble();
                maxDec = std::max(maxDec, im.captured(2).size());
                ++unitItemCount;
            }
            if (unitItemCount >= 2 && unitItemCount == rawNumCount) {
                const double tol = (unit == QStringLiteral("%") ? unitItemCount : 1) *
                                   0.51 * std::pow(10.0, -maxDec);
                if (std::fabs(sum - totVal) > tol) {
                    const int sU16 = sentBaseU16 + m2.capturedStart(2);
                    const int eU16 = sentBaseU16 + m2.capturedEnd(4);
                    const QString sumStr = formatCleanDouble(sum, maxDec) + unit;
                    Issue iss;
                    iss.category = "consistency";
                    iss.severity = "warning";
                    iss.fixKind = FixKind::ReviewOnly;
                    iss.safeToOfferApply = false;
                    iss.anchor.blockId = block.id;
                    iss.anchor.span = {cpMap[static_cast<size_t>(sU16)], cpMap[static_cast<size_t>(eU16)]};
                    iss.original = q.mid(sU16, eU16 - sU16).toStdString();
                    iss.advisoryHint = QString::fromUtf8("核对合计数（前文 %1 项累加之和为 %2）")
                                           .arg(unitItemCount)
                                           .arg(sumStr)
                                           .toStdString();
                    iss.explanation = QString::fromUtf8(
                        "句末“%1”数值（%2%3）与前文并列 %4 项数值累加之和（%5）不一致，请人工核实。")
                        .arg(m2.captured(2), totStr, unit)
                        .arg(unitItemCount)
                        .arg(sumStr)
                        .toStdString();
                    out.push_back(std::move(iss));
                }
            }
        }
    }
}

}  // namespace

std::vector<Issue> R20NumericArithmetic::check(const TextBlock& block,
                                               const std::vector<TextBlock>& doc) const {
    const auto all = checkDocument(doc.empty() ? std::vector<TextBlock>{block} : doc);
    std::vector<Issue> filtered;
    for (const auto& iss : *all) {
        if (iss.anchor.blockId == block.id) filtered.push_back(iss);
    }
    return filtered;
}

std::optional<std::vector<Issue>> R20NumericArithmetic::checkDocument(
        const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    for (const auto& b : doc) {
        if (b.role == "header" || b.role == "footer" || b.role == "footnote") continue;
        checkRmbUpperLowerInBlock(b, out);
        checkProseBreakdownSums(b, out);
    }
    checkTablesArithmetic(doc, out);
    return out;
}

}  // namespace proofreader::rules
