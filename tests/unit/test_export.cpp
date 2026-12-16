// 导出层单元测试（T6/P3）：
//   - issue-schema-v1 JSON 报告头/逐 issue 字段
//   - SHA256 稳定性
//   - 跨 w:t / 修订等不可回写（V1 白名单）
//   - 副本回写：只读源、只产新副本、未修改部件逐字节一致、拒绝覆盖
//   - 宏/签名/加密文档拒绝回写
// 完全离线：不访问网络、不上传内容。
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <fstream>
#include <iterator>
#include <zip.h>

#include "document/documentReader.h"
#include "document/documentSnapshot.h"
#include "document/sourceMap.h"
#include "export/docxCopyWriter.h"
#include "export/exportCommon.h"
#include "export/reportJson.h"
#include "export/reportSarif.h"
#include "proofreader/api/types.h"
#include "rules/detectors.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"

using namespace proofreader;
using namespace proofreader::exporter;

#ifndef PROOF_TEST_FIXTURES
#define PROOF_TEST_FIXTURES "tests/fixtures"
#endif
#ifndef PROOF_TEST_SOURCE_DIR
#define PROOF_TEST_SOURCE_DIR "."
#endif

static std::string fixturePath(const char* name) {
    return std::string(PROOF_TEST_FIXTURES) + "/" + name;
}

static bool loadSnap(const std::string& path, DocumentSnapshot& out) {
    DocumentReader r;
    const bool ok = r.load(path);
    out = r.snapshot();
    return ok;
}

static const TextBlock* findBlock(const DocumentSnapshot& s,
                                  const std::string& needle) {
    for (const auto& b : s.blocks)
        if (b.textUtf8.find(needle) != std::string::npos) return &b;
    return nullptr;
}

// 在 v 中查找 part 的哈希。
static bool partHash(const std::vector<std::pair<std::string, std::string>>& v,
                     const std::string& part, std::string& out) {
    for (const auto& kv : v)
        if (kv.first == part) { out = kv.second; return true; }
    return false;
}

class TestExport : public QObject {
    Q_OBJECT
private slots:
    void sha256Stable();
    void jsonReportSchema();
    void crossRunNotApplyable();
    void copyWritebackSingleWt();
    void unmodifiedPartsIdentical();
    void copyRejectMacro();
    void ruleToApplyE2E();
    void multiplePatchesInSingleRun() {
        QTemporaryDir tmp;
        const auto src = (tmp.path() + "/multi.docx").toStdString();
        const std::string xml = "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body><w:p><w:r><w:t>甲，，乙，，丙，，</w:t></w:r></w:p></w:body></w:document>";
        int err = 0;
        auto* zip = zip_open(src.c_str(), ZIP_CREATE | ZIP_EXCL, &err);
        QVERIFY(zip);
        auto* data = zip_source_buffer(zip, xml.data(), xml.size(), 0);
        QVERIFY(zip_file_add(zip, "word/document.xml", data, 0) >= 0);
        QCOMPARE(zip_close(zip), 0);
        DocumentSnapshot snap;
        QVERIFY(loadSnap(src, snap));
        rules::RuleEngine engine;
        for (auto& d : rules::makeBuiltInDetectors()) engine.registerDetector(std::move(d));
        engine.loadRules(rules::loadRulePack(rules::builtInRulesJson()));
        std::vector<ApplyDecision> decisions;
        for (const auto& i : engine.check(snap.blocks, "docx", "word/document.xml"))
            if (i.safeToOfferApply) decisions.push_back({i, true});
        QCOMPARE(decisions.size(), size_t(3));
        const auto out = (tmp.path() + "/out.docx").toStdString();
        const auto result = DocxCopyWriter::writeCopy(src, out, decisions, snap, {});
        QVERIFY2(result.ok, result.error.c_str());
        QCOMPARE(result.applied, 3);
        QCOMPARE(result.skipped, 0);
        DocumentSnapshot corrected;
        QVERIFY(loadSnap(out, corrected));
        QCOMPARE(corrected.blocks.front().textUtf8, std::string("甲，乙，丙，"));
        QCOMPARE(result.sourceSha256Before, result.sourceSha256After);
    }

