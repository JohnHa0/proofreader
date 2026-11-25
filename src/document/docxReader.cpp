// DOCX 读取器（P1.1/P1.3）
// 设计要点：
//  - libzip 以只读方式打开；先校验 ZIP 结构再读内容：
//      成员数 / 成员名（路径穿越）/ 累计解压大小 / 压缩比（压缩炸弹）。
//  - 解析使用 QXmlStreamReader（拉取式）：不解析外部实体，天然避免 XXE；
//    若文档含 DOCTYPE 声明则记录 warning。
//  - 所有跨度以 Unicode 码点为单位的半开区间 [startCp, endCp)；
//    每个码点在 SourceMap 中记录其 w:t 落点（part, wtIndex, cpOffset）。
//  - 受保护上下文（修订/超链接/域/图形/脚注）：文本保留、标记只读或不可安全回写，
//    绝不丢失内容；外部 rel 目标一律不加载。
#include "docxReader.h"

#include <zip.h>

#include <QByteArray>
#include <QString>
#include <QXmlStreamReader>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace proofreader {

namespace {

// ---------- 安全防护（P1.3）----------

bool isSafeZipName(const std::string& name) {
    if (name.empty() || name[0] == '/') return false;
    if (name.find('\\') != std::string::npos) return false;
    size_t pos = 0;
    while (pos <= name.size()) {
        size_t slash = name.find('/', pos);
        std::string seg = name.substr(
            pos, slash == std::string::npos ? std::string::npos : slash - pos);
        if (seg == "..") return false;
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    return true;
}

struct ZipMember {
    std::string name;
    QByteArray data;
};

bool readAllMembers(const std::string& path, const SecurityLimits& lim,
                    DocumentSnapshot& out, ReaderError& err,
                    std::vector<ZipMember>& members) {
    // 兼容 libzip 0.11/1.x 的旧式 API（zip_open 传 int* 错误码）。
    int ze = 0;
    zip_t* za = zip_open(path.c_str(), ZIP_RDONLY, &ze);
    if (!za) {
        err = ReaderError::BadArchive;
        return false;
    }
    zip_int64_t n = zip_get_num_entries(za, 0);
    if (n < 0) {
        zip_close(za);
        err = ReaderError::BadArchive;
        return false;
    }
    if (n > static_cast<zip_int64_t>(lim.maxZipMembers)) {
        zip_close(za);
        err = ReaderError::TooManyMembers;
        return false;
    }
    // 校验：成员名（路径穿越）+ 累计解压大小 + 压缩比
    uint64_t unzipped = 0, compressed = 0;
    for (zip_int64_t i = 0; i < n; ++i) {
        zip_stat_t st;
        if (zip_stat_index(za, static_cast<zip_uint64_t>(i), 0, &st) != 0) {
            zip_close(za);
            err = ReaderError::BadArchive;
            return false;
        }
        if (!isSafeZipName(st.name ? st.name : "")) {
            out.warnings.push_back("拒绝 ZIP 路径穿越成员: " +
                                   std::string(st.name ? st.name : ""));
            zip_close(za);
            err = ReaderError::ZipPathTraversal;
            return false;
        }
        unzipped += st.size;
        compressed += st.comp_size;
        if (unzipped > lim.maxUnzippedBytes) {
            zip_close(za);
            err = ReaderError::TooLargeUnzipped;
            return false;
        }
    }
    if (compressed > 0 &&
        static_cast<double>(unzipped) / static_cast<double>(compressed) >
            lim.maxCompressionRatio) {
        zip_close(za);
        err = ReaderError::CompressionBomb;
        return false;
    }
    // 读取全部成员
    members.clear();
    members.reserve(static_cast<size_t>(n));
    for (zip_int64_t i = 0; i < n; ++i) {
        zip_stat_t st;
        if (zip_stat_index(za, static_cast<zip_uint64_t>(i), 0, &st) != 0) {
            zip_close(za);
            err = ReaderError::BadArchive;
            return false;
        }
        ZipMember m;
        m.name = st.name ? st.name : "";
        QByteArray bytes(static_cast<qsizetype>(st.size), Qt::Uninitialized);
        zip_file_t* zf = zip_fopen_index(za, static_cast<zip_uint64_t>(i), 0);
        if (!zf) {
            zip_close(za);
            err = ReaderError::BadArchive;
            return false;
        }
        zip_int64_t got = 0;
        while (got < st.size) {
            zip_int64_t r = zip_fread(zf, bytes.data() + got,
                                      static_cast<zip_uint64_t>(st.size - got));
            if (r < 0) {
                zip_fclose(zf);
                zip_close(za);
                err = ReaderError::BadArchive;
                return false;
            }
            got += r;
        }
        zip_fclose(zf);
        m.data = bytes;
        members.push_back(std::move(m));
    }
    zip_close(za);
    return true;
}

// ---------- 样式（标题识别）----------

struct StyleInfo {
    std::string name;
    int outlineLvl = -1;
};

std::map<std::string, StyleInfo> parseStyles(const QByteArray& xml) {
    std::map<std::string, StyleInfo> out;
    QXmlStreamReader x(xml);
    std::string curId;
    StyleInfo cur;
    bool inStyle = false;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            const QString ln = x.name().toString();
            const QXmlStreamAttributes a = x.attributes();
            if (ln == "style") {
                inStyle = true;
                curId = a.value("w:styleId").toString().toStdString();
                cur = StyleInfo{};
            } else if (inStyle && ln == "name") {
                cur.name = a.value("w:val").toString().toStdString();
            } else if (inStyle && ln == "outlineLvl") {
                cur.outlineLvl = a.value("w:val").toString().toInt();
            }
        } else if (x.isEndElement()) {
            if (x.name().toString() == "style" && inStyle) {
                inStyle = false;
                if (!curId.empty()) out[curId] = cur;
            }
        }
    }
    return out;
}

