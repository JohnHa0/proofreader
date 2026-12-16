// DOCX 副本回写事务实现（T6/P3）。
// 红线：只读源、只产新副本、绝不覆盖、原子落盘、逐字节保留未修改部件。
// 任何不确定（定位失败/内容不一致/修订文本/非白名单）→ 保守跳过或拒绝。
#include "export/docxCopyWriter.h"

#include <zip.h>

#include <QByteArray>
#include <QDateTime>
#include <QRegularExpression>
#include <QString>
#include <QXmlStreamReader>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>
#include <string>
#include <unistd.h>
#include <vector>

namespace proofreader::exporter {

namespace {

struct Member {
    std::string name;
    std::string data;
};

bool isSafeZipName(const std::string& name) {
    if (name.empty() || name[0] == '/') return false;
    if (name.find('\\') != std::string::npos) return false;
    size_t pos = 0;
    while (pos <= name.size()) {
        size_t slash = name.find('/', pos);
        std::string seg =
            name.substr(pos, slash == std::string::npos ? std::string::npos
                                                         : slash - pos);
        if (seg == "..") return false;
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    return true;
}

bool readMembers(const std::string& path, const SecurityLimits& lim,
                 std::vector<Member>& out, std::string& err) {
    int ze = 0;
    zip_t* za = zip_open(path.c_str(), ZIP_RDONLY, &ze);
    if (!za) { err = "无法打开 ZIP（不是有效的 docx？）"; return false; }
    zip_int64_t n = zip_get_num_entries(za, 0);
    if (n < 0) { zip_close(za); err = "读取 ZIP 失败"; return false; }
    if (n > static_cast<zip_int64_t>(lim.maxZipMembers)) {
        zip_close(za); err = "ZIP 成员数过多"; return false;
    }
    uint64_t unzipped = 0, compressed = 0;
    for (zip_int64_t i = 0; i < n; ++i) {
        zip_stat_t st;
        if (zip_stat_index(za, static_cast<zip_uint64_t>(i), 0, &st) != 0) {
            zip_close(za); err = "ZIP stat 失败"; return false;
        }
        if (!isSafeZipName(st.name ? st.name : "")) {
            zip_close(za); err = "拒绝 ZIP 路径穿越成员"; return false;
        }
        unzipped += st.size;
        compressed += st.comp_size;
        if (unzipped > lim.maxUnzippedBytes) {
            zip_close(za); err = "解压后内容过大"; return false;
        }
    }
    if (compressed > 0 &&
        static_cast<double>(unzipped) / static_cast<double>(compressed) >
            lim.maxCompressionRatio) {
        zip_close(za); err = "压缩比过高（疑似压缩炸弹）"; return false;
    }
    out.clear();
    out.reserve(static_cast<size_t>(n));
    for (zip_int64_t i = 0; i < n; ++i) {
        zip_stat_t st;
        if (zip_stat_index(za, static_cast<zip_uint64_t>(i), 0, &st) != 0) {
            zip_close(za); err = "ZIP stat 失败"; return false;
        }
        Member m;
        m.name = st.name ? st.name : "";
        m.data.resize(static_cast<size_t>(st.size));
        zip_file_t* zf = zip_fopen_index(za, static_cast<zip_uint64_t>(i), 0);
        if (!zf) { zip_close(za); err = "读取 ZIP 成员失败"; return false; }
        zip_int64_t got = 0;
        while (got < st.size) {
            zip_int64_t r = zip_fread(zf, m.data.data() + got,
                                      static_cast<zip_uint64_t>(st.size - got));
            if (r < 0) {
                zip_fclose(zf); zip_close(za); err = "读取 ZIP 成员失败";
                return false;
            }
            got += r;
        }
        zip_fclose(zf);
        out.push_back(std::move(m));
    }
    zip_close(za);
    return true;
}

// ---------- XML 文本内容转义/反转义（仅文本节点）----------

std::string xmlEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (const unsigned char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            default: o += static_cast<char>(c); break;
        }
    }
    return o;
}

std::string xmlAttrEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (const unsigned char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\'': o += "&apos;"; break;
            default: o += static_cast<char>(c); break;
        }
    }
    return o;
}

