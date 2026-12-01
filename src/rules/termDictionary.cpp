#include "rules/termDictionary.h"

#include "builtinTerminologyJson.inc"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>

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
                && v.status != "protected") {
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
    acReady_ = false;
    if (entries_.empty())
        return;
    ac_.resize(1);
    // 构建 trie（按码点序列）
    for (int e = 0; e < static_cast<int>(entries_.size()); ++e) {
        for (int v = 0; v < static_cast<int>(entries_[e].variants.size()); ++v) {
            const std::string& name = entries_[e].variants[v].name;
            const std::vector<uint32_t> cps = utf8ToCodePoints(name);
            if (cps.empty())
                continue;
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
            ac_[state].out.push_back(AcOut{e, v, static_cast<int>(cps.size())});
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
