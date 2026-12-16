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

// ---------- 样式（标题识别 + styles.xml 继承解析）----------

bool parseHexColor6(const QString& raw, std::string& hexOut, bool* isReddish = nullptr) {
    QString s = raw.trimmed();
    if (s.startsWith('#')) s.remove(0, 1);
    if (s.size() != 6) return false;
    bool okR = false, okG = false, okB = false;
    const int r = s.mid(0, 2).toInt(&okR, 16);
    const int g = s.mid(2, 2).toInt(&okG, 16);
    const int b = s.mid(4, 2).toInt(&okB, 16);
    if (!okR || !okG || !okB) return false;
    if (isReddish) *isReddish = (r >= 0xB0 && g <= 0x48 && b <= 0x48);
    // 默认纯黑正文色不特化存储，交由视图默认深色渲染
    if (r == 0 && g == 0 && b == 0) {
        hexOut.clear();
        return true;
    }
    hexOut = "#" + s.toUpper().toStdString();
    return true;
}

bool parseXmlOnOff(const QXmlStreamAttributes& a, bool defaultIfBare = true) {
    if (!a.hasAttribute("w:val")) return defaultIfBare;
    const QString v = a.value("w:val").toString().trimmed().toLower();
    if (v.isEmpty()) return defaultIfBare;
    return !(v == QStringLiteral("0") || v == QStringLiteral("false") ||
             v == QStringLiteral("off") || v == QStringLiteral("none"));
}

struct StyleProps {
    bool hasAlign = false;
    std::string align;
    bool hasBold = false;
    bool bold = false;
    bool hasItalic = false;
    bool italic = false;
    int szHalfPt = 0;
    std::string fontFamily;
    std::string colorHex;
    bool hasBottomRuleRed = false;
    bool bottomRuleRed = false;
    bool hasFirstIndent = false;
    bool firstLineIndent = false;
    double firstLineChars = 0.0;
    int firstLineTwips = 0;
    bool hasSpaceBefore = false;
    double spaceBeforePt = 0.0;
    bool hasSpaceAfter = false;
    double spaceAfterPt = 0.0;
    double lineSpacingMult = 0.0;
    bool hasPageBreakBefore = false;
    bool pageBreakBefore = false;
};

void mergeStyleProps(StyleProps& dst, const StyleProps& over) {
    if (over.hasAlign) { dst.hasAlign = true; dst.align = over.align; }
    if (over.hasBold) { dst.hasBold = true; dst.bold = over.bold; }
    if (over.hasItalic) { dst.hasItalic = true; dst.italic = over.italic; }
    if (over.szHalfPt > 0) dst.szHalfPt = over.szHalfPt;
    if (!over.fontFamily.empty()) dst.fontFamily = over.fontFamily;
    if (!over.colorHex.empty()) dst.colorHex = over.colorHex;
    if (over.hasBottomRuleRed) { dst.hasBottomRuleRed = true; dst.bottomRuleRed = over.bottomRuleRed; }
    if (over.hasFirstIndent) {
        dst.hasFirstIndent = true;
        dst.firstLineIndent = over.firstLineIndent;
        dst.firstLineChars = over.firstLineChars;
        dst.firstLineTwips = over.firstLineTwips;
    }
    if (over.hasSpaceBefore) { dst.hasSpaceBefore = true; dst.spaceBeforePt = over.spaceBeforePt; }
    if (over.hasSpaceAfter) { dst.hasSpaceAfter = true; dst.spaceAfterPt = over.spaceAfterPt; }
    if (over.lineSpacingMult > 0.0) dst.lineSpacingMult = over.lineSpacingMult;
    if (over.hasPageBreakBefore) { dst.hasPageBreakBefore = true; dst.pageBreakBefore = over.pageBreakBefore; }
}

struct StyleInfo {
    std::string name;
    std::string type;
    std::string basedOn;
    bool isDefault = false;
    int outlineLvl = -1;
    StyleProps raw;
    StyleProps resolved;
};

struct StyleCatalog {
    StyleProps docDefaults;
    std::string defaultParaStyleId;
    std::map<std::string, StyleInfo> styles;

    StyleProps baseForParagraph(const std::string& styleId) const {
        if (!styleId.empty()) {
            const auto it = styles.find(styleId);
            if (it != styles.end()) return it->second.resolved;
        }
        if (!defaultParaStyleId.empty()) {
            const auto it = styles.find(defaultParaStyleId);
            if (it != styles.end()) return it->second.resolved;
        }
        return docDefaults;
    }
};