void utf8Append(std::string& o, unsigned int cp) {
    if (cp < 0x80) {
        o += static_cast<char>(cp);
    } else if (cp < 0x800) {
        o += static_cast<char>(0xC0 | (cp >> 6));
        o += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        o += static_cast<char>(0xE0 | (cp >> 12));
        o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        o += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        o += static_cast<char>(0xF0 | (cp >> 18));
        o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        o += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::string xmlUnescape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i);
            if (semi != std::string::npos && semi - i <= 10) {
                std::string ent = s.substr(i, semi - i + 1);
                if (ent == "&amp;") o += '&';
                else if (ent == "&lt;") o += '<';
                else if (ent == "&gt;") o += '>';
                else if (ent == "&quot;") o += '"';
                else if (ent == "&apos;") o += '\'';
                else if (ent.size() > 3 && ent[2] == '#') {
                    std::string d = ent.substr(3, ent.size() - 4);
                    unsigned long cp = 0;
                    bool ok = true;
                    if (!d.empty()) {
                        if (d[0] == 'x' || d[0] == 'X')
                            cp = std::stoul(d.substr(1), nullptr, 16);
                        else
                            cp = std::stoul(d, nullptr, 10);
                    } else {
                        ok = false;
                    }
                    if (ok && cp < 0x110000) {
                        utf8Append(o, static_cast<unsigned int>(cp));
                    } else {
                        o += ent;  // 无法解析 → 原样保留（保守）
                    }
                    i = semi + 1;
                    continue;
                } else {
                    o += ent;  // 未知实体 → 原样保留（保守）
                    i = semi + 1;
                    continue;
                }
            }
        }
        o += s[i];
        ++i;
    }
    return o;
}

// ---------- UTF-8 码点辅助 ----------

int utf8Len(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

size_t cpCount(const std::string& s) {
    size_t off = 0, cp = 0;
    while (off < s.size()) { off += utf8Len(static_cast<unsigned char>(s[off])); ++cp; }
    return cp;
}

size_t cpByteOffset(const std::string& s, size_t i) {
    size_t off = 0, cp = 0;
    while (cp < i && off < s.size()) {
        off += utf8Len(static_cast<unsigned char>(s[off]));
        ++cp;
    }
    return off < s.size() ? off : s.size();
}

// ---------- 目标 w:t 定位（镜像 reader 的 wtCounter 计数）----------

struct TargetLoc {
    bool found = false;
    bool isDel = false;
    bool selfClosing = false;
    size_t contentStart = 0;  // raw 内容首字节（tag '>' 之后）
    size_t contentEnd = 0;    // raw 内容末字节（'</w:t>' 的 '<' 之前）
    std::string decoded;      // QXmlStreamReader 解码后的文本
};

// 在 part 原始字节中定位第 targetWtIndex 个 w:t/w:delText（0 基，仅 w:p 内计数）。
bool locateTarget(const std::string& partRaw, uint32_t targetWtIndex,
                  TargetLoc& out, std::string& err) {
    const QByteArray raw(partRaw.data(), static_cast<qsizetype>(partRaw.size()));
    // 构建 UTF-16 码元 -> 原始字节偏移映射（charOffset 以 UTF-16 码元计）。
    std::vector<size_t> byteOff;
    byteOff.reserve(raw.size());
    size_t b = 0;
    while (b < raw.size()) {
        const unsigned char c0 =
            static_cast<unsigned char>(raw[static_cast<int>(b)]);
        const int blen = utf8Len(c0);
        if (b + blen > raw.size()) { err = "部件 XML 非法 UTF-8"; return false; }
        const int units = (blen == 4) ? 2 : 1;
        for (int u = 0; u < units; ++u) byteOff.push_back(b);
        b += blen;
    }
    if (static_cast<int>(byteOff.size()) != QString::fromUtf8(raw).size()) {
        err = "码元映射长度不符";
        return false;
    }
    const auto byteOf = [&](uint u) -> size_t {
        return u < byteOff.size() ? byteOff[u] : raw.size();
    };

    QXmlStreamReader x(raw);
    uint32_t wtCounter = 0;
    bool haveCur = false;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            const QString ln = x.name().toString();
            if (ln == "p") {
                haveCur = true;
                continue;
            }
            if (ln == "t" || ln == "delText") {
                if (haveCur) {
                    if (wtCounter == targetWtIndex) {
                        // charOffset() 返回“当前 token 之后”的 UTF-16 码元偏移，
                        // 对起始标签而言正好落在内容首字节（自闭合时落在 '//' 之后）。
                        const uint startCharOff =
                            static_cast<uint>(x.characterOffset());
                        const size_t cStart = byteOf(startCharOff);
                        // 通过 raw 中 '>' 前的字符判断是否自闭合（Qt5 无 isSelfClosing）。
                        const bool isSelf =
                            (cStart >= 1 &&
                             raw[static_cast<int>(cStart - 1)] == '/');
                        QString text;
                        size_t cEnd = cStart;
                        if (!isSelf) {
                            text = x.readElementText();
                            // w:t/w:delText 为叶子文本元素，内容内不会出现裸 '<'，
                            // 故从内容首字节起第一个 "</" 即为其结束标签。
                            size_t e = cStart;
                            while (e + 1 < raw.size() &&
                                   !(raw[static_cast<int>(e)] == '<' &&
                                     raw[static_cast<int>(e + 1)] == '/'))
                                ++e;
                            if (e + 1 >= raw.size()) {
                                err = "未找到 w:t 结束标签";
                                return false;
                            }
                            cEnd = e;
                        }
                        out.found = true;
                        out.isDel = (ln == "delText");
                        out.selfClosing = isSelf;
                        out.decoded = text.toUtf8().toStdString();
                        out.contentStart = cStart;
                        out.contentEnd = cEnd;
                        return true;
                    }
                    ++wtCounter;
                } else {
                    x.readElementText();
                }
                continue;
            }
            if (ln == "tab" || ln == "br") {
                continue;
            }
            if (ln == "instrText") {
                x.readElementText();
                continue;
            }
            if (ln == "drawing" || ln == "pict" || ln == "object") {
                int d = 1;
                while (d > 0 && !x.atEnd()) {
                    x.readNext();
                    if (x.isStartElement()) ++d;
                    else if (x.isEndElement()) --d;
                }
                continue;
            }
            continue;
        } else if (x.isEndElement()) {
            if (x.name().toString() == "p") haveCur = false;
            continue;
        }
    }
    err = "目标 w:t 未找到";
    return false;
}

