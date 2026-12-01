// R06 标题编号跳号：一级“一、”/二级“（一）”/三级“1.”。
// 新一级重置二级三级；新二级重置三级。首条编号不要求为 1。
// 仅识别块首编号，正文“一是…二是…”不视为标题。
#include "detectors.h"
#include <QString>
#include <QRegularExpression>
#include <string>
#include <map>

namespace proofreader::rules {

namespace {
const QRegularExpression& headingPattern(const QString& pattern) {
    thread_local std::map<QString, QRegularExpression> expressions;
    return expressions.try_emplace(pattern, pattern).first->second;
}
// 中文数字 1..999（一、九十九、一百、一百二十三）
int parseCnNumber(const std::string& s) {
    auto cpAt = [](const std::string& w, size_t i) -> uint32_t {
        if (i >= w.size()) return UINT32_MAX;
        const unsigned char b = (unsigned char)w[i];
        if (b < 0xE0) return UINT32_MAX;
        if (b < 0xF0)
            return ((b & 0x0F) << 12) | (((unsigned char)w[i + 1] & 0x3F) << 6) |
                   (((unsigned char)w[i + 2] & 0x3F));
        return UINT32_MAX;
    };
    int total = 0, current = 0;
    size_t i = 0;
    while (i < s.size()) {
        const uint32_t c = cpAt(s, i);
        if (c == UINT32_MAX) break;
        switch (c) {
            case 0x4E00: current = current * 10 + 1; break;  // 一
            case 0x4E8C: current = current * 10 + 2; break;  // 二
            case 0x4E09: current = current * 10 + 3; break;  // 三
            case 0x56DB: current = current * 10 + 4; break;  // 四
            case 0x4E94: current = current * 10 + 5; break;  // 五
            case 0x516D: current = current * 10 + 6; break;  // 六
            case 0x4E03: current = current * 10 + 7; break;  // 七
            case 0x516B: current = current * 10 + 8; break;  // 八
            case 0x4E5D: current = current * 10 + 9; break;  // 九
            case 0x5341:                            // 十
                if (current == 0) current = 1;
                total += current * 10;
                current = 0;
                break;
            case 0x767E:                            // 百
                if (current == 0) current = 1;
                total += current * 100;
                current = 0;
                break;
            default: return -1;
        }
        i += 3;
    }
    return total + current;
}

std::string formatCnNumber(int v) {
    if (v <= 0 || v >= 1000) return std::to_string(v);
    static const char* kDigits[] = {"", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    std::string res;
    int h = v / 100;
    int t = (v % 100) / 10;
    int o = v % 10;
    if (h > 0) {
        res += kDigits[h];
        res += "百";
        if (t == 0 && o > 0) res += "零";
    }
    if (t > 0) {
        if (!(h == 0 && t == 1)) res += kDigits[t];
        res += "十";
    }
    if (o > 0) res += kDigits[o];
    return res;
}
}  // namespace

std::vector<Issue> R06HeadingNumber::check(const TextBlock& block, const std::vector<TextBlock>& doc) const {
    std::vector<Issue> result;
    auto all = checkDocument(doc);
    for (auto& issue : *all)
        if (issue.anchor.blockId == block.id) result.push_back(std::move(issue));
    return result;
}

std::optional<std::vector<Issue>> R06HeadingNumber::checkDocument(const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    int lastNum[4] = {0, 0, 0, 0};  // 1..3 级上一编号
    auto resetBelow = [&](int level) {
        for (int l = level + 1; l <= 3; ++l) lastNum[l] = 0;
    };
    auto report = [&](const TextBlock& b, uint32_t s, uint32_t e,
                      const std::string& msg, const std::string& sug) {
        Issue it;
        it.category = "structure";
        it.severity = "warning";
        it.anchor.blockId = b.id;
        it.anchor.span = {s, e};
        it.original = blockSlice(b, s, e);
        it.suggestion = sug;
        it.explanation = msg;
        out.push_back(std::move(it));
    };

    // 单次按文档顺序遍历，复用各级编号状态。
    bool deeperSeen[4] = {false, false, false, false};  // 该级之后是否出现过更深层
    for (const TextBlock& b : doc) {
        const QString text = QString::fromUtf8(b.textUtf8.c_str());
        auto toCp = [&](int u16Index) -> uint32_t {
            uint32_t c = 0;
            for (int k = 0; k < u16Index && k < text.size(); ++k) {
                const uint16_t u = text.at(k).unicode();
                if (u < 0xDC00 || u > 0xDFFF) ++c;
            }
            return c;
        };

        int level = 0;
        uint32_t spanEnd = 0;
        int num = -1;
        enum class Style { None, ChapterCn, ChapterNum, CnDun, CnParen, SubSec, NumDot };
        Style style = Style::None;
        QString unitChar;
        QString subPrefix;
        QString tailSep;

        if (const QRegularExpressionMatch m =
                headingPattern(QStringLiteral("^第([一二三四五六七八九十百]+|\\d{1,3})([章节条款项])"))
                    .match(text, 0);
            m.hasMatch()) {
            level = 1;
            spanEnd = toCp(m.capturedEnd());
            const QString numStr = m.captured(1);
            unitChar = m.captured(2);
            bool ok = false;
            int v = numStr.toInt(&ok);
            if (ok) { num = v; style = Style::ChapterNum; }
            else { num = parseCnNumber(numStr.toStdString()); style = Style::ChapterCn; }
        } else if (const QRegularExpressionMatch m =
                headingPattern(QStringLiteral("^[一二三四五六七八九十百]+、"))
                    .match(text, 0);
            m.hasMatch()) {
            level = 1;
            spanEnd = toCp(m.capturedEnd());
            num = parseCnNumber(text.left(m.capturedEnd() - 1).toStdString());
            style = Style::CnDun;
        } else if (const QRegularExpressionMatch m =
                       headingPattern(QStringLiteral("^（[一二三四五六七八九十百]+）"))
                           .match(text, 0);
                   m.hasMatch()) {
            level = 2;
            spanEnd = toCp(m.capturedEnd());
            num = parseCnNumber(text.mid(1, m.capturedEnd() - 2).toStdString());
            style = Style::CnParen;
        } else if (const QRegularExpressionMatch m =
                       headingPattern(QStringLiteral("^(\\d{1,3}\\.)(\\d{1,3})([.\\s　])"))
                           .match(text, 0);
                   m.hasMatch()) {
            level = 2;
            spanEnd = toCp(m.capturedEnd());
            subPrefix = m.captured(1);
            tailSep = m.captured(3);
            bool ok = false;
            num = m.captured(2).toInt(&ok);
            style = Style::SubSec;
            if (!ok || num <= 0) { level = 0; }
        } else if (const QRegularExpressionMatch m =
                       headingPattern(QStringLiteral("^(\\d{1,3})([.、])"))
                           .match(text, 0);
                   m.hasMatch()) {
            level = 3;
            spanEnd = toCp(m.capturedEnd());
            num = m.captured(1).toInt();
            tailSep = m.captured(2);
            style = Style::NumDot;
        }
        if (level == 0 || num <= 0) {
            continue;
        }

        auto makeSuggestion = [&](int expected) -> std::string {
            switch (style) {
                case Style::ChapterCn:
                    return "第" + formatCnNumber(expected) + unitChar.toStdString();
                case Style::ChapterNum:
                    return "第" + std::to_string(expected) + unitChar.toStdString();
                case Style::CnDun:
                    return formatCnNumber(expected) + "、";
                case Style::CnParen:
                    return "（" + formatCnNumber(expected) + "）";
                case Style::SubSec:
                    return subPrefix.toStdString() + std::to_string(expected) + tailSep.toStdString();
                case Style::NumDot:
                    return std::to_string(expected) + tailSep.toStdString();
                default:
                    return "";
            }
        };

        // 先读取“该级之后是否出现过更深层”（用于判定编号重复是否实为层级返回）
        const bool repeatAfterDeeper = deeperSeen[level];
        // 出现更深层标题 → 允许该层编号在返回时重复（如“二、”的子项后再见“二、”
        // 视为层级回退而非硬错，保守处理）
        for (int l = 1; l < level; ++l) deeperSeen[l] = true;
        deeperSeen[level] = false;
        resetBelow(level);
        for (int l = level + 1; l <= 3; ++l) deeperSeen[l] = false;

        if (lastNum[level] > 0) {
            const std::string sug = makeSuggestion(lastNum[level] + 1);
            if (num == lastNum[level] && !repeatAfterDeeper)
                report(b, 0, spanEnd, "编号重复，请检查", sug);
            else if (num > lastNum[level] + 1)
                report(b, 0, spanEnd,
                       "编号跳号（前一个为第" + std::to_string(lastNum[level]) +
                           "项），请检查", sug);
            else if (level == 2 && num < lastNum[level])
                report(b, 0, spanEnd, "编号回退，请检查", sug);
        }
        lastNum[level] = num;
    }
    return out;
}

}  // namespace proofreader::rules
