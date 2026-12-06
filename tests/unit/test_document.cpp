// P1 文档读取测试：TXT/DOCX 一致逻辑路径、码点 SourceMap、
// 受保护区域、安全限额与坏档不崩溃（implement.md §P1）。
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>
#include <QtTest>
#include <zip.h>

#include "common/unicode.h"
#include "document/documentReader.h"
#include "document/documentSnapshot.h"

using namespace proofreader;

#ifndef PROOF_TEST_FIXTURES
#define PROOF_TEST_FIXTURES "tests/fixtures"
#endif
#ifndef PROOF_TEST_SECURITY
#define PROOF_TEST_SECURITY "tests/security"
#endif

static std::string fx(const char* name) {
    return std::string(PROOF_TEST_FIXTURES) + "/" + name;
}
static std::string sec(const char* name) {
    return std::string(PROOF_TEST_SECURITY) + "/" + name;
}

static const TextBlock* findBlock(const DocumentSnapshot& s, const std::string& needle) {
    for (const auto& b : s.blocks)
        if (b.textUtf8.find(needle) != std::string::npos) return &b;
    return nullptr;
}

class TestDocument : public QObject {
    Q_OBJECT
private slots:
    void txtUtf8Bom();
    void txtUtf16LeBom();
    void txtAmbiguousEncoding();
    void simpleDocxTitleAndBody();
    void crossRunTypoSourceMap();
    void tableNested();
    void mixedUnicodeCodePoints();
    void headerFooterRoles();
    void imageAndLinks();
    void trackedChanges();
    void brokenArchiveNoCrash();
    void zipSlipRejected();
    void unsupportedType();
    void inspectNoModifiedFile();
    void stylesPageBreaksAndTableGrid();

private:
    static bool load(const std::string& path, DocumentSnapshot& out, ReaderError& err) {
        DocumentReader r;
        bool ok = r.load(path);
        out = r.snapshot();
        err = r.error();
        return ok;
    }
};

void TestDocument::txtUtf8Bom() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY2(load(fx("utf8.txt"), s, e),
             qPrintable(QString::fromStdString(
                 s.warnings.empty() ? std::string() : s.warnings[0])));
    QCOMPARE(e, ReaderError::Ok);
    QCOMPARE(s.kind, std::string("txt"));
    QCOMPARE(s.blocks.size(), static_cast<size_t>(2));
    QVERIFY(s.blocks[0].textUtf8.find("第一行文本。") != std::string::npos);
    QVERIFY(s.blocks[1].textUtf8.find("第二行文本。") != std::string::npos);
}

void TestDocument::txtUtf16LeBom() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("utf16le.txt"), s, e));
    QCOMPARE(s.blocks.size(), static_cast<size_t>(2));
    QVERIFY(s.blocks[0].textUtf8.find("LE 编码段落。") != std::string::npos);
}

void TestDocument::txtAmbiguousEncoding() {
    // 无 BOM 且首字节 0x00：编码不明确 → 结构化错误，不强行乱码导入
    const std::string p = "/tmp/proofreader_test_ambig.txt";
    {
        FILE* f = std::fopen(p.c_str(), "wb");
        const char data[] = "\x00\x41\x00\x42";
        fwrite(data, 1, sizeof(data) - 1, f);
        std::fclose(f);
    }
    DocumentSnapshot s; ReaderError e;
    QVERIFY(!load(p, s, e));
    QCOMPARE(e, ReaderError::BadTextEncoding);
    std::remove(p.c_str());
}

void TestDocument::simpleDocxTitleAndBody() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("simple.docx"), s, e));
    QCOMPARE(e, ReaderError::Ok);
    QCOMPARE(s.kind, std::string("docx"));
    const TextBlock* t = findBlock(s, "关于系统建设的通知");
    QVERIFY2(t, "标题块缺失");
    QCOMPARE(t->role, std::string("title"));
    QCOMPARE(t->id, std::string("10000001"));
    const TextBlock* b = findBlock(s, "为提升公文质量");
    QVERIFY2(b, "正文块缺失");
    QCOMPARE(b->role, std::string("body"));
}