    void trackChangesAndCommentsAndSarifDiffExport() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto src = (tmp.path() + "/track_src.docx").toStdString();
        const std::string contentTypesXml =
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
            "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
            "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
            "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
            "</Types>";
        const std::string relsXml =
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
            "</Relationships>";
        const std::string docXml =
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
            "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
            "<w:body>"
            "<w:p><w:r><w:rPr><w:b/><w:color w:val=\"CC0000\"/></w:rPr><w:t>国办发[2026]03号</w:t></w:r></w:p>"
            "<w:p><w:r><w:t>核定经费人民币壹拾贰万伍仟元整（¥123,000.00元），研究，，决定部署。</w:t></w:r></w:p>"
            "</w:body></w:document>";

        {
            int err = 0;
            auto* zip = zip_open(src.c_str(), ZIP_CREATE | ZIP_EXCL, &err);
            QVERIFY(zip);
            auto addPart = [&](const char* name, const std::string& body) {
                auto* s = zip_source_buffer(zip, body.data(), body.size(), 0);
                QVERIFY(zip_file_add(zip, name, s, 0) >= 0);
            };
            addPart("[Content_Types].xml", contentTypesXml);
            addPart("word/_rels/document.xml.rels", relsXml);
            addPart("word/document.xml", docXml);
            QCOMPARE(zip_close(zip), 0);
        }
        const std::string origSha = fileSha256Hex(src);

        DocumentSnapshot snap;
        QVERIFY(loadSnap(src, snap));
        rules::RuleEngine engine;
        for (auto& d : rules::makeBuiltInDetectors()) engine.registerDetector(std::move(d));
        engine.loadRules(rules::loadRulePack(rules::builtInRulesJson()));
        const auto issues = engine.check(snap.blocks, "docx", "word/document.xml");

        std::vector<ApplyDecision> decisions;
        DocxExportOptions opts;
        opts.mode = DocxExportMode::TrackChangesWithComments;
        opts.author = "测试核稿人";
        opts.timestampIso = "2026-12-12T10:00:00Z";
        for (const auto& iss : issues) {
            if (iss.safeToOfferApply && isApplySupported(snap, iss)) {
                decisions.push_back({iss, true});
            } else if (isPatchLocationSafe(snap, iss)) {
                opts.commentIssues.push_back(iss);
            }
        }
        QVERIFY(decisions.size() >= 2);
        QVERIFY(!opts.commentIssues.empty());

        const auto out = (tmp.path() + "/track_comments.docx").toStdString();
        const auto res = DocxCopyWriter::writeCopy(src, out, decisions, snap, {}, opts);
        QVERIFY2(res.ok, res.error.c_str());
        QVERIFY(res.applied >= 2);
        QVERIFY(res.commented >= 1);
        QCOMPARE(fileSha256Hex(src), origSha);

        // 读取生成的 ZIP 包校验 OOXML Track Changes 与 comments.xml 结构完整性
        auto readZipPart = [](const std::string& zipPath, const char* entryName) -> std::string {
            int zerr = 0;
            zip_t* z = zip_open(zipPath.c_str(), ZIP_RDONLY, &zerr);
            if (!z) return {};
            zip_stat_t st;
            zip_stat_init(&st);
            if (zip_stat(z, entryName, 0, &st) != 0) { zip_close(z); return {}; }
            zip_file_t* zf = zip_fopen(z, entryName, 0);
            if (!zf) { zip_close(z); return {}; }
            std::string buf(st.size, '\0');
            zip_fread(zf, buf.data(), st.size);
            zip_fclose(zf);
            zip_close(z);
            return buf;
        };

        const std::string outDocXml = readZipPart(out, "word/document.xml");
        const std::string outCommentsXml = readZipPart(out, "word/comments.xml");
        const std::string outRelsXml = readZipPart(out, "word/_rels/document.xml.rels");
        const std::string outTypesXml = readZipPart(out, "[Content_Types].xml");

