// R08 公文结构要素（T4）：识别文种（通知/请示/报告/函）后，检查
// 标题/文号/主送/落款/日期 五要素是否齐备，缺失仅提示、不自动修改。
// 文档级规则：仅在标题锚点块（首个非空块）上报，避免跨块重复。
// 依据方向为 GB/T 9704-2012，具体条款未核验，故 source_type 用 product-rule。
#include "detectors.h"
#include "consistency/consistency.h"
#include <QRegularExpression>
#include <QString>
#include <algorithm>

namespace proofreader::rules {

namespace {

bool isBlankBlock(const TextBlock& b) {
    for (const unsigned char c : b.textUtf8)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != 0xA0)
            return false;
    return true;
}

bool allHanOnly(const std::string& text) {
    int n = 0;
    uint32_t i = 0;
    const uint32_t total = unicode::countCodePoints(text);
    if (total < 2 || total > 40) return false;
    while (i < total) {
        const uint32_t cp = unicode::codePointAt(text, i);
        if (!isHan(cp)) return false;
        ++n;
        ++i;
    }
    return n >= 2 && n <= 40;
}

// 主送机关行：以冒号结尾（：/:），其前为 2–40 个机关名用字符
// （汉字或 （）()、）。用码点判定，避免 QRegularExpression 的 \u 转义不生效。
bool isMainRecipientLine(const QString& text) {
    const QString t = text.trimmed();
    if (t.isEmpty()) return false;
    const QChar last = t.at(t.size() - 1);
    if (last != QChar(0xFF1A) && last != QChar(0x3A)) return false;
    const QString body = t.left(t.size() - 1);
    uint32_t count = 0;
    for (int i = 0; i < body.size(); ++i) {
        const uint32_t cp = body.at(i).unicode();
        const bool ok = isHan(cp) || cp == 0xFF08 || cp == 0xFF09 ||
                        cp == 0x28 || cp == 0x29 || cp == 0x3001;
        if (!ok) return false;
        ++count;
    }
    return count >= 2 && count <= 40;
}

}  // namespace

std::vector<Issue> R08OfficialStructure::check(
    const TextBlock& block, const std::vector<TextBlock>& doc) const {
    std::vector<Issue> out;
    // 标题锚点 = 首个非空块；仅在该块上报（文档级判定）
    int titleIdx = -1;
    for (size_t i = 0; i < doc.size(); ++i) {
        if (!isBlankBlock(doc[i])) {
            titleIdx = static_cast<int>(i);
            break;
        }
    }
    if (titleIdx < 0 || doc[titleIdx].id != block.id) return out;

    const QString title = QString::fromUtf8(doc[titleIdx].textUtf8.c_str());
    const char* docType = nullptr;
    for (const char* t : {"通知", "请示", "报告", "函"}) {
        if (title.contains(QString::fromUtf8(t))) {
            docType = t;
            break;
        }
    }
    if (!docType) return out;  // 非四类文种，不做结构判定（保守）

    const QRegularExpression wenHaoRe(
        QStringLiteral("[〔\\[（(]\\d{4}[〕\\]）)]\\s*\\d+号"));
    bool hasWenHao = false;
    bool hasMain = false;
    for (size_t i = 0; i < doc.size(); ++i) {
        const QString text =
            QString::fromUtf8(doc[i].textUtf8.c_str()).trimmed();
        if (text.isEmpty()) continue;
        if (!hasWenHao && wenHaoRe.match(text).hasMatch()) hasWenHao = true;
        if (i > static_cast<size_t>(titleIdx) && !hasMain) {
            // 主送机关：标题后首个“以冒号结尾、纯机关名”的短块
            // （含 〕/】 的视为文号行，跳过）
            if (text.contains(QChar(0x3011)) || text.contains(QChar(0x3010)))
                continue;
            if (isMainRecipientLine(text)) hasMain = true;
        }
    }
    // 落款：最后两个非空块中有“纯机关名”块
    bool hasSignature = false;
    {
        std::vector<int> nonEmpty;
        for (int i = static_cast<int>(doc.size()) - 1; i >= 0; --i)
            if (!isBlankBlock(doc[i])) nonEmpty.push_back(i);
        for (int k = 0; k < static_cast<int>(nonEmpty.size()) && k < 2; ++k) {
            const std::string& t = doc[nonEmpty[k]].textUtf8;
            if (allHanOnly(t)) hasSignature = true;
        }
    }
    // 日期：最后三个非空块中有完整日期
    bool hasDate = false;
    {
        std::vector<int> nonEmpty;
        for (int i = static_cast<int>(doc.size()) - 1; i >= 0; --i)
            if (!isBlankBlock(doc[i])) nonEmpty.push_back(i);
        for (int k = 0; k < static_cast<int>(nonEmpty.size()) && k < 3; ++k) {
            const QString t =
                QString::fromUtf8(doc[nonEmpty[k]].textUtf8.c_str());
            if (t.contains(QRegularExpression(
                    QStringLiteral("\\d{4}年\\d{1,2}月\\d{1,2}日")))) {
                hasDate = true;
                break;
            }
        }
    }

    // 汇总缺失要素后在标题锚点上报一条合并 issue。
    // 若分别上报，各 issue 的 sourceId+span+original 相同，会被
    // IssueAggregator::aggregate 去重折叠，故此处合并为一条。
    std::vector<std::string> missing;
    std::vector<std::string> hints;
    if (!hasWenHao) {
        missing.push_back("文号");
        hints.push_back("请补充发文字号（如：国办发〔2026〕12号）");
    }
    if (!hasMain) {
        missing.push_back("主送机关");
        hints.push_back("请在标题后补充主送机关（如：各市、县（区）人民政府：）");
    }
    if (!hasSignature) {
        missing.push_back("落款");
        hints.push_back("请在文末补充发文机关署名");
    }
    if (!hasDate) {
        missing.push_back("成文日期");
        hints.push_back("请在文末补充成文日期（如：2026年1月2日）");
    }
    if (missing.empty()) return out;

    const uint32_t cp = blockCpCount(block);
    std::string missJoined;
    for (size_t i = 0; i < missing.size(); ++i) {
        if (i) missJoined += "、";
        missJoined += missing[i];
    }
    Issue issue;
    issue.category = "structure";
    issue.severity = "warning";
    issue.fixKind = FixKind::ReviewOnly;
    issue.anchor.span = {0, std::min<uint32_t>(40, cp)};
    issue.original = blockSlice(block, 0, issue.anchor.span.endCp);
    issue.suggestion = "";
    issue.advisoryHint = hints.front();
    issue.explanation = QString::fromUtf8("文种“%1”缺少要素：%2，请人工核对"
                                          "（GB/T 9704-2012 方向，具体条款未核验）")
                            .arg(QString::fromUtf8(docType),
                                 QString::fromStdString(missJoined))
                            .toStdString();
    out.push_back(std::move(issue));
    return out;
}

}  // namespace proofreader::rules