void TestDocument::crossRunTypoSourceMap() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("cross_run_typo.docx"), s, e));
    const TextBlock* b = findBlock(s, "己经");
    QVERIFY2(b, "跨 Run 段落缺失");
    const SourceMap* m = s.mapFor(b->id);
    QVERIFY2(m, "SourceMap 缺失");
    QCOMPARE(m->size(), unicode::countCodePoints(b->textUtf8));
    // 定位“己经”两码点，断言其落在不同 w:t（跨 Run 可定位）
    const std::string text = b->textUtf8;
    const std::string needle = "己经";
    size_t bytePos = text.find(needle);
    // 字节偏移 → 码点偏移
    uint32_t cp = 0;
    for (size_t i = 0; i < bytePos; ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if ((c & 0xC0) != 0x80) ++cp;
    }
    const WtPosition& p1 = m->at(cp);     // 己
    const WtPosition& p2 = m->at(cp + 1); // 经
    QCOMPARE(p1.part, std::string("word/document.xml"));
    QCOMPARE(p2.part, std::string("word/document.xml"));
    QVERIFY2(p1.wtIndex != p2.wtIndex, "错词应跨 w:t（跨 Run）");
    QCOMPARE(p1.cpOffset, static_cast<uint32_t>(0));
}

void TestDocument::tableNested() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("table_nested.docx"), s, e));
    const TextBlock* merged = findBlock(s, "横向合并格");
    QVERIFY2(merged, "表格块缺失");
    QCOMPARE(merged->role, std::string("table"));
    bool hasGridSpanNote = false;
    for (const auto& n : merged->notes)
        if (n.find("gridSpan") != std::string::npos) hasGridSpanNote = true;
    QVERIFY2(hasGridSpanNote, "gridSpan 备注缺失");
    const TextBlock* inner = findBlock(s, "内层单元格");
    QVERIFY2(inner, "嵌套表格块缺失");
    QCOMPARE(inner->role, std::string("table"));
    const TextBlock* after = findBlock(s, "表格后正文");
    QVERIFY2(after, "表格后正文缺失");
    QCOMPARE(after->role, std::string("body"));
}

void TestDocument::mixedUnicodeCodePoints() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("mixed_unicode.docx"), s, e));
    const TextBlock* b = findBlock(s, "🚀");
    QVERIFY2(b, "混合文本块缺失");
    const uint32_t cp = unicode::countCodePoints(b->textUtf8);
    // “混合语言：Alpha-2 βγδ 42% ١٢٣ 🚀Ä 结束”（Ä 为 A+组合点）
    // 手工计数：混合语言：(5) Alpha-2 (7) 空格(1) βγδ (3) 空格(1) 42% (3)
    //           空格(1) ١٢٣ (3) 空格(1) 🚀 (1) 空格(1) A+̈ (2) 空格(1) 结束 (2) = 32
    QCOMPARE(cp, static_cast<uint32_t>(32));
    // emoji 应作为 1 个码点
    const std::string emoji = "\xF0\x9F\x9A\x80";
    size_t pos = b->textUtf8.find(emoji);
    QVERIFY(pos != std::string::npos);
    uint32_t cpAtEmoji = 0;
    for (size_t i = 0; i < pos; ++i)
        if ((static_cast<unsigned char>(b->textUtf8[i]) & 0xC0) != 0x80) ++cpAtEmoji;
    QCOMPARE(unicode::codePointAt(b->textUtf8, cpAtEmoji), 0x1F680u);
    // SourceMap 长度 == 码点数（含 emoji 代理对）
    const SourceMap* m = s.mapFor(b->id);
    QVERIFY(m);
    QCOMPARE(m->size(), cp);
}

void TestDocument::headerFooterRoles() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("header_footer.docx"), s, e));
    const TextBlock* h = findBlock(s, "页眉文本");
    const TextBlock* f = findBlock(s, "页脚文本");
    QVERIFY2(h && f, "页眉/页脚块缺失");
    QCOMPARE(h->role, std::string("header"));
    QCOMPARE(f->role, std::string("footer"));
    QVERIFY(h->readOnly);
    QVERIFY(h->unsupportedForPatch);
    QVERIFY(f->readOnly);
}

void TestDocument::imageAndLinks() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("image_links.docx"), s, e));
    const TextBlock* img = findBlock(s, "前文");
    QVERIFY2(img, "含图形段落缺失");
    bool hasImgNote = false, hasLinkNote = false;
    for (const auto& n : img->notes)
        if (n.find("图形对象") != std::string::npos) hasImgNote = true;
    QVERIFY2(hasImgNote, "图形备注缺失");
    QVERIFY(img->unsupportedForPatch);
    const TextBlock* link = findBlock(s, "外部链接文字");
    QVERIFY2(link, "超链接段落缺失");
    for (const auto& n : link->notes)
        if (n.find("超链接") != std::string::npos) hasLinkNote = true;
    QVERIFY2(hasLinkNote, "超链接备注缺失");
    QVERIFY(link->unsupportedForPatch);
}