        QVERIFY2(outDocXml.find("<w:del ") != std::string::npos &&
                 outDocXml.find("<w:delText") != std::string::npos, outDocXml.c_str());
        QVERIFY2(outDocXml.find("<w:ins ") != std::string::npos, outDocXml.c_str());
        // 原 <w:rPr> 红色加粗样式在修订节点中必须无损保留
        QVERIFY2(outDocXml.find("<w:color w:val=\"CC0000\"/>") != std::string::npos, outDocXml.c_str());
        QVERIFY2(outDocXml.find("w:commentRangeStart") != std::string::npos &&
                 outDocXml.find("w:commentReference") != std::string::npos, outDocXml.c_str());
        QVERIFY2(outCommentsXml.find("<w:comments") != std::string::npos &&
                 outCommentsXml.find("壹拾贰万叁仟元整") != std::string::npos, outCommentsXml.c_str());
        QVERIFY2(outRelsXml.find("relationships/comments") != std::string::npos, outRelsXml.c_str());
        QVERIFY2(outTypesXml.find("/word/comments.xml") != std::string::npos, outTypesXml.c_str());

        // 同时验证 SARIF 2.1.0 与 Unified Diff 渲染合法性
        ReportMeta meta;
        meta.sourcePath = src;
        meta.kind = "docx";
        meta.runMode = "rules";
        meta.softwareVersion = "0.8.0";
        meta.rulesPackVersion = "1.6.0";
        const std::string sarif = renderSarifReport(meta, snap, issues);
        const auto sarifDoc = QJsonDocument::fromJson(QByteArray::fromStdString(sarif));
        QVERIFY(sarifDoc.isObject());
        QCOMPARE(sarifDoc.object().value("version").toString(), QStringLiteral("2.1.0"));
        QVERIFY(!sarifDoc.object().value("runs").toArray().isEmpty());

        const std::string udiff = renderUnifiedDiffReport(meta, snap, issues);
        QVERIFY2(udiff.find("--- a/") != std::string::npos &&
                 udiff.find("+国办发〔2026〕3号") != std::string::npos &&
                 udiff.find("NUMERIC.ARITHMETIC") != std::string::npos, udiff.c_str());
    }

private:
    // 读取 fixture 到快照；失败则记录并返回空快照（后续断言会自然失败）。
    DocumentSnapshot mustLoad(const char* name) {
        DocumentSnapshot s;
        if (!loadSnap(fixturePath(name), s))
            qWarning("load fixture failed: %s", name);
        return s;
    }
};

// ---------- SHA256 稳定性 ----------
void TestExport::sha256Stable() {
    // 已知向量：SHA256("abc")。
    const std::string abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9c"
                            "b410ff61f20015ad";
    QCOMPARE(sha256Hex("abc"), std::string(abc));
    // 空串向量。
    const std::string empty =
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
    QCOMPARE(sha256Hex(""), std::string(empty));
    // 文件哈希 == 字节哈希（同一内容）。
    const std::string f = fixturePath("copy_target.docx");
    const std::string fileH = fileSha256Hex(f);
    QVERIFY2(!fileH.empty(), "fileSha256Hex 应非空");
    QCOMPARE(fileH.size(), size_t(64));
    // 重复读取稳定。
    QCOMPARE(fileSha256Hex(f), fileH);
    // 不存在的文件 → 空串。
    QVERIFY(fileSha256Hex("/nonexistent/proofreader/nope.docx").empty());
}