void readStyleElementInto(const QString& ln, const QXmlStreamAttributes& a,
                          bool inPBdr, StyleProps& target) {
    if (ln == QStringLiteral("jc")) {
        const QString v = a.value("w:val").toString();
        if (!v.isEmpty()) {
            target.hasAlign = true;
            target.align = v.toStdString();
        }
    } else if (ln == QStringLiteral("b")) {
        target.hasBold = true;
        target.bold = parseXmlOnOff(a, true);
    } else if (ln == QStringLiteral("i")) {
        target.hasItalic = true;
        target.italic = parseXmlOnOff(a, true);
    } else if (ln == QStringLiteral("sz") || ln == QStringLiteral("szCs")) {
        bool ok = false;
        const int sz = a.value("w:val").toInt(&ok);
        if (ok && sz > target.szHalfPt) target.szHalfPt = sz;
    } else if (ln == QStringLiteral("rFonts")) {
        QString fam = a.value("w:eastAsia").toString().trimmed();
        if (fam.isEmpty()) fam = a.value("w:ascii").toString().trimmed();
        if (fam.isEmpty()) fam = a.value("w:hAnsi").toString().trimmed();
        if (!fam.isEmpty()) target.fontFamily = fam.toStdString();
    } else if (ln == QStringLiteral("color")) {
        std::string hex;
        if (parseHexColor6(a.value("w:val").toString(), hex, nullptr) && !hex.empty()) {
            target.colorHex = hex;
        }
    } else if (inPBdr && ln == QStringLiteral("bottom")) {
        const QString val = a.value("w:val").toString().trimmed().toLower();
        if (!val.isEmpty() && val != QStringLiteral("none") && val != QStringLiteral("nil")) {
            std::string hex;
            bool reddish = false;
            parseHexColor6(a.value("w:color").toString(), hex, &reddish);
            if (reddish) {
                target.hasBottomRuleRed = true;
                target.bottomRuleRed = true;
            }
        }
    } else if (ln == QStringLiteral("ind")) {
        const int flc = a.value("w:firstLineChars").toInt();
        const int fl = a.value("w:firstLine").toInt();
        const int hang = a.value("w:hanging").toInt();
        if (flc > 0 || fl > 0) {
            target.hasFirstIndent = true;
            target.firstLineIndent = true;
            if (flc > 0) target.firstLineChars = flc / 100.0;
            if (fl > 0) target.firstLineTwips = fl;
        } else if (hang > 0 || a.hasAttribute("w:firstLine") || a.hasAttribute("w:firstLineChars")) {
            target.hasFirstIndent = true;
            target.firstLineIndent = false;
            target.firstLineChars = 0.0;
            target.firstLineTwips = 0;
        }
    } else if (ln == QStringLiteral("spacing")) {
        bool okB = false, okA = false, okL = false;
        const int before = a.value("w:before").toInt(&okB);
        const int after = a.value("w:after").toInt(&okA);
        const int line = a.value("w:line").toInt(&okL);
        const QString rule = a.value("w:lineRule").toString().trimmed().toLower();
        if (okB && before >= 0) {
            target.hasSpaceBefore = true;
            target.spaceBeforePt = std::min(36.0, before / 20.0);
        }
        if (okA && after >= 0) {
            target.hasSpaceAfter = true;
            target.spaceAfterPt = std::min(36.0, after / 20.0);
        }
        if (okL && line > 0) {
            if (rule.isEmpty() || rule == QStringLiteral("auto")) {
                const double mult = line / 240.0;
                if (mult >= 1.0 && mult <= 3.0) target.lineSpacingMult = mult;
            }
        }
    } else if (ln == QStringLiteral("pageBreakBefore")) {
        target.hasPageBreakBefore = true;
        target.pageBreakBefore = parseXmlOnOff(a, true);
    }
}