void TestDocument::trackedChanges() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(fx("tracked_changes.docx"), s, e));
    const TextBlock* ins = findBlock(s, "新增插入文本");
    QVERIFY2(ins, "修订插入块缺失");
    QVERIFY(ins->readOnly);
    bool hasInsNote = false;
    for (const auto& n : ins->notes)
        if (n.find("修订插入") != std::string::npos) hasInsNote = true;
    QVERIFY2(hasInsNote, "修订插入备注缺失");
    const TextBlock* del = findBlock(s, "被删除的文本");
    QVERIFY2(del, "修订删除文本丢失（不允许丢内容）");
    QVERIFY(del->readOnly);
    bool hasDelNote = false;
    for (const auto& n : del->notes)
        if (n.find("修订删除") != std::string::npos) hasDelNote = true;
    QVERIFY2(hasDelNote, "修订删除备注缺失");
}

void TestDocument::brokenArchiveNoCrash() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(!load(fx("broken_archive.docx"), s, e));
    QVERIFY(e == ReaderError::BadArchive || e == ReaderError::UnrecognizedDocx);
}

void TestDocument::zipSlipRejected() {
    DocumentSnapshot s; ReaderError e;
    QVERIFY(!load(sec("zip_slip.docx"), s, e));
    QCOMPARE(e, ReaderError::ZipPathTraversal);
    // 不得产生被逃逸文件
    QVERIFY(!QFileInfo::exists(QDir(PROOF_TEST_SECURITY).absoluteFilePath("../evil.xml")));
}

void TestDocument::unsupportedType() {
    DocumentSnapshot s; ReaderError e;
    const std::string p = "/tmp/proofreader_test_x.doc";
    {
        FILE* f = std::fopen(p.c_str(), "wb");
        fwrite("x", 1, 1, f);
        std::fclose(f);
    }
    QVERIFY(!load(p, s, e));
    QCOMPARE(e, ReaderError::UnsupportedType);
    std::remove(p.c_str());
}

void TestDocument::inspectNoModifiedFile() {
    // 读取前后：源文件字节不变，且目录不新增文件（只读保证）
    const std::string p = fx("simple.docx");
    QFileInfo fi(QString::fromStdString(p));
    const qint64 sizeBefore = fi.size();
    const QDateTime mtimeBefore = fi.lastModified();
    QDir dir(PROOF_TEST_FIXTURES);
    const QStringList before = dir.entryList(QDir::Files);
    DocumentSnapshot s; ReaderError e;
    QVERIFY(load(p, s, e));
    QVERIFY(load(p, s, e)); // 二次读取幂等
    const QStringList after = dir.entryList(QDir::Files);
    QCOMPARE(before, after);
    QCOMPARE(fi.size(), sizeBefore);
    QCOMPARE(fi.lastModified(), mtimeBefore);
}