// ---------- JSON 报告 schema ----------
void TestExport::jsonReportSchema() {
    const DocumentSnapshot snap = mustLoad("copy_target.docx");
    const TextBlock* blk = findBlock(snap, "研究，，决定部署。");
    QVERIFY2(blk != nullptr, "copy_target 块应存在");

    ReportMeta meta;
    meta.sourcePath = "SOME/path/doc.docx";
    meta.fileSha256 = std::string(64, 'a');
    meta.kind = "docx";
    meta.runMode = "rules";
    meta.rulesPackVersion = "rules-2026.11.01";
    meta.hasModel = false;
    meta.modelPackVersion = "";
    meta.softwareVersion = "0.1.0";
    meta.platformArch = "x86_64";
    meta.generatedAt = "2026-11-08T00:00:00Z";
    meta.checkScope = "docx";

    Issue iss;
    iss.id = "PUNCT.DUPLICATE-0001";
    iss.category = "PUNCT";
    iss.severity = "error";
    iss.anchor.part = "word/document.xml";
    iss.anchor.blockId = blk->id;
    iss.anchor.span.startCp = 2;
    iss.anchor.span.endCp = 4;
    iss.original = "，，";
    iss.suggestion = "，";
    iss.explanation = "连续重复标点";
    iss.sourceKind = "rule";
    iss.sourceId = "PUNCT.DUPLICATE";
    iss.sourceVersion = meta.rulesPackVersion;
    iss.safeToOfferApply = false;  // 规则层未标记可应用 → apply_supported=false

    const std::string json = renderJsonReport(meta, snap, {iss});

    // 必须是合法 JSON。
    const QJsonParseError perr{};
    Q_UNUSED(perr);
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    QVERIFY2(doc.isObject(), "报告应为 JSON 对象");
    const QJsonObject root = doc.object();
    QCOMPARE(root.value("schema").toString().toStdString(), std::string("issue-schema-v1"));

    const QJsonObject rep = root.value("report").toObject();
    QCOMPARE(rep.value("file").toString().toStdString(), meta.sourcePath);
    QCOMPARE(rep.value("file_sha256").toString().toStdString(), meta.fileSha256);
    QCOMPARE(rep.value("kind").toString().toStdString(), std::string("docx"));
    QCOMPARE(rep.value("run_mode").toString().toStdString(), std::string("rules"));
    QCOMPARE(rep.value("rules_pack_version").toString().toStdString(),
             std::string("rules-2026.11.01"));
    QCOMPARE(rep.value("has_model").toBool(), false);
    // 无模型 → model_pack_version 应为 JSON null。
    QVERIFY(rep.value("model_pack_version").isNull());
    QCOMPARE(rep.value("software_version").toString().toStdString(), std::string("0.1.0"));
    QCOMPARE(rep.value("platform_arch").toString().toStdString(), std::string("x86_64"));
    QCOMPARE(rep.value("generated_at").toString().toStdString(),
             std::string("2026-11-08T00:00:00Z"));
    QCOMPARE(rep.value("check_scope").toString().toStdString(), std::string("docx"));
    QVERIFY(rep.contains("unchecked_structures"));
    QVERIFY(rep.value("unchecked_structures").isArray());

    const QJsonArray issues = root.value("issues").toArray();
    QCOMPARE(issues.size(), 1);
    const QJsonObject o = issues.at(0).toObject();
    QCOMPARE(o.value("issue_id").toString().toStdString(), iss.id);
    QCOMPARE(o.value("category").toString().toStdString(), iss.category);
    QCOMPARE(o.value("severity").toString().toStdString(), iss.severity);
    QCOMPARE(o.value("source").toString().toStdString(), iss.sourceKind);
    QCOMPARE(o.value("source_id").toString().toStdString(), iss.sourceId);
    QCOMPARE(o.value("source_version").toString().toStdString(), iss.sourceVersion);
    const QJsonObject anchor = o.value("anchor").toObject();
    QCOMPARE(anchor.value("part").toString().toStdString(), iss.anchor.part);
    QCOMPARE(anchor.value("block_id").toString().toStdString(), iss.anchor.blockId);
    QCOMPARE(anchor.value("start_cp").toInt(), 2);
    QCOMPARE(anchor.value("end_cp").toInt(), 4);
    QCOMPARE(o.value("original").toString().toStdString(), iss.original);
    QCOMPARE(o.value("suggestion").toString().toStdString(), iss.suggestion);
    QCOMPARE(o.value("explanation").toString().toStdString(), iss.explanation);
    QCOMPARE(o.value("review_state").toString().toStdString(), std::string("pending"));
    // apply_supported 为布尔且为 false（safeToOfferApply=false）。
    QVERIFY(o.value("apply_supported").isBool());
    QCOMPARE(o.value("apply_supported").toBool(), false);
}

