#include "rules/detectors.h"

#include <QRegularExpression>

#include <unordered_set>

namespace proofreader {
namespace rules {
namespace {

// 常见缩写/技术词白名单（小写比较）；Hunspell 词典未收录但不应提示的词。
const std::unordered_set<std::string>& whitelist()
{
    static const std::unordered_set<std::string> w = {
        "ok", "qt", "qstring", "qobject", "docx", "txt", "json", "xml", "html", "css",
        "pdf", "cli", "gui", "api", "url", "uri", "id", "sha", "utf8", "utf16", "onnx",
        "hunspell", "proofreader", "mvp", "gb", "gbt", "csc", "trie", "aho", "corasick",
        "sha256", "arm", "aarch64", "glibc", "cmake", "ctest", "x86", "arm64",
        "gdp", "cpi", "ppi", "km", "kg", "kw", "kwh", "mhz", "ghz", "ipv", "ai", "llm"
    };
    return w;
}

bool inWhitelist(const std::string& word)
{
    std::string low = word;
    for (auto& c : low)
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return whitelist().count(low) != 0;
}

} // namespace

R10EnglishTypo::R10EnglishTypo(const HunspellEngine& engine, std::vector<std::string> userWords)
    : engine_(engine)
{
    for (auto& w : userWords) {
        for (auto& c : w)
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        if (!w.empty())
            userWords_.insert(std::move(w));
    }
}

std::vector<Issue> R10EnglishTypo::check(const TextBlock& block, const std::vector<TextBlock>& doc) const
{
    Q_UNUSED(doc);
    std::vector<Issue> out;
    if (!engine_.available())
        return out; // 缺功能时不产出问题，也不崩溃
    const std::string& text = block.textUtf8;
    const uint32_t total = blockCpCount(block);
    const QString qtext = QString::fromUtf8(text.c_str(), static_cast<int>(text.size()));

    // UTF-16 码元偏移 → 码点偏移（QRegularExpression 偏移量是 UTF-16 码元；
    // 区间统一用码点，保证定位准确；BMP 内二者相同，仅代理对需合并）
    std::vector<uint32_t> cpAtU16(static_cast<std::size_t>(qtext.size()) + 1, 0);
    {
        uint32_t cp = 0;
        for (int i = 0; i < qtext.size(); ++i) {
            cpAtU16[static_cast<std::size_t>(i)] = cp;
            const QChar ch = qtext.at(i);
            if (ch.unicode() >= 0xD800 && ch.unicode() <= 0xDBFF && i + 1 < qtext.size() &&
                qtext.at(i + 1).unicode() >= 0xDC00 && qtext.at(i + 1).unicode() <= 0xDFFF)
                ++i; // 代理对占 2 个码元、1 个码点
            ++cp;
        }
        cpAtU16[static_cast<std::size_t>(qtext.size())] = cp;
    }
    const auto cpOf = [&](int u16pos) -> uint32_t {
        if (u16pos < 0)
            u16pos = 0;
        if (u16pos > qtext.size())
            u16pos = qtext.size();
        return cpAtU16[static_cast<std::size_t>(u16pos)];
    };
    const auto isAsciiDigitAt = [&](int u16pos) -> bool {
        if (u16pos < 0 || u16pos >= qtext.size())
            return false;
        const QChar ch = qtext.at(u16pos);
        return ch >= QChar('0') && ch <= QChar('9');
    };

    // 保护区间：URL 与含 / \ 的路径
    std::vector<std::pair<uint32_t, uint32_t>> protectedRanges;
    thread_local const QRegularExpression urlRe(QStringLiteral("https?://\\S+|www\\.[\\S]+"));
    auto it = urlRe.globalMatch(qtext);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart(0) >= 0)
            protectedRanges.push_back({cpOf(m.capturedStart(0)),
                                       cpOf(m.capturedStart(0) + m.capturedLength(0))});
    }
    // 路径：包含 / 或 \ 的连续非空白串
    thread_local const QRegularExpression pathRe(QStringLiteral("\\S+[/\\\\]\\S+"));
    it = pathRe.globalMatch(qtext);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart(0) >= 0)
            protectedRanges.push_back({cpOf(m.capturedStart(0)),
                                       cpOf(m.capturedStart(0) + m.capturedLength(0))});
    }
    auto inProtected = [&](uint32_t cp) {
        for (const auto& r : protectedRanges)
            if (cp >= r.first && cp < r.second)
                return true;
        return false;
    };

    // 扫描英文单词段（纯字母）
    thread_local const QRegularExpression wordRe(QStringLiteral("[A-Za-z]+"));
    it = wordRe.globalMatch(qtext);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const int bs = m.capturedStart(0);
        const int bl = m.capturedLength(0);
        if (bs < 0 || bl <= 0)
            continue;
        const uint32_t startCp = cpOf(bs);
        const uint32_t endCp = cpOf(bs + bl);
        if (endCp > total)
            continue;
        if (inProtected(startCp))
            continue;
        // 混合编号：紧邻数字则保护（如 model2、GB4 的字母部分）
        if (isAsciiDigitAt(bs - 1))
            continue;
        if (isAsciiDigitAt(bs + bl))
            continue;
        const std::string word = m.captured(0).toStdString();
        // 全大写视为缩写/专名保护
        bool allUpper = true;
        for (char c : word)
            if (c >= 'a' && c <= 'z') {
                allUpper = false;
                break;
            }
        if (allUpper)
            continue;
        std::string lowered = word;
        for (auto& c : lowered)
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        if (inWhitelist(word) || userWords_.count(lowered) != 0)
            continue;
        bool known = engine_.isKnown(word);
        std::vector<std::string> sugg;
        if (!known && !lowered.empty() && lowered[0] != word[0])
            known = engine_.isKnown(lowered);
        if (!known)
            sugg = engine_.suggest(word);
        if (known)
            continue;
        Issue iss;
        iss.anchor.blockId = block.id;
        iss.anchor.span = Span{startCp, endCp};
        iss.original = word;
        if (!sugg.empty()) {
            iss.fixKind = FixKind::Replace;
            iss.suggestion = sugg.front();
        } else {
            iss.fixKind = FixKind::ReviewOnly;
            iss.suggestion = "";
            iss.advisoryHint = QStringLiteral("人工核对英文拼写").toStdString();
        }
        std::string joined;
        for (std::size_t i = 0; i < sugg.size(); ++i) {
            if (i != 0)
                joined += ", ";
            joined += sugg[i];
        }
        iss.explanation =
            QString("疑似英文拼写错误“%1”%2。词典仅产候选建议，未修改原文。")
                .arg(word.c_str(),
                     joined.empty() ? QString() : QString("，候选：%1").arg(QString::fromUtf8(joined.c_str(), static_cast<int>(joined.size()))))
                .toStdString();
        out.push_back(std::move(iss));
    }
    return out;
}

std::unique_ptr<IRuleChecker> makeEnglishTypoDetector(const HunspellEngine& engine,
                                                      std::vector<std::string> userWords)
{
    return std::unique_ptr<IRuleChecker>(new R10EnglishTypo(engine, std::move(userWords)));
}

} // namespace rules
} // namespace proofreader