StyleCatalog parseStyles(const QByteArray& xml) {
    StyleCatalog cat;
    QXmlStreamReader x(xml);
    std::string curId;
    StyleInfo cur;
    bool inDocDefaults = false;
    bool inStyle = false;
    int tblPrDepth = 0;
    int pBdrDepth = 0;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            const QString ln = x.name().toString();
            const QXmlStreamAttributes a = x.attributes();
            if (ln == QStringLiteral("docDefaults")) {
                inDocDefaults = true;
            } else if (ln == QStringLiteral("style")) {
                inStyle = true;
                curId = a.value("w:styleId").toString().toStdString();
                cur = StyleInfo{};
                cur.type = a.value("w:type").toString().toStdString();
                cur.isDefault = parseXmlOnOff(QXmlStreamAttributes(), false);
                if (a.hasAttribute("w:default")) {
                    const QString dv = a.value("w:default").toString().trimmed().toLower();
                    cur.isDefault = (dv == QStringLiteral("1") || dv == QStringLiteral("true"));
                }
            } else if (ln == QStringLiteral("tblPr") || ln == QStringLiteral("tcPr") || ln == QStringLiteral("trPr")) {
                ++tblPrDepth;
            } else if (ln == QStringLiteral("pBdr")) {
                ++pBdrDepth;
            } else if (inStyle && tblPrDepth == 0) {
                if (ln == QStringLiteral("name")) {
                    cur.name = a.value("w:val").toString().toStdString();
                } else if (ln == QStringLiteral("basedOn")) {
                    cur.basedOn = a.value("w:val").toString().toStdString();
                } else if (ln == QStringLiteral("outlineLvl")) {
                    cur.outlineLvl = a.value("w:val").toString().toInt();
                } else {
                    readStyleElementInto(ln, a, pBdrDepth > 0, cur.raw);
                }
            } else if (inDocDefaults && tblPrDepth == 0) {
                readStyleElementInto(ln, a, pBdrDepth > 0, cat.docDefaults);
            }
        } else if (x.isEndElement()) {
            const QString ln = x.name().toString();
            if (ln == QStringLiteral("docDefaults")) {
                inDocDefaults = false;
            } else if (ln == QStringLiteral("tblPr") || ln == QStringLiteral("tcPr") || ln == QStringLiteral("trPr")) {
                if (tblPrDepth > 0) --tblPrDepth;
            } else if (ln == QStringLiteral("pBdr")) {
                if (pBdrDepth > 0) --pBdrDepth;
            } else if (ln == QStringLiteral("style") && inStyle) {
                inStyle = false;
                if (!curId.empty()) {
                    if (cur.isDefault && (cur.type.empty() || cur.type == "paragraph") &&
                        cat.defaultParaStyleId.empty()) {
                        cat.defaultParaStyleId = curId;
                    }
                    cat.styles[curId] = std::move(cur);
                }
            }
        }
    }

    // 解析 basedOn 父样式继承链（带环路保护，最大深度 16）
    for (auto& kv : cat.styles) {
        std::vector<const StyleProps*> chain;
        std::set<std::string> visited;
        std::string curKey = kv.first;
        for (int depth = 0; depth < 16 && !curKey.empty(); ++depth) {
            if (!visited.insert(curKey).second) break;
            const auto it = cat.styles.find(curKey);
            if (it == cat.styles.end()) break;
            chain.push_back(&it->second.raw);
            curKey = it->second.basedOn;
        }
        StyleProps merged = (kv.second.type.empty() || kv.second.type == "paragraph")
                                ? cat.docDefaults
                                : StyleProps{};
        for (auto rit = chain.rbegin(); rit != chain.rend(); ++rit) {
            mergeStyleProps(merged, **rit);
        }
        kv.second.resolved = std::move(merged);
    }
    return cat;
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
                    const StyleCatalog& catalog) {
    PartResult res;
    const bool isMainDoc = (partPath == "word/document.xml");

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
    int curMaxSz = 0;
    StyleProps curInlineProps;
    bool curMidParaPageBreak = false;
    bool pendingPageBreakNext = false;
    bool curHadIns = false, curHadDel = false, curHadLink = false;
    std::vector<std::string> curNotes;
    std::vector<std::string> tcNotes;  // 单元格级备注（tcPr 先于 w:p 出现）

    // 顶层表格网格跟踪（tableDepth == 1）
    int topTableSeq = 0;
    int curTopTableId = 0;
    int curTopRow = -1;
    int curTopCol = 0;
    int curCellCol = 0;
    int curCellGridSpan = 1;

    // 上下文深度
    int insDepth = 0, delDepth = 0, hyperlinkDepth = 0, tableDepth = 0,
        fieldDepth = 0, pPrDepth = 0, pBdrDepth = 0, pSectPrDepth = 0;
    bool pSectContinuous = false;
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
        StyleProps eff = catalog.baseForParagraph(curStyle);
        mergeStyleProps(eff, curInlineProps);
        const bool wantBreakBefore =
            isMainDoc && !curInTable &&
            (pendingPageBreakNext || (eff.hasPageBreakBefore && eff.pageBreakBefore));

        if (!emptyText || !curNotes.empty()) {
            TextBlock blk;
            blk.id = curId.empty()
                ? (idPrefix.empty() ? "p" + std::to_string(pCounter)
                                    : idPrefix + "-p" + std::to_string(pCounter))
                : curId;
            blk.textUtf8 = curText.toUtf8().toStdString();
            blk.role = curInTable ? "table" : "body";
            auto it = catalog.styles.find(curStyle);
            if (it != catalog.styles.end() && looksLikeTitle(it->second) && !curInTable) {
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
            bs.align = eff.hasAlign ? eff.align : std::string();
            bs.bold = (eff.hasBold && eff.bold) || (blk.role == "title");
            bs.italic = eff.hasItalic && eff.italic;
            bs.fontSizePt = eff.szHalfPt > 0 ? (eff.szHalfPt / 2.0) : 0.0;
            bs.fontFamily = eff.fontFamily;
            bs.colorHex = eff.colorHex;
            bs.bottomRuleRed = eff.hasBottomRuleRed && eff.bottomRuleRed;
            bs.firstLineIndent = eff.hasFirstIndent && eff.firstLineIndent;
            if (bs.firstLineIndent) {
                if (eff.firstLineChars > 0.0) {
                    bs.firstLineChars = eff.firstLineChars;
                } else if (eff.firstLineTwips > 0) {
                    const double basePt = bs.fontSizePt > 0.0 ? bs.fontSizePt : 12.0;
                    bs.firstLineChars = std::clamp((eff.firstLineTwips / 20.0) / basePt, 0.5, 6.0);
                } else {
                    bs.firstLineChars = 2.0;
                }
            }
            bs.spaceBeforePt = eff.hasSpaceBefore ? eff.spaceBeforePt : 0.0;
            bs.spaceAfterPt = eff.hasSpaceAfter ? eff.spaceAfterPt : 0.0;
            bs.lineSpacingMult = eff.lineSpacingMult;
            // 首个正文块即第 1 页起点，无需前置换页；后续块尊重显式/渲染分页点
            bs.pageBreakBefore = (!res.blocks.empty() && wantBreakBefore);
            if (curInTable && curTopTableId > 0) {
                bs.tableId = curTopTableId;
                bs.tableRow = std::max(0, curTopRow);
                bs.tableCol = std::max(0, curCellCol);
                bs.gridSpan = std::max(1, curCellGridSpan);
                blk.tableId = bs.tableId;
                blk.tableRow = bs.tableRow;
                blk.tableCol = bs.tableCol;
                blk.gridSpan = bs.gridSpan;
            }
            res.styles[blk.id] = std::move(bs);

            res.maps[blk.id] = curMap;
            res.blocks.push_back(std::move(blk));
            pendingPageBreakNext = curMidParaPageBreak;
        } else {
            // 空段落若承载了分页符（如 Word 中单独成段的 Ctrl+Enter 分页），顺延至下一非空段
            if (wantBreakBefore || curMidParaPageBreak) {
                pendingPageBreakNext = true;
            }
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
        curMaxSz = 0;
        curInlineProps = StyleProps{};
        curMidParaPageBreak = false;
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
            if (ln == "pPr") {
                ++pPrDepth;
                continue;
            }
            if (ln == "pBdr") {
                ++pBdrDepth;
                continue;
            }
            if (ln == "sectPr" && pPrDepth > 0) {
                ++pSectPrDepth;
                pSectContinuous = false;
                continue;
            }
            if (ln == "type" && pSectPrDepth > 0) {
                const QString tv = a.value("w:val").toString().trimmed().toLower();
                if (tv == QStringLiteral("continuous")) pSectContinuous = true;
                continue;
            }
            if (ln == "pStyle") {
                curStyle = a.value("w:val").toString().toStdString();
                continue;
            }
            if (haveCur && (ln == "jc" || ln == "b" || ln == "i" || ln == "ind" ||
                            ln == "sz" || ln == "szCs" || ln == "rFonts" ||
                            ln == "color" || ln == "spacing" || ln == "pageBreakBefore" ||
                            (pBdrDepth > 0 && ln == "bottom"))) {
                readStyleElementInto(ln, a, pBdrDepth > 0, curInlineProps);
                if (ln == "jc" && a.value("w:val") == QStringLiteral("center")) {
                    curCentered = true;
                } else if (ln == "sz" || ln == "szCs") {
                    bool ok = false;
                    const int sz = a.value("w:val").toInt(&ok);
                    if (ok && sz > curMaxSz) curMaxSz = sz;
                }
                continue;
            }
            if (ln == "lastRenderedPageBreak") {
                if (isMainDoc && tableDepth == 0) {
                    if (haveCur && curText.trimmed().isEmpty()) {
                        curInlineProps.hasPageBreakBefore = true;
                        curInlineProps.pageBreakBefore = true;
                    } else if (haveCur) {
                        curMidParaPageBreak = true;
                    } else {
                        pendingPageBreakNext = true;
                    }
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
                if (tableDepth == 1) {
                    curTopTableId = ++topTableSeq;
                    curTopRow = -1;
                    curTopCol = 0;
                    curCellCol = 0;
                    curCellGridSpan = 1;
                } else {
                    tcNote("嵌套表格（只读）");
                }
                continue;
            }
            if (ln == "tr") {
                if (tableDepth == 1) {
                    ++curTopRow;
                    curTopCol = 0;
                }
                continue;
            }
            if (ln == "tc") {
                tcNotes.clear();
                if (tableDepth == 1) {
                    curCellCol = curTopCol;
                    curCellGridSpan = 1;
                }
                continue;
            }
            if (ln == "gridSpan") {
                tcNote("表格合并单元格 gridSpan（只读）");
                if (tableDepth == 1) {
                    curCellGridSpan = std::max(1, a.value("w:val").toInt());
                }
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
                    if (!txt.isEmpty() && curMidParaPageBreak && !curText.isEmpty()) {
                        // 同一 <w:p> 内分页符后仍有文本：保留段内换行避免前后词粘连
                        curText.append(QChar('\n'));
                        WtPosition p;
                        p.part = partPath;
                        p.wtIndex = wtCounter > 0 ? wtCounter - 1 : 0;
                        p.cpOffset = 0;
                        curMap.positions.push_back(p);
                        curMidParaPageBreak = false;
                    }
                    appendCodePoints(curText, curMap, partPath, wtCounter++, txt);
                } else {
                    x.readElementText();
                }
                continue;
            }
            if (ln == "tab" || ln == "br") {
                const QString brType = (ln == "br") ? a.value("w:type").toString().trimmed().toLower()
                                                    : QString();
                if (ln == "br" && brType == QStringLiteral("page")) {
                    if (isMainDoc && tableDepth == 0) {
                        if (haveCur && curText.trimmed().isEmpty()) {
                            curInlineProps.hasPageBreakBefore = true;
                            curInlineProps.pageBreakBefore = true;
                        } else if (haveCur) {
                            curMidParaPageBreak = true;
                        } else {
                            pendingPageBreakNext = true;
                        }
                    }
                    continue;
                }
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
            if (ln == "pPr") {
                if (pPrDepth > 0) --pPrDepth;
                continue;
            }
            if (ln == "pBdr") {
                if (pBdrDepth > 0) --pBdrDepth;
                continue;
            }
            if (ln == "sectPr" && pSectPrDepth > 0) {
                --pSectPrDepth;
                if (isMainDoc && tableDepth == 0 && !pSectContinuous) {
                    curMidParaPageBreak = true;
                }
                continue;
            }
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
            if (ln == "tc") {
                if (tableDepth == 1) {
                    curTopCol += std::max(1, curCellGridSpan);
                }
                continue;
            }
            if (ln == "tbl") {
                if (tableDepth == 1) {
                    curTopTableId = 0;
                    curTopRow = -1;
                    curTopCol = 0;
                }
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

    StyleCatalog catalog;
    if (const ZipMember* sm = findMember("word/styles.xml"))
        catalog = parseStyles(sm->data);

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

    PartResult main = walkPart(docM->data, "word/document.xml", "", catalog);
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
        PartResult pr = walkPart(m->data, part, base, catalog);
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
        PartResult pr = walkPart(fm->data, "word/footnotes.xml", "fn", catalog);
        for (auto& w : pr.warnings) out.warnings.push_back(w);
        adopt(pr, "footnote", true);
    }

    return true;
}

}  // namespace proofreader