// ---------- 跨 w:t 不可回写 ----------
void TestExport::crossRunNotApplyable() {
    const DocumentSnapshot snap = mustLoad("cross_run_typo.docx");
    const TextBlock* blk = findBlock(snap, "己经");
    QVERIFY2(blk != nullptr, "cross_run 块应存在");
    const SourceMap* map = snap.mapFor(blk->id);
    QVERIFY2(map != nullptr && !map->empty(), "cross_run 块应有 SourceMap");

    // 找到一个跨 w:t 边界（相邻码点落在不同 wtIndex）。
    uint32_t boundary = 0;
    bool found = false;
    for (uint32_t i = 0; i + 1 < map->size(); ++i) {
        if (map->at(i).wtIndex != map->at(i + 1).wtIndex) {
            boundary = i;
            found = true;
            break;
        }
    }
    QVERIFY2(found, "cross_run_typo 应存在跨 w:t 边界");

    // 手动构造 safeToOfferApply=true 的跨 w:t issue（跨度覆盖边界）。
    const uint32_t s = boundary;
    const uint32_t e = boundary + 2;
    Issue iss;
    iss.id = "XRUN-TEST";
    iss.anchor.part = "word/document.xml";
    iss.anchor.blockId = blk->id;
    iss.anchor.span.startCp = s;
    iss.anchor.span.endCp = e;
    iss.original = blk->textUtf8.substr(s * 3, (e - s) * 3);  // 中文 3 字节/码点，近似即可
    iss.suggestion = "X";
    iss.safeToOfferApply = true;

    // 跨 w:t → 即使 safeToOfferApply=true 也不可回写。
    QCOMPARE(isApplySupported(snap, iss), false);
    // JSON 报告也应标记 apply_supported=false。
    ReportMeta meta;
    meta.sourcePath = fixturePath("cross_run_typo.docx");
    meta.kind = "docx";
    meta.runMode = "rules";
    const std::string json = renderJsonReport(meta, snap, {iss});
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    const QJsonObject o = doc.object().value("issues").toArray().at(0).toObject();
    QCOMPARE(o.value("apply_supported").toBool(), false);
}

// ---------- 副本回写：单一 w:t ----------
void TestExport::copyWritebackSingleWt() {
    const std::string src = fixturePath("copy_target.docx");
    const DocumentSnapshot snap = mustLoad("copy_target.docx");
    const TextBlock* blk = findBlock(snap, "研究，，决定部署。");
    QVERIFY2(blk != nullptr, "copy_target 块应存在");
    QCOMPARE(blk->textUtf8, std::string("研究，，决定部署。"));

    // 修正 "，，" → "，"（码点 2..4，落在唯一 w:t 内、连续）。
    Issue iss;
    iss.id = "PUNCT.DUPLICATE-0001";
    iss.category = "PUNCT";
    iss.severity = "error";
    iss.anchor.part = "word/document.xml";
    iss.anchor.blockId = blk->id;
    iss.anchor.span.startCp = 2;
    iss.anchor.span.endCp = 4;
    iss.original = "，，";
    iss.suggestion = "，";
    iss.explanation = "连续重复标点";
    iss.sourceKind = "rule";
    iss.sourceId = "PUNCT.DUPLICATE";
    iss.sourceVersion = "rules-test";
    iss.safeToOfferApply = true;

    QVERIFY(isApplySupported(snap, iss));

    const std::string shaBefore = fileSha256Hex(src);
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const std::string out = (tmp.path() + "/out.docx").toStdString();

    ApplyDecision d;
    d.issue = iss;
    d.accepted = true;

    const WriteResult r = DocxCopyWriter::writeCopy(src, out, {d}, snap, SecurityLimits{});
    QVERIFY2(r.ok, r.error.c_str());
    QCOMPARE(r.applied, 1);
    QCOMPARE(r.skipped, 0);
    // 源文件逐字节不变。
    QCOMPARE(r.sourceSha256Before, shaBefore);
    QCOMPARE(r.sourceSha256After, shaBefore);
    QCOMPARE(fileSha256Hex(src), shaBefore);
    // 输出文件已生成。
    QVERIFY(QFileInfo::exists(QString::fromStdString(out)));

    // 输出正文应被修正。
    DocumentSnapshot outSnap;
    QVERIFY(loadSnap(out, outSnap));
    const TextBlock* outBlk = findBlock(outSnap, "决定部署");
    QVERIFY2(outBlk != nullptr, "输出应含修正后正文");
    QCOMPARE(outBlk->textUtf8, std::string("研究，决定部署。"));
    // 旧文本不再出现。
    const TextBlock* oldBlk = findBlock(outSnap, "，，");
    QVERIFY2(oldBlk == nullptr, "输出不应再含重复标点");

    // 修改部件哈希变化，未修改部件哈希一致。
    std::string docBefore, docAfter;
    QVERIFY(partHash(r.partHashesBefore, "word/document.xml", docBefore));
    QVERIFY(partHash(r.partHashesAfter, "word/document.xml", docAfter));
    QVERIFY2(docBefore != docAfter, "word/document.xml 哈希应变化");
    for (const auto& bh : r.partHashesBefore) {
        if (bh.first == "word/document.xml") continue;
        std::string after;
        if (partHash(r.partHashesAfter, bh.first, after))
            QCOMPARE(after, bh.second);
    }

    // 目标已存在 → 拒绝覆盖。
    const WriteResult r2 = DocxCopyWriter::writeCopy(src, out, {d}, snap, SecurityLimits{});
    QVERIFY(!r2.ok);
    QVERIFY2(r2.error.find("已存在") != std::string::npos,
             qPrintable("拒绝原因应含“已存在”"));
}