bool looksLikeTitle(const StyleInfo& s) {
    if (s.outlineLvl >= 0 && s.outlineLvl <= 1) return true;
    std::string lower = s.name;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    return lower.rfind("heading", 0) == 0 || s.name.rfind("标题", 0) == 0;
}

// ---------- 部件遍历 ----------

// 将 QString 按码点（代理感知）逐点追加到块文本并记录 w:t 落点。
void appendCodePoints(QString& text, SourceMap& smap, const std::string& part,
                      uint32_t wtIndex, const QString& s) {
    uint32_t cpOffset = 0;
    for (int i = 0; i < s.size();) {
        const QChar c = s.at(i);
        QString cp;
        if (c.isHighSurrogate() && i + 1 < s.size() &&
            s.at(i + 1).isLowSurrogate()) {
            cp = QString(s.mid(i, 2));
            ++i;
        } else {
            cp = QString(c);
        }
        ++i;
        text.append(cp);
        WtPosition p;
        p.part = part;
        p.wtIndex = wtIndex;
        p.cpOffset = cpOffset++;
        smap.positions.push_back(p);
    }
}

struct PartResult {
    std::vector<TextBlock> blocks;
    std::map<std::string, SourceMap> maps;
    std::map<std::string, BlockStyle> styles;
    std::vector<std::string> warnings;
};

