// R07 附件引用一致性（T4）：正文引用“附件N”但全文未找到对应附件条目时提示。
// 文档级规则：抽取全文的附件引用与附件清单，仅在当前块上报本块内的引用。
// 仅提示、不自动修改（autofix_safe=false）；无网络请求。
#include "detectors.h"
#include "consistency/consistency.h"
#include <QRegularExpression>
#include <QString>
#include <map>
#include <set>

namespace proofreader::rules {

namespace {

int cnNumToInt(const QString& s) {
    // 使用码点构造键，避免 CJK char 字面量被 g++ 折叠为错误的多字符常量。
    static const QChar kTen(0x5341);  // 十
    static const std::map<QChar, int> k = {
        {QChar(0x4E00), 1}, {QChar(0x4E8C), 2}, {QChar(0x4E09), 3}, {QChar(0x56DB), 4},
        {QChar(0x4E94), 5}, {QChar(0x516D), 6}, {QChar(0x4E03), 7}, {QChar(0x516B), 8},
        {QChar(0x4E5D), 9},
    };
    if (s.isEmpty()) return 0;
    if (s.contains(kTen)) {
        int tens = 0, ones = 0;
        if (s.startsWith(kTen)) {
            tens = 1;
            if (s.size() > 1) {
                auto it = k.find(s.at(1));
                if (it != k.end()) ones = it->second;
            }
        } else {
            auto it = k.find(s.at(0));
            tens = (it != k.end()) ? it->second : 0;
            if (s.size() > 2) {
                auto it2 = k.find(s.at(2));
                if (it2 != k.end()) ones = it2->second;
            }
        }
        return tens * 10 + ones;
    }
    auto it = k.find(s.at(0));
    return (it != k.end()) ? it->second : 0;
}

// 去掉条目前的编号标记：“1.”“1、”“（1）”“一、”等
QString stripItemMarker(const QString& line) {
    static const QRegularExpression marker(
        QStringLiteral("^\\s*[（(]?\\s*(\\d{1,2}|[一二三四五六七八九十]{1,3})\\s*[)）.、．:：]?\\s*"));
    return line.trimmed().replace(marker, QStringLiteral("")).trimmed();
}

struct AttachmentScan {
    std::set<std::string> listBlocks;  // 附件清单块（引用扫描时跳过）
    std::vector<std::pair<std::string, uint32_t>> items;  // (块id, 序号 1 起)
    std::vector<std::pair<std::string, uint32_t>> refs;  // (块id, 序号 0=无编号)
    std::vector<std::pair<std::string, std::string>> refSpans;  // (块id, 原文)
    std::vector<std::pair<std::string, std::pair<uint32_t, uint32_t>>> refPos;  // 与 refs 对齐
};

AttachmentScan scanAttachments(const std::vector<TextBlock>& doc) {
    AttachmentScan scan;
    const QRegularExpression listHead(
        QStringLiteral("附件[:：]"));
    const QRegularExpression itemLine(
        QStringLiteral("^[（(]?\\s*(\\d{1,2}|[一二三四五六七八九十]{1,3})\\s*[)）.、．]"));
    const QRegularExpression refNum(
        QStringLiteral("附件(\\d{1,2}|[一二三四五六七八九十]{1,3})"));
    const QRegularExpression refBare(
        QStringLiteral("附件(?!\\d|[一二三四五六七八九十]|[:：])"));
    bool inList = false;
    int itemNo = 0;
    for (size_t bi = 0; bi < doc.size(); ++bi) {
        const TextBlock& b = doc[bi];
        const QString text = QString::fromUtf8(b.textUtf8.c_str());
        const std::vector<uint32_t> cpMap =
            consistency::buildUtf16ToCpMap(text);
        auto toCp = [&](int u16) -> uint32_t {
            if (u16 < 0 || u16 >= int(cpMap.size())) return 0;
            return cpMap[u16];
        };
        // 附件清单块（“附件：1.《X》；2.《Y》”），其后以编号行开头的块视为续行
        const auto head = listHead.match(text);
        if (!inList && head.hasMatch()) {
            inList = true;
            scan.listBlocks.insert(b.id);
            const QString rest = text.mid(head.capturedEnd());
            for (const QString& part : rest.split(QRegularExpression("[；;\\n]+"))) {
                const QString item = stripItemMarker(part);
                if (!item.isEmpty()) {
                    ++itemNo;
                    scan.items.emplace_back(b.id, static_cast<uint32_t>(itemNo));
                }
            }
            continue;
        }
        if (inList && itemLine.match(text).hasMatch()) {
            scan.listBlocks.insert(b.id);
            const QString item = stripItemMarker(text);
            if (!item.isEmpty()) {
                ++itemNo;
                scan.items.emplace_back(b.id, static_cast<uint32_t>(itemNo));
            }
            continue;
        }
        inList = false;
        // 正文引用
        auto addRef = [&](int u16Start, int u16End, int num) {
            scan.refs.emplace_back(b.id, static_cast<uint32_t>(num));
            scan.refSpans.emplace_back(
                b.id, text.mid(u16Start, u16End - u16Start).toStdString());
            scan.refPos.emplace_back(b.id,
                                    std::make_pair(toCp(u16Start),
                                                   toCp(u16End)));
        };
        auto it = refNum.globalMatch(text);
        std::set<int> consumed;
        while (it.hasNext()) {
            const auto m = it.next();
            int num = m.captured(1).toInt();
            if (num == 0) num = cnNumToInt(m.captured(1));
            addRef(m.capturedStart(), m.capturedEnd(), num);
            consumed.insert(m.capturedStart());
        }
        auto bit = refBare.globalMatch(text);
        while (bit.hasNext()) {
            const auto m = bit.next();
            if (!consumed.count(m.capturedStart())) addRef(m.capturedStart(),
                                                            m.capturedEnd(), 0);
        }
    }
    return scan;
}

}  // namespace

std::vector<Issue> R07Attachment::check(const TextBlock& block, const std::vector<TextBlock>& doc) const {
    std::vector<Issue> result;
    auto all = checkDocument(doc);
    for (auto& issue : *all)
        if (issue.anchor.blockId == block.id) result.push_back(std::move(issue));
    return result;
}

std::optional<std::vector<Issue>> R07Attachment::checkDocument(const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    const AttachmentScan scan = scanAttachments(doc);
    for (size_t i = 0; i < scan.refs.size(); ++i) {
        const uint32_t refNo = scan.refs[i].second;
        const uint32_t itemCount = static_cast<uint32_t>(scan.items.size());
        const bool missing =
            (refNo == 0) ? (itemCount == 0) : (itemCount < refNo);
        if (!missing) continue;
        Issue issue;
        issue.category = "consistency";
        issue.severity = "warning";
        issue.fixKind = FixKind::ReviewOnly;
        issue.anchor.blockId = scan.refs[i].first;
        issue.anchor.span = {scan.refPos[i].second.first,
                            scan.refPos[i].second.second};
        issue.original = scan.refSpans[i].second;
        issue.suggestion = "";
        issue.advisoryHint = (refNo == 0)
            ? "在落款前补充“附件：……”清单或核对附件"
            : ("补充第 " + std::to_string(refNo) + " 项附件清单或核对序号");
        if (refNo == 0)
            issue.explanation = "正文提及附件，但全文未找到附件条目，请核对";
        else if (itemCount == 0)
            issue.explanation = "正文引用“" + scan.refSpans[i].second +
                                "”，但全文未找到附件清单，请核对";
        else
            issue.explanation = "正文引用“" + scan.refSpans[i].second +
                                "”，但附件清单仅 " +
                                std::to_string(itemCount) + " 项，请核对";
        out.push_back(std::move(issue));
    }
    return out;
}

}  // namespace proofreader::rules