// ---------- 未修改部件逐字节一致（独立验证） ----------
void TestExport::unmodifiedPartsIdentical() {
    const std::string src = fixturePath("copy_target.docx");
    const DocumentSnapshot snap = mustLoad("copy_target.docx");
    const TextBlock* blk = findBlock(snap, "研究，，决定部署。");
    QVERIFY(blk != nullptr);

    Issue iss;
    iss.id = "PUNCT-1";
    iss.anchor.part = "word/document.xml";
    iss.anchor.blockId = blk->id;
    iss.anchor.span.startCp = 2;
    iss.anchor.span.endCp = 4;
    iss.original = "，，";
    iss.suggestion = "，";
    iss.safeToOfferApply = true;

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const std::string out = (tmp.path() + "/out2.docx").toStdString();

    ApplyDecision d;
    d.issue = iss;
    d.accepted = true;
    const WriteResult r = DocxCopyWriter::writeCopy(src, out, {d}, snap, SecurityLimits{});
    QVERIFY2(r.ok, r.error.c_str());

    // 至少存在 2 个未修改部件（[Content_Types].xml、_rels/.rels 等）。
    int untouched = 0;
    for (const auto& bh : r.partHashesBefore) {
        if (bh.first == "word/document.xml") continue;
        std::string after;
        if (partHash(r.partHashesAfter, bh.first, after)) {
            QCOMPARE(after, bh.second);
            ++untouched;
        }
    }
    QVERIFY2(untouched >= 2, "应至少校验 2 个未修改部件逐字节一致");
}

// ---------- 宏文档拒绝回写 ----------
void TestExport::copyRejectMacro() {
    const std::string src = fixturePath("macro.docx");
    const std::string shaBefore = fileSha256Hex(src);
    QVERIFY(!shaBefore.empty());

    // 即使 decisions 为空，含 vbaProject.bin 也应整体拒绝（在应用前）。
    DocumentSnapshot snap;  // writeCopy 在拒绝前不依赖快照
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const std::string out = (tmp.path() + "/macro_out.docx").toStdString();

    const WriteResult r = DocxCopyWriter::writeCopy(src, out, {}, snap, SecurityLimits{});
    QVERIFY(!r.ok);
    QVERIFY2(r.error.find("宏") != std::string::npos,
             qPrintable("拒绝原因应含“宏”"));
    // 不产生输出文件，源文件不变。
    QVERIFY(!QFileInfo::exists(QString::fromStdString(out)));
    QCOMPARE(fileSha256Hex(src), shaBefore);
}