// 遍历一个 word XML 部件，生成文本块与 SourceMap。
// idPrefix：块 id 前缀（document.xml 为空 → 用 paraId 或 p-N）。
PartResult walkPart(const QByteArray& xml, const std::string& partPath,
                    const std::string& idPrefix,
                    const std::map<std::string, StyleInfo>& styles) {
    PartResult res;

    QXmlStreamReader x(xml);
    uint32_t pCounter = 0;   // 本部件段落计数
    uint32_t wtCounter = 0;  // 本部件 w:t/w:delText 元素计数

    // 当前块累积状态
    bool haveCur = false;
    QString curText;
    SourceMap curMap;
    std::string curId;
    std::string curStyle;
    bool curReadOnly = false;
    bool curProtected = false;
    bool curInTable = false;
    bool curCentered = false;
    std::string curAlign;
    bool curBold = false;
    bool curFirstIndent = false;
    int curMaxSz = 0;
    bool curHadIns = false, curHadDel = false, curHadLink = false;
    std::vector<std::string> curNotes;
    std::vector<std::string> tcNotes;  // 单元格级备注（tcPr 先于 w:p 出现）

    // 上下文深度
    int insDepth = 0, delDepth = 0, hyperlinkDepth = 0, tableDepth = 0,
        fieldDepth = 0;
    bool inFldSimple = false;

    const auto note = [&](const std::string& s) {
        if (std::find(curNotes.begin(), curNotes.end(), s) == curNotes.end())
            curNotes.push_back(s);
    };
    const auto tcNote = [&](const std::string& s) {
        if (std::find(tcNotes.begin(), tcNotes.end(), s) == tcNotes.end())
            tcNotes.push_back(s);
    };
    const auto finalizeBlock = [&]() {
        if (!haveCur) return;
        const bool emptyText = curText.trimmed().isEmpty();
        if (!emptyText || !curNotes.empty()) {
            TextBlock blk;
            blk.id = curId.empty()
                ? (idPrefix.empty() ? "p" + std::to_string(pCounter)
                                    : idPrefix + "-p" + std::to_string(pCounter))
                : curId;
            blk.textUtf8 = curText.toUtf8().toStdString();
            blk.role = curInTable ? "table" : "body";
            auto it = styles.find(curStyle);
            if (it != styles.end() && looksLikeTitle(it->second) && !curInTable) {
                blk.role = "title";
            } else if (!curInTable && (curCentered || curMaxSz >= 32)) {
                // 常见公文主标题常直接用正文样式+居中/大字号（≥16pt，即 w:sz>=32），
                // 未设 Heading 样式时轻量启发式识别为 title，改善显示与结构校审。
                const QString trimmed = curText.trimmed();
                if (trimmed.size() >= 2 && trimmed.size() <= 80 &&
                    !trimmed.endsWith(QChar(0x3002)) && !trimmed.contains('\n')) {
                    blk.role = "title";
                }
            }
            blk.readOnly = curReadOnly;
            blk.unsupportedForPatch = curProtected;
            blk.notes = curNotes;

            BlockStyle bs;
            bs.align = curAlign;
            bs.bold = curBold || (blk.role == "title");
            bs.fontSizePt = curMaxSz > 0 ? (curMaxSz / 2.0) : 0.0;
            bs.firstLineIndent = curFirstIndent;
            res.styles[blk.id] = std::move(bs);

            res.maps[blk.id] = curMap;
            res.blocks.push_back(std::move(blk));
        }
        haveCur = false;
        curText.clear();
        curMap = SourceMap{};
        curId.clear();
        curStyle.clear();
        curReadOnly = false;
        curProtected = false;
        curInTable = false;
        curCentered = false;
        curAlign.clear();
        curBold = false;
        curFirstIndent = false;
        curMaxSz = 0;
        curHadIns = false;
        curHadDel = false;
        curHadLink = false;
        curNotes.clear();
    };

    while (!x.atEnd()) {
        x.readNext();
        if (x.isDTD()) {
            res.warnings.push_back(
                "检测到 DOCTYPE 声明：外部实体解析已禁用（XXE 防护）");
            continue;
        }
        if (x.isStartElement()) {
            const QString ln = x.name().toString();
            const QXmlStreamAttributes a = x.attributes();

            if (ln == "p") {
                finalizeBlock();
                haveCur = true;
                curInTable = tableDepth > 0;
                curNotes = tcNotes;
                tcNotes.clear();
                ++pCounter;
                const QStringRef pid = a.value("w14:paraId");
                curId = pid.isNull() ? std::string() : pid.toString().toStdString();
                continue;
            }
            if (ln == "pStyle") {
                curStyle = a.value("w:val").toString().toStdString();
                continue;
            }
            if (ln == "jc") {
                if (haveCur) {
                    const QString v = a.value("w:val").toString();
                    curAlign = v.toStdString();
                    if (v == QStringLiteral("center"))
                        curCentered = true;
                }
                continue;
            }
            if (ln == "b") {
                if (haveCur) {
                    const QString v = a.value("w:val").toString();
                    if (v.isEmpty() || v == QStringLiteral("1") || v == QStringLiteral("true"))
                        curBold = true;
                }
                continue;
            }
            if (ln == "ind") {
                if (haveCur) {
                    const int fl = a.value("w:firstLine").toInt();
                    const int flc = a.value("w:firstLineChars").toInt();
                    if (fl > 0 || flc > 0) curFirstIndent = true;
                }
                continue;
            }
            if (ln == "sz" || ln == "szCs") {
                if (haveCur) {
                    bool ok = false;
                    const int sz = a.value("w:val").toInt(&ok);
                    if (ok && sz > curMaxSz) curMaxSz = sz;
                }
                continue;
            }
            if (ln == "ins") {
                ++insDepth;
                if (haveCur) curHadIns = true;
                continue;
            }
            if (ln == "del") {
                ++delDepth;
                if (haveCur) curHadDel = true;
                continue;
            }
            if (ln == "hyperlink") {
                ++hyperlinkDepth;
                if (haveCur) curHadLink = true;
                continue;
            }
            if (ln == "tbl") {
                ++tableDepth;
                if (tableDepth > 1)
                    tcNote("嵌套表格（只读）");
                continue;
            }
            if (ln == "tc") {
                tcNotes.clear();
                continue;
            }
            if (ln == "gridSpan") {
                tcNote("表格合并单元格 gridSpan（只读）");
                continue;
            }
            if (ln == "vMerge") {
                tcNote("表格纵向合并 vMerge（只读）");
                continue;
            }
            if (ln == "fldSimple") {
                inFldSimple = true;
                fieldDepth = 1;
                continue;
            }
            if (ln == "instrText") {
                // 域代码：跳过文本（不进入块文本），消费到结束标签
                x.readElementText();
                continue;
            }
            if (ln == "fldChar") {
                const QString t = a.value("w:fldCharType").toString();
                if (t == "begin") {
                    ++fieldDepth;
                } else if (t == "end") {
                    if (fieldDepth > 0) --fieldDepth;
                    if (fieldDepth == 0) inFldSimple = false;
                }
                continue;
            }
            if (ln == "t" || ln == "delText") {
                if (haveCur) {
                    const QString txt = x.readElementText();
                    appendCodePoints(curText, curMap, partPath, wtCounter++, txt);
                } else {
                    x.readElementText();
                }
                continue;
            }
            if (ln == "tab" || ln == "br") {
                if (haveCur) {
                    curText.append(ln == "tab" ? QChar('\t') : QChar('\n'));
                    WtPosition p;
                    p.part = partPath;
                    p.wtIndex = wtCounter > 0 ? wtCounter - 1 : 0;
                    p.cpOffset = 0;
                    curMap.positions.push_back(p);
                }
                continue;
            }
            if (ln == "drawing" || ln == "pict" || ln == "object") {
                note("包含图形对象（只读）");
                if (haveCur) curProtected = true;
                {
                    int d = 1;
                    while (d > 0 && !x.atEnd()) {
                        x.readNext();
                        if (x.isStartElement()) ++d;
                        else if (x.isEndElement()) --d;
                    }
                }
                continue;
            }
            if (ln == "footnoteReference") {
                note("包含脚注引用（只读）");
                continue;
            }
        } else if (x.isEndElement()) {
            const QString ln = x.name().toString();
            if (ln == "p") {
                const bool inIns = insDepth > 0 || curHadIns;
                const bool inDel = delDepth > 0 || curHadDel;
                const bool inLink = hyperlinkDepth > 0 || curHadLink;
                if (inIns) {
                    note("包含修订插入（只读）");
                    curReadOnly = true;
                }
                if (inDel) {
                    note("包含修订删除（只读）");
                    curReadOnly = true;
                }
                if (inLink) {
                    note("包含超链接（不可安全回写）");
                    curProtected = true;
                }
                if (fieldDepth > 0 || inFldSimple) {
                    note("包含域（不可安全回写）");
                    curProtected = true;
                }
                finalizeBlock();
                continue;
            }
            if (ln == "ins") {
                if (insDepth > 0) --insDepth;
                continue;
            }
            if (ln == "del") {
                if (delDepth > 0) --delDepth;
                continue;
            }
            if (ln == "hyperlink") {
                if (hyperlinkDepth > 0) --hyperlinkDepth;
                continue;
            }
            if (ln == "tbl") {
                if (tableDepth > 0) --tableDepth;
                continue;
            }
        }
        // 其他字符/结束标签忽略
    }
    finalizeBlock();
    return res;
}

