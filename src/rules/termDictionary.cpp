#include "rules/termDictionary.h"

#include "builtinTerminologyJson.inc"
#include "common/unicode.h"
#include "inference/cscDecoder.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <set>
#include <unordered_set>

namespace proofreader {
namespace rules {
namespace {

std::vector<uint32_t> utf8ToCodePoints(const std::string& s)
{
    std::vector<uint32_t> cps;
    cps.reserve(s.size() / 2 + 1);
    for (size_t i = 0; i < s.size();) {
        unsigned char b = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        size_t len = 1;
        if (b < 0x80) {
            cp = b;
        } else if ((b & 0xE0) == 0xC0) {
            cp = b & 0x1F;
            len = 2;
        } else if ((b & 0xF0) == 0xE0) {
            cp = b & 0x0F;
            len = 3;
        } else if ((b & 0xF8) == 0xF0) {
            cp = b & 0x07;
            len = 4;
        } else {
            ++i;
            continue; // 非法字节：跳过
        }
        if (i + len > s.size())
            break;
        bool ok = true;
        for (size_t k = 1; k < len; ++k) {
            unsigned char c = static_cast<unsigned char>(s[i + k]);
            if ((c & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (c & 0x3F);
        }
        if (!ok) {
            ++i;
            continue;
        }
        cps.push_back(cp);
        i += len;
    }
    return cps;
}

uint64_t packBigram(uint32_t a, uint32_t b) {
    return (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
}

bool isHanCp(uint32_t cp) {
    return cp >= 0x4E00 && cp <= 0x9FFF;
}

bool isAgencyTailCp(uint32_t cp) {
    switch (cp) {
        case U'局': case U'委': case U'部': case U'厅': case U'院':
        case U'署': case U'办': case U'会': case U'行': case U'处':
        case U'科': case U'所': case U'馆': case U'府': case U'司':
            return true;
        default:
            return false;
    }
}

const inference::ConfusionSet& sharedTermConfusionSet() {
    static const inference::ConfusionSet kSet = [] {
        inference::ConfusionSet cs;
        cs.addClusterUtf8("据局椐俱剧拒距");
        cs.addClusterUtf8("革格阁隔葛");
        cs.addClusterUtf8("化华划话画桦");
        cs.addClusterUtf8("境镜竟敬静径净");
        cs.addClusterUtf8("督都睹赌堵");
        return cs;
    }();
    return kSet;
}

std::vector<std::string> splitCsvFields(const std::string& line, char delim) {
    std::vector<std::string> fields;
    std::string cur;
    bool inQuotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                cur.push_back(c);
            }
        } else {
            if (c == '"' && cur.empty()) {
                inQuotes = true;
            } else if (c == delim) {
                fields.push_back(std::move(cur));
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
    }
    fields.push_back(std::move(cur));
    for (auto& f : fields) {
        const QString qf = QString::fromUtf8(f.c_str()).trimmed();
        f = qf.toStdString();
    }
    return fields;
}

std::string escapeCsvField(const std::string& s) {
    if (s.find_first_of(",\"\r\n\t") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string normalizeCsvStatus(const std::string& raw) {
    const QString q = QString::fromUtf8(raw.c_str()).trimmed().toLower();
    if (q.isEmpty() || q == QStringLiteral("abbreviation") || q == QStringLiteral("abbr") ||
        q.contains(QString::fromUtf8("简称")) || q.contains(QString::fromUtf8("别名"))) {
        return "abbreviation";
    }
    if (q == QStringLiteral("historical") || q.contains(QString::fromUtf8("历史")) ||
        q.contains(QString::fromUtf8("旧称"))) {
        return "historical";
    }
    if (q == QStringLiteral("forbidden") || q == QStringLiteral("reject") ||
        q.contains(QString::fromUtf8("禁用")) || q.contains(QString::fromUtf8("慎用")) ||
        q.contains(QString::fromUtf8("错敏"))) {
        return "forbidden";
    }
    if (q == QStringLiteral("protected") || q == QStringLiteral("accept") ||
        q.contains(QString::fromUtf8("保护")) || q.contains(QString::fromUtf8("白名单"))) {
        return "protected";
    }
    if (q == QStringLiteral("current") || q.contains(QString::fromUtf8("现行")) ||
        q.contains(QString::fromUtf8("规范"))) {
        return "current";
    }
    return {};
}

} // namespace

TermDictionary TermDictionary::load(const std::string& jsonText)
{
    TermDictionary dict;
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(QByteArray(jsonText.c_str(), static_cast<int>(jsonText.size())), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        dict.warnings_.push_back(QString("专名词典 JSON 解析失败：%1").arg(err.errorString()).toStdString());
        return dict;
    }
    const QJsonObject root = doc.object();
    dict.version_ = root.value("version").toString("0.0.0").toStdString();
    const QJsonArray terms = root.value("terms").toArray();
    for (const QJsonValue& tv : terms) {
        if (!tv.isObject()) {
            dict.warnings_.push_back("专名词典 terms 含非对象项，跳过");
            continue;
        }
        const QJsonObject to = tv.toObject();
        TermEntry e;
        e.id = to.value("id").toString().toStdString();
        e.canonical = to.value("canonical").toString().toStdString();
        e.notes = to.value("notes").toString().toStdString();
        if (e.canonical.empty()) {
            dict.warnings_.push_back(QString("专名词典条目 %1 缺少 canonical，跳过").arg(e.id.c_str()).toStdString());
            continue;
        }
        const QJsonArray vs = to.value("variants").toArray();
        for (const QJsonValue& vj : vs) {
            if (!vj.isObject())
                continue;
            const QJsonObject vo = vj.toObject();
            TermVariant v;
            v.name = vo.value("name").toString().toStdString();
            v.status = vo.value("status").toString("current").toStdString();
            v.validFrom = vo.value("valid_from").toString().toStdString();
            v.validTo = vo.value("valid_to").toString().toStdString();
            if (v.name.empty())
                continue;
            if (v.status != "current" && v.status != "historical" && v.status != "abbreviation"
                && v.status != "forbidden" && v.status != "protected") {
                dict.warnings_.push_back(QString("专名词典 %1 变体状态未知：%2，跳过")
                                            .arg(e.id.c_str(), v.status.c_str())
                                            .toStdString());
                continue;
            }
            e.variants.push_back(v);
        }
        const QJsonArray ps = to.value("protected").toArray();
        for (const QJsonValue& pj : ps) {
            TermVariant v;
            v.name = pj.toString().toStdString();
            v.status = "protected";
            if (!v.name.empty())
                e.variants.push_back(v);
        }
        dict.entries_.push_back(e);
    }
    dict.buildAc();
    return dict;
}

void TermDictionary::buildAc()
{
    ac_.clear();
    fuzzyTargets_.clear();
    prefix2Index_.clear();
    suffix2Index_.clear();
    acReady_ = false;
    if (entries_.empty())
        return;
    ac_.resize(1);

    auto insertTriePattern = [&](const std::vector<uint32_t>& cps, int eIdx, int vIdx) {
        if (cps.empty()) return;
        int state = 0;
        for (uint32_t c : cps) {
            auto it = ac_[state].next.find(c);
            if (it == ac_[state].next.end()) {
                ac_.push_back(AcNode());
                int ns = static_cast<int>(ac_.size()) - 1;
                ac_[state].next[c] = ns;
                state = ns;
            } else {
                state = it->second;
            }
        }
        ac_[state].out.push_back(AcOut{eIdx, vIdx, static_cast<int>(cps.size())});
    };

    // 构建 trie（按码点序列）+ 专名近音形近模糊检错二元索引
    std::unordered_set<std::string> seenFuzzyCanon;
    for (int e = 0; e < static_cast<int>(entries_.size()); ++e) {
        bool canonInVariants = false;
        for (int v = 0; v < static_cast<int>(entries_[e].variants.size()); ++v) {
            const std::string& name = entries_[e].variants[v].name;
            if (name == entries_[e].canonical) canonInVariants = true;
            insertTriePattern(utf8ToCodePoints(name), e, v);
        }
        const std::vector<uint32_t> canonCps = utf8ToCodePoints(entries_[e].canonical);
        // 若用户仅填了 canonical 而未在 variants 重复登记 current，隐式登记进 AC 自动机（v = -1 表示 canonical 自身）
        if (!canonInVariants && !canonCps.empty()) {
            insertTriePattern(canonCps, e, -1);
        }

        // 仅对 >=5 汉字（或 4 汉字且以部/委/局/厅等机构字结尾）的规范全称构建模糊索引
        if (canonCps.size() >= 4 && canonCps.size() <= 24 &&
            std::all_of(canonCps.begin(), canonCps.end(), isHanCp) &&
            (canonCps.size() >= 5 || isAgencyTailCp(canonCps.back())) &&
            seenFuzzyCanon.insert(entries_[e].canonical).second) {
            const int fIdx = static_cast<int>(fuzzyTargets_.size());
            fuzzyTargets_.push_back(FuzzyTarget{e, entries_[e].canonical, canonCps});
            prefix2Index_[packBigram(canonCps[0], canonCps[1])].push_back(fIdx);
            suffix2Index_[packBigram(canonCps[canonCps.size() - 2], canonCps[canonCps.size() - 1])].push_back(fIdx);
        }
    }
    // BFS 构建 fail 链接并传播输出
    std::vector<int> queue;
    for (auto& kv : ac_[0].next)
        queue.push_back(kv.second);
    size_t head = 0;
    while (head < queue.size()) {
        const int p = queue[head++];
        AcNode& pn = ac_[p];
        for (auto& kv : pn.next) {
            const uint32_t ch = kv.first;
            const int c = kv.second;
            AcNode* f = &ac_[pn.fail];
            while (f != &ac_[0] && f->next.find(ch) == f->next.end())
                f = &ac_[f->fail];
            auto fit = f->next.find(ch);
            if (fit != f->next.end() && fit->second != c) {
                ac_[c].fail = fit->second;
            }
            for (const AcOut& o : ac_[ac_[c].fail].out)
                ac_[c].out.push_back(o);
            queue.push_back(c);
        }
    }
    acReady_ = true;
}

std::vector<TermDictionary::Match> TermDictionary::match(const std::string& textUtf8, bool suppressNested) const
{
    std::vector<Match> res;
    if (!acReady_)
        return res;
    const std::vector<uint32_t> cps = utf8ToCodePoints(textUtf8);
    int state = 0;
    for (uint32_t i = 0; i < cps.size(); ++i) {
        const uint32_t c = cps[i];
        auto it = ac_[state].next.find(c);
        while (state != 0 && it == ac_[state].next.end()) {
            state = ac_[state].fail;
            it = ac_[state].next.find(c);
        }
        if (it != ac_[state].next.end())
            state = it->second;
        else
            state = 0;
        for (const AcOut& o : ac_[state].out) {
            if (o.variant < 0)
                continue; // 隐式登记的 canonical 占位节点不作为外部变体输出
            if (o.len > static_cast<int>(i) + 1)
                continue;
            const uint32_t start = i + 1 - static_cast<uint32_t>(o.len);
            const uint32_t end = i + 1; // 半开区间 [start, end)
            res.push_back(Match{start, end, o.entry, o.variant});
        }
    }
    if (!suppressNested) return res;
    // 同一词条内，被更长匹配完全覆盖的短匹配视为同一实体的长名命中，抑制之
    // （例如“人民银行”是“中国人民银行”的后缀，不应重复提示），避免误报。
    std::vector<Match> kept;
    for (const Match& m : res) {
        bool covered = false;
        for (const Match& o : res) {
            if (o.entryIndex == m.entryIndex && &o != &m && o.startCp <= m.startCp &&
                m.endCp <= o.endCp &&
                (o.endCp - o.startCp) > (m.endCp - m.startCp)) {
                covered = true;
                break;
            }
        }
        if (!covered)
            kept.push_back(m);
    }
    return kept;
}

std::vector<TermDictionary::FuzzyMatch> TermDictionary::matchFuzzy(const std::string& textUtf8) const
{
    std::vector<FuzzyMatch> out;
    if (!acReady_ || fuzzyTargets_.empty() || textUtf8.empty())
        return out;

    const std::vector<uint32_t> cps = utf8ToCodePoints(textUtf8);
    if (cps.size() < 4) return out;

    // 收集精确匹配覆盖区间（含隐式 canonical、protected、variants），任何与精确词条重叠的区间绝不触发模糊报错
    std::vector<std::pair<uint32_t, uint32_t>> exactSpans;
    {
        int state = 0;
        for (uint32_t i = 0; i < cps.size(); ++i) {
            const uint32_t c = cps[i];
            auto it = ac_[state].next.find(c);
            while (state != 0 && it == ac_[state].next.end()) {
                state = ac_[state].fail;
                it = ac_[state].next.find(c);
            }
            state = (it != ac_[state].next.end()) ? it->second : 0;
            for (const AcOut& o : ac_[state].out) {
                if (o.len <= static_cast<int>(i) + 1) {
                    const uint32_t s = i + 1 - static_cast<uint32_t>(o.len);
                    exactSpans.emplace_back(s, i + 1);
                }
            }
        }
    }

    auto overlapsExactOrEmitted = [&](uint32_t s, uint32_t e) {
        for (const auto& sp : exactSpans) {
            if (s < sp.second && sp.first < e) return true;
        }
        for (const auto& fm : out) {
            if (s < fm.endCp && fm.startCp < e) return true;
        }
        return false;
    };

    // 依据抽屉原理：长度 >= 4 的规范专名发生 1 字音形误写或相邻双字颠倒时，首 2-gram 或尾 2-gram 必有一个精确命中
    std::set<std::pair<uint32_t, int>> tested;
    const auto& conf = sharedTermConfusionSet();

    auto tryCandidateAt = [&](uint32_t startPos, int fIdx) {
        const auto& target = fuzzyTargets_[static_cast<size_t>(fIdx)];
        const uint32_t L = static_cast<uint32_t>(target.cps.size());
        if (startPos + L > cps.size()) return;
        if (!tested.insert({startPos, fIdx}).second) return;
        if (overlapsExactOrEmitted(startPos, startPos + L)) return;

        std::vector<uint32_t> diffOffsets;
        for (uint32_t k = 0; k < L; ++k) {
            if (!isHanCp(cps[startPos + k])) return;
            if (cps[startPos + k] != target.cps[k]) {
                diffOffsets.push_back(k);
                if (diffOffsets.size() > 2) return;
            }
        }
        if (diffOffsets.empty()) return;

        bool validFuzzy = false;
        bool isSwap = false;
        if (diffOffsets.size() == 1) {
            const uint32_t k = diffOffsets[0];
            if (conf.areConfusable(cps[startPos + k], target.cps[k])) {
                validFuzzy = true;
            }
        } else if (diffOffsets.size() == 2 && diffOffsets[1] == diffOffsets[0] + 1) {
            const uint32_t k = diffOffsets[0];
            if (cps[startPos + k] == target.cps[k + 1] &&
                cps[startPos + k + 1] == target.cps[k]) {
                validFuzzy = true;
                isSwap = true;
            }
        }
        if (!validFuzzy) return;

        FuzzyMatch fm;
        fm.startCp = startPos;
        fm.endCp = startPos + L;
        fm.entryIndex = target.entryIndex;
        fm.matchedSurface = unicode::sliceCp(textUtf8, startPos, startPos + L);
        fm.canonicalTarget = target.canonicalUtf8;
        fm.isTransposition = isSwap;
        out.push_back(std::move(fm));
    };

    for (uint32_t i = 0; i + 1 < cps.size(); ++i) {
        const uint64_t bg = packBigram(cps[i], cps[i + 1]);
        auto pit = prefix2Index_.find(bg);
        if (pit != prefix2Index_.end()) {
            for (int fIdx : pit->second) {
                tryCandidateAt(i, fIdx);
            }
        }
        auto sit = suffix2Index_.find(bg);
        if (sit != suffix2Index_.end()) {
            for (int fIdx : sit->second) {
                const uint32_t L = static_cast<uint32_t>(fuzzyTargets_[static_cast<size_t>(fIdx)].cps.size());
                if (i + 2 >= L) {
                    tryCandidateAt(i + 2 - L, fIdx);
                }
            }
        }
    }
    return out;
}

std::vector<TermEntry> TermDictionary::parseCsv(const std::string& csvUtf8,
                                                std::vector<std::string>* warningsOut)
{
    std::vector<TermEntry> entries;
    std::unordered_map<std::string, size_t> indexByCanonical;

    std::string clean = csvUtf8;
    if (clean.size() >= 3 &&
        static_cast<unsigned char>(clean[0]) == 0xEF &&
        static_cast<unsigned char>(clean[1]) == 0xBB &&
        static_cast<unsigned char>(clean[2]) == 0xBF) {
        clean.erase(0, 3);
    }

    size_t pos = 0;
    int lineNo = 0;
    while (pos <= clean.size()) {
        size_t nl = clean.find('\n', pos);
        std::string line = (nl == std::string::npos) ? clean.substr(pos) : clean.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        ++lineNo;

        const QString qTrim = QString::fromUtf8(line.c_str()).trimmed();
        if (!qTrim.isEmpty() && !qTrim.startsWith(QChar('#'))) {
            const char delim = (line.find('\t') != std::string::npos && line.find(',') == std::string::npos)
                                   ? '\t'
                                   : ',';
            const auto cols = splitCsvFields(line, delim);
            if (!cols.empty() && !cols[0].empty()) {
                const QString c0Lower = QString::fromUtf8(cols[0].c_str()).toLower();
                if (lineNo == 1 &&
                    (c0Lower == QStringLiteral("canonical") ||
                     c0Lower.contains(QString::fromUtf8("规范全称")) ||
                     c0Lower.contains(QString::fromUtf8("规范名称")) ||
                     c0Lower.contains(QString::fromUtf8("规范表述")))) {
                    if (nl == std::string::npos) break;
                    pos = nl + 1;
                    continue;
                }

                const std::string& canonical = cols[0];
                const std::string variant = cols.size() >= 2 ? cols[1] : "";
                const std::string rawStatus = cols.size() >= 3 ? cols[2] : "";
                const std::string notes = cols.size() >= 4 ? cols[3] : "";
                std::string normStatus = normalizeCsvStatus(rawStatus);
                if (normStatus.empty()) {
                    if (warningsOut) {
                        warningsOut->push_back("CSV 第 " + std::to_string(lineNo) +
                                               " 行类型未知（" + rawStatus + "），已按简称处理");
                    }
                    normStatus = "abbreviation";
                }

                size_t eIdx = 0;
                const auto fit = indexByCanonical.find(canonical);
                if (fit == indexByCanonical.end()) {
                    eIdx = entries.size();
                    indexByCanonical[canonical] = eIdx;
                    TermEntry ne;
                    ne.id = "csv." + std::to_string(eIdx + 1);
                    ne.canonical = canonical;
                    ne.notes = notes;
                    entries.push_back(std::move(ne));
                } else {
                    eIdx = fit->second;
                    if (entries[eIdx].notes.empty() && !notes.empty()) {
                        entries[eIdx].notes = notes;
                    }
                }

                if (!variant.empty()) {
                    auto& vs = entries[eIdx].variants;
                    const bool dup = std::any_of(vs.begin(), vs.end(), [&](const TermVariant& tv) {
                        return tv.name == variant;
                    });
                    if (!dup) {
                        vs.push_back(TermVariant{variant, normStatus, "", ""});
                    }
                }
            }
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return entries;
}

std::string TermDictionary::toCsv(const std::vector<TermEntry>& entries)
{
    std::string out = "规范全称,变体或禁用词,类型,备注说明\n";
    for (const auto& e : entries) {
        if (e.canonical.empty()) continue;
        if (e.variants.empty()) {
            out += escapeCsvField(e.canonical) + ",,current," + escapeCsvField(e.notes) + "\n";
            continue;
        }
        for (const auto& v : e.variants) {
            out += escapeCsvField(e.canonical) + "," +
                   escapeCsvField(v.name) + "," +
                   escapeCsvField(v.status) + "," +
                   escapeCsvField(e.notes) + "\n";
        }
    }
    return out;
}

const char* builtInTerminologyJson()
{
    return kBuiltInTerminologyJson;
}

void TermDictionary::merge(const TermDictionary& other)
{
    for (const auto& w : other.warnings_)
        warnings_.push_back(w);
    if (other.entries_.empty())
        return;
    for (const auto& oe : other.entries_) {
        int found = -1;
        for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
            if ((!oe.id.empty() && entries_[i].id == oe.id) ||
                entries_[i].canonical == oe.canonical) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            entries_.push_back(oe);
        } else {
            TermEntry& dst = entries_[found];
            if (!oe.notes.empty())
                dst.notes = oe.notes;
            for (const auto& ov : oe.variants) {
                bool vFound = false;
                for (auto& dv : dst.variants) {
                    if (dv.name == ov.name) {
                        dv = ov;  // 用户词典变体优先级更高
                        vFound = true;
                        break;
                    }
                }
                if (!vFound)
                    dst.variants.push_back(ov);
            }
        }
    }
    buildAc();
}

std::string TermDictionary::toJson(const std::vector<TermEntry>& entries,
                                   const std::string& packageName,
                                   const std::string& version)
{
    QJsonObject root;
    root.insert(QStringLiteral("package"), QString::fromUtf8(packageName.c_str()));
    root.insert(QStringLiteral("version"), QString::fromUtf8(version.c_str()));
    QJsonArray arr;
    for (const auto& e : entries) {
        if (e.canonical.empty())
            continue;
        QJsonObject eo;
        eo.insert(QStringLiteral("id"), QString::fromUtf8(e.id.c_str()));
        eo.insert(QStringLiteral("canonical"), QString::fromUtf8(e.canonical.c_str()));
        eo.insert(QStringLiteral("notes"), QString::fromUtf8(e.notes.c_str()));
        QJsonArray vs;
        QJsonArray ps;
        for (const auto& v : e.variants) {
            if (v.name.empty())
                continue;
            if (v.status == "protected") {
                ps.append(QString::fromUtf8(v.name.c_str()));
            } else {
                QJsonObject vo;
                vo.insert(QStringLiteral("name"), QString::fromUtf8(v.name.c_str()));
                vo.insert(QStringLiteral("status"), QString::fromUtf8(v.status.c_str()));
                vo.insert(QStringLiteral("valid_from"), QString::fromUtf8(v.validFrom.c_str()));
                vo.insert(QStringLiteral("valid_to"), QString::fromUtf8(v.validTo.c_str()));
                vs.append(vo);
            }
        }
        eo.insert(QStringLiteral("variants"), vs);
        eo.insert(QStringLiteral("protected"), ps);
        arr.append(eo);
    }
    root.insert(QStringLiteral("terms"), arr);
    return QJsonDocument(root).toJson(QJsonDocument::Indented).toStdString();
}

} // namespace rules
} // namespace proofreader