// ---------- 规则→报告→apply 端到端（真实内置规则包） ----------
// T7：验证 implement.md P3.3 示例——真实规则包中 PUNCT.DUPLICATE（，，→，）
// autofix_safe=true → 报告 apply_supported=true → writeCopy 正确写出新副本且原文未改。
void TestExport::ruleToApplyE2E() {
    const std::string src = fixturePath("copy_target.docx");
    const DocumentSnapshot snap = mustLoad("copy_target.docx");
    const TextBlock* blk = findBlock(snap, "研究，，决定部署。");
    QVERIFY2(blk != nullptr, "copy_target 块应存在");

    // 读取真实内置规则包（resources/rules/builtin_rules.json）。
    const std::string rulesPath =
        std::string(PROOF_TEST_SOURCE_DIR) + "/resources/rules/builtin_rules.json";
    std::ifstream in(rulesPath, std::ios::binary);
    QVERIFY2(in.good(), "应能打开内置规则包");
    const std::string rulesJson((std::istreambuf_iterator<char>(in)),
                                std::istreambuf_iterator<char>());

    // 真实规则包：PUNCT.DUPLICATE 已开启 autofix_safe（package 1.4.0）。
    const rules::RulePack pack = rules::loadRulePack(rulesJson);
    QCOMPARE(pack.packageVersion, std::string("1.6.0"));
    bool dupRuleSafe = false;
    for (const auto& r : pack.rules)
        if (r.ruleId == "PUNCT.DUPLICATE") dupRuleSafe = r.autofixSafe;
    QVERIFY2(dupRuleSafe, "内置规则包 PUNCT.DUPLICATE 应 autofix_safe=true");

    // 组装引擎（CLI runRules 的最小集：内置检测器 + 规则包）。
    rules::RuleEngine engine;
    for (auto& det : rules::makeBuiltInDetectors())
        engine.registerDetector(std::move(det));
    engine.loadRules(pack);
    const std::vector<Issue> issues =
        engine.check(snap.blocks, "docx", "word/document.xml");

    // 定位规则产出的 PUNCT.DUPLICATE（，，→，）issue。
    const Issue* dup = nullptr;
    for (const auto& iss : issues)
        if (iss.sourceId == "PUNCT.DUPLICATE" && iss.original == "，，") {
            dup = &iss;
            break;
        }
    QVERIFY2(dup != nullptr, "规则应产出 PUNCT.DUPLICATE（，，）issue");

    // 真实规则链路：safeToOfferApply 由 autofix_safe 传导为 true，且可回写。
    QVERIFY2(dup->safeToOfferApply, "PUNCT.DUPLICATE issue 应 safeToOfferApply=true");
    QVERIFY2(isApplySupported(snap, *dup), "PUNCT.DUPLICATE 应可回写");

    // 报告层：apply_supported 应为 true（spec P3.3 示例）。
    ReportMeta meta;
    meta.sourcePath = src;
    meta.kind = "docx";
    meta.runMode = "rules";
    meta.rulesPackVersion = pack.packageVersion;
    meta.hasModel = false;
    meta.modelPackVersion = "";
    meta.checkScope = "docx";
    const std::string json = renderJsonReport(meta, snap, issues);
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    bool reportApplySupported = false;
    for (const QJsonValue& v : doc.object().value("issues").toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value("source_id").toString().toStdString() == "PUNCT.DUPLICATE" &&
            o.value("original").toString().toStdString() == "，，") {
            reportApplySupported = o.value("apply_supported").toBool();
            break;
        }
    }
    QVERIFY2(reportApplySupported, "报告应标记 PUNCT.DUPLICATE apply_supported=true");

    // 端到端：默认接受全部 safeToOfferApply（等价 CLI apply 无 --id）→ 写新副本。
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const std::string out = (tmp.path() + "/e2e_applied.docx").toStdString();
    std::vector<ApplyDecision> decisions;
    for (const auto& iss : issues) {
        ApplyDecision d;
        d.issue = iss;
        d.accepted = iss.safeToOfferApply;
        decisions.push_back(std::move(d));
    }
    const WriteResult r =
        DocxCopyWriter::writeCopy(src, out, decisions, snap, SecurityLimits{});
    QVERIFY2(r.ok, r.error.c_str());
    QCOMPARE(r.applied, 1);
    QCOMPARE(r.skipped, 0);
    QCOMPARE(r.sourceSha256Before, r.sourceSha256After);  // 原文未改
    QCOMPARE(fileSha256Hex(src), r.sourceSha256After);

    // 副本正文应被修正：研究，，决定部署。→ 研究，决定部署。
    DocumentSnapshot outSnap;
    QVERIFY(loadSnap(out, outSnap));
    const TextBlock* outBlk = findBlock(outSnap, "决定部署");
    QVERIFY2(outBlk != nullptr, "输出应含修正后正文");
    QCOMPARE(outBlk->textUtf8, std::string("研究，决定部署。"));
    QVERIFY2(findBlock(outSnap, "，，") == nullptr, "输出不应再含重复标点");
}

QTEST_MAIN(TestExport)
#include "test_export.moc"