void TestDocument::stylesPageBreaksAndTableGrid() {
    QTemporaryDir tmp;
    const std::string docPath = (tmp.path() + "/styled_multipage.docx").toStdString();
    const std::string stylesXml =
        "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:docDefaults>"
        "<w:rPrDefault><w:rPr>"
        "<w:rFonts w:eastAsia=\"仿宋\" w:ascii=\"Times New Roman\"/>"
        "<w:sz w:val=\"32\"/>"
        "</w:rPr></w:rPrDefault>"
        "<w:pPrDefault><w:pPr><w:spacing w:line=\"360\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault>"
        "</w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"OfficialBody\">"
        "<w:name w:val=\"Normal\"/>"
        "<w:pPr><w:ind w:firstLineChars=\"200\"/></w:pPr>"
        "</w:style>"
        "<w:style w:type=\"paragraph\" w:styleId=\"RedHeader\">"
        "<w:name w:val=\"标题 1\"/>"
        "<w:basedOn w:val=\"OfficialBody\"/>"
        "<w:pPr><w:jc w:val=\"center\"/><w:ind w:firstLineChars=\"0\"/>"
        "<w:pBdr><w:bottom w:val=\"single\" w:color=\"DC2626\"/></w:pBdr></w:pPr>"
        "<w:rPr><w:rFonts w:eastAsia=\"方正小标宋简体\"/><w:b/><w:sz w:val=\"44\"/><w:color w:val=\"DC2626\"/></w:rPr>"
        "</w:style>"
        "</w:styles>";

    const std::string docXml =
        "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:body>"
        "<w:p><w:pPr><w:pStyle w:val=\"RedHeader\"/></w:pPr><w:r><w:t>某市人民政府文件</w:t></w:r></w:p>"
        "<w:p><w:r><w:t>各区县人民政府，市直各委办局：</w:t></w:r></w:p>"
        "<w:tbl>"
        "<w:tr><w:tc><w:tcPr><w:gridSpan w:val=\"2\"/></w:tcPr><w:p><w:r><w:t>重点任务清单</w:t></w:r></w:p></w:tc></w:tr>"
        "<w:tr>"
        "<w:tc><w:p><w:r><w:t>第一项</w:t></w:r></w:p></w:tc>"
        "<w:tc><w:p><w:r><w:t>加快政务协同</w:t></w:r></w:p></w:tc>"
        "</w:tr>"
        "</w:tbl>"
        "<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>"
        "<w:p><w:r><w:t>第二页正文段落。</w:t></w:r></w:p>"
        "<w:p><w:r><w:lastRenderedPageBreak/><w:t>第三页渲染分页段落。</w:t></w:r></w:p>"
        "</w:body></w:document>";

    {
        int ze = 0;
        zip_t* z = zip_open(docPath.c_str(), ZIP_CREATE | ZIP_EXCL, &ze);
        QVERIFY(z);
        zip_source_t* s1 = zip_source_buffer(z, stylesXml.data(), stylesXml.size(), 0);
        QVERIFY(zip_file_add(z, "word/styles.xml", s1, 0) >= 0);
        zip_source_t* s2 = zip_source_buffer(z, docXml.data(), docXml.size(), 0);
        QVERIFY(zip_file_add(z, "word/document.xml", s2, 0) >= 0);
        QCOMPARE(zip_close(z), 0);
    }

    DocumentSnapshot snap;
    ReaderError err;
    QVERIFY(load(docPath, snap, err));
    QCOMPARE(err, ReaderError::Ok);
    QCOMPARE(snap.blocks.size(), static_cast<size_t>(7));

    const TextBlock* redHdr = findBlock(snap, "某市人民政府文件");
    QVERIFY(redHdr);
    QCOMPARE(redHdr->role, std::string("title"));
    const BlockStyle* hdrStyle = snap.styleFor(redHdr->id);
    QVERIFY(hdrStyle);
    QCOMPARE(hdrStyle->align, std::string("center"));
    QCOMPARE(hdrStyle->fontSizePt, 22.0);
    QCOMPARE(hdrStyle->colorHex, std::string("#DC2626"));
    QVERIFY(hdrStyle->bottomRuleRed);
    QVERIFY(!hdrStyle->pageBreakBefore);

    const TextBlock* body1 = findBlock(snap, "各区县人民政府");
    QVERIFY(body1);
    QCOMPARE(body1->role, std::string("body"));
    const BlockStyle* b1Style = snap.styleFor(body1->id);
    QVERIFY(b1Style);
    QCOMPARE(b1Style->fontFamily, std::string("仿宋"));
    QCOMPARE(b1Style->fontSizePt, 16.0);
    QVERIFY(b1Style->firstLineIndent);
    QCOMPARE(b1Style->firstLineChars, 2.0);
    QCOMPARE(b1Style->lineSpacingMult, 1.5);

    const TextBlock* tblMerged = findBlock(snap, "重点任务清单");
    const TextBlock* tblC0 = findBlock(snap, "第一项");
    const TextBlock* tblC1 = findBlock(snap, "加快政务协同");
    QVERIFY(tblMerged && tblC0 && tblC1);
    QCOMPARE(snap.styleFor(tblMerged->id)->tableId, 1);
    QCOMPARE(snap.styleFor(tblMerged->id)->tableRow, 0);
    QCOMPARE(snap.styleFor(tblMerged->id)->tableCol, 0);
    QCOMPARE(snap.styleFor(tblMerged->id)->gridSpan, 2);
    QCOMPARE(snap.styleFor(tblC0->id)->tableRow, 1);
    QCOMPARE(snap.styleFor(tblC0->id)->tableCol, 0);
    QCOMPARE(snap.styleFor(tblC1->id)->tableRow, 1);
    QCOMPARE(snap.styleFor(tblC1->id)->tableCol, 1);

    const TextBlock* page2 = findBlock(snap, "第二页正文段落。");
    const TextBlock* page3 = findBlock(snap, "第三页渲染分页段落。");
    QVERIFY(page2 && page3);
    QVERIFY(snap.styleFor(page2->id)->pageBreakBefore);
    QVERIFY(snap.styleFor(page3->id)->pageBreakBefore);
    QCOMPARE(snap.mapFor(page3->id)->size(), unicode::countCodePoints(page3->textUtf8));
}

QTEST_MAIN(TestDocument)
#include "test_document.moc"