std::string resolvePart(const std::string& target) {
    if (target.empty()) return target;
    if (target[0] == '/') return target.substr(1);
    if (target.rfind("word/", 0) == 0) return target;
    return "word/" + target;
}

}  // namespace

bool DocxReader::read(const std::string& path, const SecurityLimits& lim,
                      DocumentSnapshot& out, ReaderError& err) {
    err = ReaderError::Ok;
    out = DocumentSnapshot{};
    out.kind = "docx";
    out.sourcePath = path;

    std::vector<ZipMember> members;
    if (!readAllMembers(path, lim, out, err, members)) return false;

    auto findMember = [&](const std::string& name) -> const ZipMember* {
        for (const auto& m : members)
            if (m.name == name) return &m;
        return nullptr;
    };

    const ZipMember* docM = findMember("word/document.xml");
    if (!docM) {
        err = ReaderError::UnrecognizedDocx;
        out.warnings.push_back("缺少 word/document.xml，无法识别为 DOCX");
        return false;
    }

    std::map<std::string, StyleInfo> styles;
    if (const ZipMember* sm = findMember("word/styles.xml"))
        styles = parseStyles(sm->data);

    const auto adopt = [&](PartResult& pr, const std::string& forceRole,
                           bool forceReadOnly) {
        for (auto& blk : pr.blocks) {
            if (!forceRole.empty()) blk.role = forceRole;
            if (forceReadOnly) blk.readOnly = true;
            out.blocks.push_back(std::move(blk));
        }
        for (auto& kv : pr.maps) out.maps[kv.first] = std::move(kv.second);
        for (auto& kv : pr.styles) out.styles[kv.first] = std::move(kv.second);
    };

    PartResult main = walkPart(docM->data, "word/document.xml", "", styles);
    for (auto& w : main.warnings) out.warnings.push_back(w);
    adopt(main, "", false);

    // 页眉/页脚：经 rels 解析，绝不加载 rel 目标之外的外部资源
    std::set<std::string> extraParts;
    if (const ZipMember* rm = findMember("word/_rels/document.xml.rels")) {
        QXmlStreamReader x(rm->data);
        while (!x.atEnd()) {
            x.readNext();
            if (x.isStartElement() && x.name().toString() == "Relationship") {
                const QXmlStreamAttributes a = x.attributes();
                const QString type = a.value("Type").toString();
                if (type.endsWith("/header") || type.endsWith("/footer")) {
                    std::string part =
                        resolvePart(a.value("Target").toString().toStdString());
                    if (findMember(part)) extraParts.insert(part);
                }
            }
        }
    }
    for (const auto& part : extraParts) {
        const ZipMember* m = findMember(part);
        if (!m) continue;
        std::string base = part.substr(part.find_last_of('/') + 1);
        base = base.substr(0, base.find_last_of('.'));
        PartResult pr = walkPart(m->data, part, base, styles);
        for (auto& w : pr.warnings) out.warnings.push_back(w);
        const std::string role =
            (part.find("header") != std::string::npos) ? "header" : "footer";
        const size_t from = out.blocks.size();
        adopt(pr, role, true);
        for (size_t i = from; i < out.blocks.size(); ++i)
            out.blocks[i].unsupportedForPatch = true;
    }

    // 脚注
    if (const ZipMember* fm = findMember("word/footnotes.xml")) {
        PartResult pr = walkPart(fm->data, "word/footnotes.xml", "fn", styles);
        for (auto& w : pr.warnings) out.warnings.push_back(w);
        adopt(pr, "footnote", true);
    }

    return true;
}

}  // namespace proofreader