void removeFile(const std::string& p) {
    if (!p.empty()) std::remove(p.c_str());
}

bool isXmlWs(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

struct RunEnvelope {
    bool ok = false;
    size_t runStart = 0;
    size_t runEnd = 0;
    std::string ns = "w:";
    std::string rPrXml;
    std::string leadingSiblingsXml;
};

// 解析包裹单个 <w:t>...</w:t> 的外层 <w:r>...</w:r> 边界与 <w:rPr> 样式片段。
// 若该 <w:t> 之后在同一 <w:r> 内还跟有其他子节点，则返回 ok=false 保守跳过，绝不破坏结构。
RunEnvelope locateRunEnvelope(const std::string& base, const TargetLoc& loc) {
    RunEnvelope env;
    if (!loc.found || loc.isDel || loc.selfClosing) return env;
    if (loc.contentStart == 0 || loc.contentEnd >= base.size()) return env;

    // 1) 回溯找到 <w:t ...> 的 '<'，前向找到 </w:t> 的 '>'
    size_t wtOpen = loc.contentStart - 1;
    while (wtOpen > 0 && base[wtOpen] != '<') --wtOpen;
    if (base[wtOpen] != '<') return env;

    if (base.compare(wtOpen, 4, "<w:t") == 0) {
        env.ns = "w:";
    } else if (base.compare(wtOpen, 2, "<t") == 0 &&
               (base[wtOpen + 2] == '>' || isXmlWs(base[wtOpen + 2]))) {
        env.ns = "";
    } else {
        return env;
    }

    size_t wtCloseEnd = loc.contentEnd;
    while (wtCloseEnd < base.size() && base[wtCloseEnd] != '>') ++wtCloseEnd;
    if (wtCloseEnd >= base.size()) return env;
    ++wtCloseEnd;  // 指向 </w:t> 之后

    // 2) <w:t> 之后紧跟的（忽略空白）必须是 </w:r>
    size_t afterWt = wtCloseEnd;
    while (afterWt < base.size() && isXmlWs(base[afterWt])) ++afterWt;
    const std::string rCloseTag = "</" + env.ns + "r>";
    if (base.compare(afterWt, rCloseTag.size(), rCloseTag) != 0) return env;
    env.runEnd = afterWt + rCloseTag.size();

    // 3) 从 wtOpen 向前查找最近的 <w:r> 或 <w:r ...>（中间不得跨过 </w:r>）
    const std::string rOpenPrefix = "<" + env.ns + "r";
    size_t scan = wtOpen;
    size_t rOpen = std::string::npos;
    while (scan > 0) {
        --scan;
        if (base[scan] != '<') continue;
        if (base.compare(scan, rCloseTag.size(), rCloseTag) == 0) return env;
        if (base.compare(scan, rOpenPrefix.size(), rOpenPrefix) == 0) {
            const size_t nextIdx = scan + rOpenPrefix.size();
            if (nextIdx < base.size() && (base[nextIdx] == '>' || isXmlWs(base[nextIdx]))) {
                rOpen = scan;
                break;
            }
        }
    }
    if (rOpen == std::string::npos) return env;
    size_t rOpenEnd = rOpen + rOpenPrefix.size();
    while (rOpenEnd < wtOpen && base[rOpenEnd] != '>') ++rOpenEnd;
    if (rOpenEnd >= wtOpen) return env;
    ++rOpenEnd;  // 指向 <w:r...> 之后

    // 4) 检查 [rOpenEnd, wtOpen) 之间的内容：提取可选 <w:rPr>...</w:rPr>，拒绝含另一个 <w:t>
    size_t innerPos = rOpenEnd;
    while (innerPos < wtOpen && isXmlWs(base[innerPos])) ++innerPos;
    const std::string rPrOpenPrefix = "<" + env.ns + "rPr";
    const std::string rPrCloseTag = "</" + env.ns + "rPr>";
    if (innerPos < wtOpen && base.compare(innerPos, rPrOpenPrefix.size(), rPrOpenPrefix) == 0) {
        const size_t afterName = innerPos + rPrOpenPrefix.size();
        if (afterName < wtOpen &&
            (base[afterName] == '>' || base[afterName] == '/' || isXmlWs(base[afterName]))) {
            size_t tagClose = afterName;
            while (tagClose < wtOpen && base[tagClose] != '>') ++tagClose;
            if (tagClose >= wtOpen) return env;
            if (base[tagClose - 1] == '/') {
                env.rPrXml = base.substr(innerPos, tagClose + 1 - innerPos);
                innerPos = tagClose + 1;
            } else {
                const size_t closePos = base.find(rPrCloseTag, tagClose + 1);
                if (closePos == std::string::npos || closePos + rPrCloseTag.size() > wtOpen) return env;
                env.rPrXml = base.substr(innerPos, closePos + rPrCloseTag.size() - innerPos);
                innerPos = closePos + rPrCloseTag.size();
            }
        }
    }
    while (innerPos < wtOpen && isXmlWs(base[innerPos])) ++innerPos;
    if (innerPos < wtOpen) {
        const std::string rem = base.substr(innerPos, wtOpen - innerPos);
        // 若前置兄弟含其他 <w:t> / <w:delText> / <w:fldChar> 则放弃切分
        if (rem.find("<" + env.ns + "t") != std::string::npos ||
            rem.find("<" + env.ns + "delText") != std::string::npos ||
            rem.find("fldChar") != std::string::npos) {
            return env;
        }
        env.leadingSiblingsXml = rem;
    }

    env.runStart = rOpen;
    env.ok = true;
    return env;
}

int scanMaxXmlId(const std::vector<Member>& members) {
    static const QRegularExpression kIdRe(QStringLiteral("(?:w:id|\\bid)=\"(\\d+)\""));
    int maxId = 0;
    for (const auto& m : members) {
        if (m.name.rfind("word/", 0) != 0 || m.name.size() < 4 ||
            m.name.substr(m.name.size() - 4) != ".xml") {
            continue;
        }
        const QString q = QString::fromUtf8(m.data.data(), static_cast<int>(m.data.size()));
        auto it = kIdRe.globalMatch(q);
        while (it.hasNext()) {
            const int v = it.next().captured(1).toInt();
            if (v > maxId) maxId = v;
        }
    }
    return maxId;
}

std::string severityCn(const std::string& sev) {
    if (sev == "error") return "错误";
    if (sev == "warning") return "警告";
    return "建议";
}

std::vector<std::string> buildCommentLines(const Issue& iss) {
    std::vector<std::string> lines;
    std::string head = "【" + severityCn(iss.severity);
    if (!iss.sourceId.empty()) head += " · " + iss.sourceId;
    head += "】";
    if (iss.fixKind == FixKind::Delete && iss.suggestion.empty()) {
        head += "建议删除“" + iss.original + "”";
    } else if (iss.fixKind == FixKind::Replace && !iss.suggestion.empty()) {
        head += "建议将“" + iss.original + "”改为“" + iss.suggestion + "”";
    } else if (!iss.advisoryHint.empty()) {
        head += iss.advisoryHint;
    } else {
        head += "请人工核实此处表述";
    }
    lines.push_back(std::move(head));
    if (!iss.explanation.empty() && iss.explanation != iss.advisoryHint) {
        lines.push_back("说明：" + iss.explanation);
    }
    return lines;
}

std::string renderCommentEntryXml(int commentId,
                                  const std::string& authorAttr,
                                  const std::string& initialsAttr,
                                  const std::string& dateAttr,
                                  const std::vector<std::string>& lines) {
    std::string xml = "<w:comment w:id=\"" + std::to_string(commentId) +
                      "\" w:author=\"" + authorAttr +
                      "\" w:date=\"" + dateAttr +
                      "\" w:initials=\"" + initialsAttr + "\">";
    for (const auto& ln : lines) {
        xml += "<w:p><w:r><w:t xml:space=\"preserve\">" + xmlEscape(ln) + "</w:t></w:r></w:p>";
    }
    xml += "</w:comment>";
    return xml;
}

void injectOrUpdateCommentsParts(std::vector<Member>& outMembers,
                                 std::set<std::string>& modifiedParts,
                                 const std::string& newCommentEntriesXml) {
    if (newCommentEntriesXml.empty()) return;

    // 1) word/comments.xml（若已有则无损追加，否则新建）
    bool foundComments = false;
    for (auto& m : outMembers) {
        if (m.name == "word/comments.xml") {
            foundComments = true;
            size_t closePos = m.data.rfind("</w:comments>");
            if (closePos == std::string::npos) closePos = m.data.rfind("</comments>");
            if (closePos != std::string::npos) {
                m.data.insert(closePos, newCommentEntriesXml);
            } else {
                m.data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                         "<w:comments xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">" +
                         newCommentEntriesXml + "</w:comments>";
            }
            modifiedParts.insert(m.name);
            break;
        }
    }
    if (!foundComments) {
        Member cm;
        cm.name = "word/comments.xml";
        cm.data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                  "<w:comments xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">" +
                  newCommentEntriesXml + "</w:comments>";
        outMembers.push_back(std::move(cm));
        modifiedParts.insert("word/comments.xml");
    }

    // 2) word/_rels/document.xml.rels
    const std::string kRelType =
        "http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments";
    bool foundDocRels = false;
    bool addedDocRelsFile = false;
    for (auto& m : outMembers) {
        if (m.name == "word/_rels/document.xml.rels") {
            foundDocRels = true;
            if (m.data.find(kRelType) == std::string::npos) {
                static const QRegularExpression kRidRe(QStringLiteral("Id=\"rId(\\d+)\""));
                int maxRid = 0;
                auto it = kRidRe.globalMatch(QString::fromUtf8(m.data.data(), static_cast<int>(m.data.size())));
                while (it.hasNext()) {
                    const int v = it.next().captured(1).toInt();
                    if (v > maxRid) maxRid = v;
                }
                const std::string relEntry =
                    "<Relationship Id=\"rId" + std::to_string(maxRid + 1) +
                    "\" Type=\"" + kRelType + "\" Target=\"comments.xml\"/>";
                const size_t closePos = m.data.rfind("</Relationships>");
                if (closePos != std::string::npos) {
                    m.data.insert(closePos, relEntry);
                    modifiedParts.insert(m.name);
                }
            }
            break;
        }
    }
    if (!foundDocRels) {
        Member rm;
        rm.name = "word/_rels/document.xml.rels";
        rm.data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
                  "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                  "<Relationship Id=\"rId1\" Type=\"" + kRelType + "\" Target=\"comments.xml\"/>"
                  "</Relationships>";
        outMembers.push_back(std::move(rm));
        modifiedParts.insert("word/_rels/document.xml.rels");
        addedDocRelsFile = true;
    }

    // 3) [Content_Types].xml
    for (auto& m : outMembers) {
        if (m.name == "[Content_Types].xml") {
            bool touched = false;
            if (addedDocRelsFile && m.data.find("Extension=\"rels\"") == std::string::npos) {
                const size_t gt = m.data.find('>', m.data.find("<Types"));
                if (gt != std::string::npos) {
                    m.data.insert(gt + 1,
                        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>");
                    touched = true;
                }
            }
            if (m.data.find("/word/comments.xml") == std::string::npos) {
                const size_t closePos = m.data.rfind("</Types>");
                if (closePos != std::string::npos) {
                    m.data.insert(closePos,
                        "<Override PartName=\"/word/comments.xml\" "
                        "ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.comments+xml\"/>");
                    touched = true;
                }
            }
            if (touched) modifiedParts.insert(m.name);
            break;
        }
    }
}

}  // namespace

WriteResult DocxCopyWriter::writeCopy(const std::string& srcPath,
                                      const std::string& outPath,
                                      const std::vector<ApplyDecision>& decisions,
                                      const DocumentSnapshot& snap,
                                      const SecurityLimits& lim) {
    return writeCopy(srcPath, outPath, decisions, snap, lim, DocxExportOptions{});
}

WriteResult DocxCopyWriter::writeCopy(const std::string& srcPath,
                                      const std::string& outPath,
                                      const std::vector<ApplyDecision>& decisions,
                                      const DocumentSnapshot& snap,
                                      const SecurityLimits& lim,
                                      const DocxExportOptions& options) {
    WriteResult r;
    // 1) 目标不得已存在（绝不覆盖）。
    if (outPath.empty() || access(outPath.c_str(), F_OK) == 0) {
        r.error = "目标文件已存在或路径为空，拒绝覆盖: " + outPath;
        return r;
    }
    // 2) 只读读取全部成员。
    std::vector<Member> members;
    std::string rerr;
    if (!readMembers(srcPath, lim, members, rerr)) { r.error = rerr; return r; }
    // 3) 源 SHA256（写前）。
    r.sourceSha256Before = fileSha256Hex(srcPath);
    // 4) 分类并拒绝 macro/签名/加密。
    bool hasDoc = false, hasMacro = false, hasSig = false, hasEncr = false;
    for (const auto& m : members) {
        if (m.name == "word/document.xml") hasDoc = true;
        if (m.name == "vbaProject.bin" || m.name == "word/vbaProject.bin") hasMacro = true;
        if (m.name.find("signature") != std::string::npos ||
            m.name.find("xmldsig") != std::string::npos)
            hasSig = true;
        if (m.name == "EncryptedPackage") hasEncr = true;
    }
    if (hasEncr) { r.error = "加密文档（EncryptedPackage），拒绝回写"; return r; }
    if (hasMacro) { r.error = "含宏（vbaProject.bin），拒绝回写"; return r; }
    if (hasSig) { r.error = "含数字签名，拒绝回写"; return r; }
    if (!hasDoc) { r.error = "未找到 word/document.xml（非 docx 正文），拒绝回写"; return r; }
    // 5) 记录写前各部件解压内容哈希。
    for (const auto& m : members)
        r.partHashesBefore.push_back({m.name, sha256Hex(m.data)});
    // 6) 应用 accepted 的 issue 与可选 Word 原生修订/批注（逐条保守校验，失败则跳过）。
    std::map<std::string, std::string> newParts;
    std::set<std::string> modifiedParts;
    std::string newCommentEntriesXml;
    int applied = 0, commented = 0, skipped = 0;

    if (options.mode == DocxExportMode::CleanCopy) {
        auto ordered = decisions;
        std::stable_sort(ordered.begin(), ordered.end(), [](const ApplyDecision& a, const ApplyDecision& b) {
            return std::make_tuple(a.issue.anchor.part, a.issue.anchor.blockId, a.issue.anchor.span.startCp)
                 > std::make_tuple(b.issue.anchor.part, b.issue.anchor.blockId, b.issue.anchor.span.startCp);
        });
        for (const auto& d : ordered) {
            if (!d.accepted) continue;
            const Issue& iss = d.issue;
            if (!isApplySupported(snap, iss)) { ++skipped; continue; }
            const std::string& part = iss.anchor.part;
            const Member* mem = nullptr;
            for (const auto& m : members)
                if (m.name == part) { mem = &m; break; }
            if (!mem) { ++skipped; continue; }
            const SourceMap* map = snap.mapFor(iss.anchor.blockId);
            if (!map) { ++skipped; continue; }
            const WtPosition p0 = map->at(iss.anchor.span.startCp);
            const uint32_t spanLen =
                iss.anchor.span.endCp - iss.anchor.span.startCp;
            const std::string base =
                (newParts.count(part) ? newParts[part] : mem->data);
            TargetLoc loc;
            std::string lerr;
            if (!locateTarget(base, p0.wtIndex, loc, lerr)) { ++skipped; continue; }
            if (loc.isDel || loc.selfClosing) { ++skipped; continue; }  // 修订/空 → 拒绝
            if (loc.contentStart == 0 ||
                base[static_cast<size_t>(loc.contentStart - 1)] != '>') {
                ++skipped; continue;
            }
            if (loc.contentEnd >= base.size() ||
                base[static_cast<size_t>(loc.contentEnd)] != '<') {
                ++skipped; continue;
            }
            const std::string rawContent =
                base.substr(loc.contentStart, loc.contentEnd - loc.contentStart);
            if (xmlUnescape(rawContent) != loc.decoded) { ++skipped; continue; }
            const size_t a = p0.cpOffset;
            const size_t b = a + spanLen;
            if (b > cpCount(loc.decoded)) { ++skipped; continue; }
            const size_t ba = cpByteOffset(loc.decoded, a);
            const size_t bb = cpByteOffset(loc.decoded, b);
            if (loc.decoded.substr(ba, bb - ba) != iss.original) {
                ++skipped; continue;  // 逻辑位置原文不符 → 保守跳过
            }
            const std::string newDecoded =
                loc.decoded.substr(0, ba) + iss.suggestion +
                loc.decoded.substr(bb);
            const std::string newContent = xmlEscape(newDecoded);
            newParts[part] =
                base.substr(0, loc.contentStart) + newContent + base.substr(loc.contentEnd);
            modifiedParts.insert(part);
            ++applied;
        }
    } else {
        // TrackChanges 或 TrackChangesWithComments：按 (part, wtIndex) 分组，逆序切分 <w:r>
        struct WtOp {
            size_t startCp = 0;
            size_t endCp = 0;
            bool isRevision = true;
            Issue issue;
        };
        std::map<std::string, std::map<uint32_t, std::vector<WtOp>, std::greater<uint32_t>>> opsByPart;

        auto hasMember = [&](const std::string& name) -> const Member* {
            for (const auto& m : members) if (m.name == name) return &m;
            return nullptr;
        };
        auto overlapsExisting = [](const std::vector<WtOp>& vec, size_t s, size_t e) {
            for (const auto& op : vec) {
                if (s < op.endCp && op.startCp < e) return true;
            }
            return false;
        };

        for (const auto& d : decisions) {
            if (!d.accepted) continue;
            const Issue& iss = d.issue;
            if (!isApplySupported(snap, iss)) { ++skipped; continue; }
            const SourceMap* map = snap.mapFor(iss.anchor.blockId);
            if (!map) { ++skipped; continue; }
            const WtPosition p0 = map->at(iss.anchor.span.startCp);
            const std::string part = iss.anchor.part.empty() ? p0.part : iss.anchor.part;
            if (!hasMember(part)) { ++skipped; continue; }
            const size_t s = p0.cpOffset;
            const size_t e = s + (iss.anchor.span.endCp - iss.anchor.span.startCp);
            auto& bucket = opsByPart[part][p0.wtIndex];
            if (overlapsExisting(bucket, s, e)) { ++skipped; continue; }
            bucket.push_back(WtOp{s, e, true, iss});
        }

        if (options.mode == DocxExportMode::TrackChangesWithComments) {
            for (const auto& cIss : options.commentIssues) {
                if (!isPatchLocationSafe(snap, cIss)) { ++skipped; continue; }
                const SourceMap* map = snap.mapFor(cIss.anchor.blockId);
                if (!map) { ++skipped; continue; }
                const WtPosition p0 = map->at(cIss.anchor.span.startCp);
                const std::string part = cIss.anchor.part.empty() ? p0.part : cIss.anchor.part;
                // OOXML 规范要求批注锚点位于正文 word/document.xml，页眉页脚不支持 commentRangeStart
                if (part != "word/document.xml" || !hasMember(part)) { ++skipped; continue; }
                const size_t s = p0.cpOffset;
                const size_t e = s + (cIss.anchor.span.endCp - cIss.anchor.span.startCp);
                auto& bucket = opsByPart[part][p0.wtIndex];
                if (overlapsExisting(bucket, s, e)) continue;
                bucket.push_back(WtOp{s, e, false, cIss});
            }
        }

        const std::string authorAttr = xmlAttrEscape(options.author.empty() ? "公文智能校审" : options.author);
        const std::string initialsAttr = xmlAttrEscape(options.initials.empty() ? "校" : options.initials);
        const std::string dateAttr = xmlAttrEscape(
            options.timestampIso.empty()
                ? QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString()
                : options.timestampIso);
        int nextXmlId = scanMaxXmlId(members) + 1;

        for (auto& partKv : opsByPart) {
            const std::string& part = partKv.first;
            const Member* mem = hasMember(part);
            if (!mem) continue;
            std::string base = mem->data;
            bool partChanged = false;

            // wtIndex 已按 std::greater 降序排列：从 XML 尾部向头部替换，绝不影响前序 wtIndex 计数！
            for (auto& wtKv : partKv.second) {
                const uint32_t wtIdx = wtKv.first;
                auto& ops = wtKv.second;
                std::stable_sort(ops.begin(), ops.end(), [](const WtOp& x, const WtOp& y) {
                    return x.startCp < y.startCp;
                });

                TargetLoc loc;
                std::string lerr;
                if (!locateTarget(base, wtIdx, loc, lerr) || loc.isDel || loc.selfClosing ||
                    loc.contentStart == 0 || base[loc.contentStart - 1] != '>' ||
                    loc.contentEnd >= base.size() || base[loc.contentEnd] != '<') {
                    skipped += static_cast<int>(ops.size());
                    continue;
                }
                const std::string rawContent =
                    base.substr(loc.contentStart, loc.contentEnd - loc.contentStart);
                if (xmlUnescape(rawContent) != loc.decoded) {
                    skipped += static_cast<int>(ops.size());
                    continue;
                }
                const RunEnvelope env = locateRunEnvelope(base, loc);
                if (!env.ok) {
                    skipped += static_cast<int>(ops.size());
                    continue;
                }

                const size_t totalCp = cpCount(loc.decoded);
                std::vector<WtOp> validOps;
                validOps.reserve(ops.size());
                for (const auto& op : ops) {
                    if (op.endCp > totalCp || op.endCp <= op.startCp) {
                        ++skipped;
                        continue;
                    }
                    const size_t ba = cpByteOffset(loc.decoded, op.startCp);
                    const size_t bb = cpByteOffset(loc.decoded, op.endCp);
                    if (loc.decoded.substr(ba, bb - ba) != op.issue.original) {
                        ++skipped;
                        continue;
                    }
                    validOps.push_back(op);
                }
                if (validOps.empty()) continue;

                const std::string& ns = env.ns;
                auto emitPlainRun = [&](const std::string& utf8Slice) -> std::string {
                    if (utf8Slice.empty()) return {};
                    return "<" + ns + "r>" + env.rPrXml +
                           "<" + ns + "t xml:space=\"preserve\">" + xmlEscape(utf8Slice) +
                           "</" + ns + "t></" + ns + "r>";
                };

                std::string replacementXml;
                if (!env.leadingSiblingsXml.empty()) {
                    replacementXml += "<" + ns + "r>" + env.rPrXml + env.leadingSiblingsXml + "</" + ns + "r>";
                }

                size_t curCp = 0;
                for (const auto& op : validOps) {
                    if (curCp < op.startCp) {
                        const size_t uStart = cpByteOffset(loc.decoded, curCp);
                        const size_t uEnd = cpByteOffset(loc.decoded, op.startCp);
                        replacementXml += emitPlainRun(loc.decoded.substr(uStart, uEnd - uStart));
                    }
                    const size_t ba = cpByteOffset(loc.decoded, op.startCp);
                    const size_t bb = cpByteOffset(loc.decoded, op.endCp);
                    const std::string origSlice = loc.decoded.substr(ba, bb - ba);

                    if (op.isRevision) {
                        const int delId = nextXmlId++;
                        replacementXml += "<" + ns + "del w:id=\"" + std::to_string(delId) +
                                          "\" w:author=\"" + authorAttr +
                                          "\" w:date=\"" + dateAttr + "\">" +
                                          "<" + ns + "r>" + env.rPrXml +
                                          "<" + ns + "delText xml:space=\"preserve\">" + xmlEscape(origSlice) +
                                          "</" + ns + "delText></" + ns + "r></" + ns + "del>";
                        if (!op.issue.suggestion.empty()) {
                            const int insId = nextXmlId++;
                            replacementXml += "<" + ns + "ins w:id=\"" + std::to_string(insId) +
                                              "\" w:author=\"" + authorAttr +
                                              "\" w:date=\"" + dateAttr + "\">" +
                                              "<" + ns + "r>" + env.rPrXml +
                                              "<" + ns + "t xml:space=\"preserve\">" + xmlEscape(op.issue.suggestion) +
                                              "</" + ns + "t></" + ns + "r></" + ns + "ins>";
                        }
                        ++applied;
                    } else {
                        const int cid = nextXmlId++;
                        replacementXml += "<" + ns + "commentRangeStart w:id=\"" + std::to_string(cid) + "\"/>" +
                                          emitPlainRun(origSlice) +
                                          "<" + ns + "commentRangeEnd w:id=\"" + std::to_string(cid) + "\"/>" +
                                          "<" + ns + "r><" + ns + "commentReference w:id=\"" + std::to_string(cid) + "\"/></" + ns + "r>";
                        newCommentEntriesXml += renderCommentEntryXml(
                            cid, authorAttr, initialsAttr, dateAttr, buildCommentLines(op.issue));
                        ++commented;
                    }
                    curCp = op.endCp;
                }
                if (curCp < totalCp) {
                    const size_t tailStart = cpByteOffset(loc.decoded, curCp);
                    replacementXml += emitPlainRun(loc.decoded.substr(tailStart));
                }

                base = base.substr(0, env.runStart) + replacementXml + base.substr(env.runEnd);
                partChanged = true;
            }

            if (partChanged) {
                newParts[part] = std::move(base);
                modifiedParts.insert(part);
            }
        }
    }

    r.applied = applied;
    r.commented = commented;
    r.skipped = skipped;
    // 7) 组装输出成员（未修改部件逐字节保留）。
    std::vector<Member> outMembers = members;
    for (auto& om : outMembers) {
        auto it = newParts.find(om.name);
        if (it != newParts.end()) om.data = it->second;
    }
    if (!newCommentEntriesXml.empty()) {
        injectOrUpdateCommentsParts(outMembers, modifiedParts, newCommentEntriesXml);
    }
    // 8) 写临时 ZIP（独占创建）。
    const std::string tmp = outPath + ".proofreader.tmp";
    removeFile(tmp);
    int ze = 0;
    zip_t* zo = zip_open(tmp.c_str(), ZIP_CREATE | ZIP_EXCL, &ze);
    if (!zo) {
        r.error = "无法创建临时 ZIP: " + tmp;
        removeFile(tmp);
        return r;
    }
    bool zok = true;
    for (const auto& m : outMembers) {
        zip_source_t* zs =
            zip_source_buffer(zo, m.data.data(),
                              static_cast<zip_uint64_t>(m.data.size()), 0);
        if (!zs) { zok = false; break; }
        // zip_file_add 成功返回新文件索引（0 基），失败返回 -1。
        // 注意：第二个及以后成员成功时返回 1、2…，绝不能用 != 0 判失败。
        if (zip_file_add(zo, m.name.c_str(), zs, ZIP_FL_OVERWRITE) == -1) {
            zip_source_free(zs);
            zok = false;
            break;
        }
    }
    if (zok && zip_close(zo) != 0) zok = false;
    if (!zok) {
        if (zo) zip_close(zo);
        r.error = "写入临时 ZIP 失败";
        removeFile(tmp);
        return r;
    }
    // 9) 校验：重开临时 ZIP，验证结构 + 未修改部件逐字节一致。
    std::vector<Member> recheck;
    std::string verr;
    if (!readMembers(tmp, lim, recheck, verr)) {
        removeFile(tmp);
        r.error = "输出校验失败: " + verr;
        return r;
    }
    std::map<std::string, std::string> recheckHash;
    for (const auto& m : recheck) recheckHash[m.name] = sha256Hex(m.data);
    for (const auto& bh : r.partHashesBefore) {
        if (modifiedParts.count(bh.first)) continue;  // 被修改部件允许不同
        auto it = recheckHash.find(bh.first);
        if (it == recheckHash.end() || it->second != bh.second) {
            removeFile(tmp);
            r.error = "输出校验失败：未修改部件内容变化 " + bh.first;
            return r;
        }
    }
    // 10) 原子重命名。
    if (rename(tmp.c_str(), outPath.c_str()) != 0) {
        removeFile(tmp);
        r.error = "原子重命名失败";
        return r;
    }
    // 11) 收尾。
    r.ok = true;
    r.outputPath = outPath;
    r.sourceSha256After = fileSha256Hex(srcPath);
    for (const auto& m : recheck)
        r.partHashesAfter.push_back({m.name, recheckHash[m.name]});
    return r;
}

}  // namespace proofreader::exporter
