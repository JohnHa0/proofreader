// 规则引擎单元测试（P2）：每条规则 ≥3 正例 + ≥3 困难负例 + 带引用语样例。
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest/QtTest>
#include "export/reportHtml.h"
#include "rules/detectors.h"
#include "rules/hunspellEngine.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"
#include "rules/termDictionary.h"

using namespace proofreader;
using namespace proofreader::rules;

namespace {
TextBlock makeBlock(const std::string& id, const std::string& text,
                    const std::string& role = "body") {
    TextBlock b;
    b.id = id;
    b.textUtf8 = text;
    b.role = role;
    return b;
}

std::vector<Issue> runRule(const std::vector<TextBlock>& blocks,
                           const std::string& sourceId) {
    const auto pack = loadRulePack(builtInRulesJson());
    RuleEngine engine;
    for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
    engine.loadRules(pack);
    const auto issues = engine.check(blocks, "docx");
    std::vector<Issue> out;
    for (auto is : issues)
        if (is.sourceId == sourceId) out.push_back(std::move(is));
    return out;
}

// R09/R10 测试辅助（T3）
QString testHunspellDir() {
#ifdef PROOF_TEST_HUNSPELL_DIR
    return QString::fromUtf8(PROOF_TEST_HUNSPELL_DIR);
#else
    return QString();
#endif
}
std::vector<Issue> runTerm(const std::vector<TextBlock>& blocks,
                           const TermDictionary& dict) {
    const auto pack = loadRulePack(builtInRulesJson());
    RuleEngine engine;
    engine.registerDetector(makeTermDetector(dict));
    engine.loadRules(pack);
    std::vector<Issue> out;
    for (auto is : engine.check(blocks, "docx"))
        if (is.sourceId == "TERM.PROPER_NAME") out.push_back(std::move(is));
    return out;
}
std::vector<Issue> runSpell(const std::vector<TextBlock>& blocks,
                            const HunspellEngine& engine,
                            const std::vector<std::string>& userWords = {}) {
    const auto pack = loadRulePack(builtInRulesJson());
    RuleEngine engine2;
    engine2.registerDetector(makeEnglishTypoDetector(engine, userWords));
    engine2.loadRules(pack);
    std::vector<Issue> out;
    for (auto is : engine2.check(blocks, "docx"))
        if (is.sourceId == "SPELL.ENGLISH") out.push_back(std::move(is));
    return out;
}
bool hasSubstr(const std::string& hay, const std::string& needle)
{
    return hay.find(needle) != std::string::npos;
}
}  // namespace

class TestRules : public QObject {
    Q_OBJECT
private slots:
    void expressionFamiliesAndLiteralSpans() {
        R19Expression detector;
        struct Case { const char* text; const char* original; const char* suggestion; FixKind kind; };
        const std::vector<Case> cases{
            {"🚀应当增强工作效率。", "增强", "提高", FixKind::Replace},
            {"请认@真落实工作。", "@", "", FixKind::Delete},
            {"不断加强干部的管理水平。", "加强", "提高", FixKind::Replace},
            {"大家要发挥优良传统。", "发挥", "发扬", FixKind::Replace},
            {"充分发扬团队作用。", "发扬", "发挥", FixKind::Replace},
            {"要改善基层的工作方法。", "改善", "改进", FixKind::Replace},
            {"明天召开项目启动仪式。", "召开", "举行", FixKind::Replace},
            {"虽然条件艰苦，所以大家没有放弃。", "所以", "但是", FixKind::Replace},
            {"只有坚持改革，就能取得进步。", "就", "才", FixKind::Replace},
            {"不仅提高效率，而是降低成本。", "而是", "而且", FixKind::Replace},
            {"本着公开透明为原则。", "本着", "以", FixKind::Replace},
            {"互相彼此沟通。", "彼此", "", FixKind::Delete},
            {"目的是为了改善生活。", "为了", "", FixKind::Delete},
            {"改进基层的生产条件。", "改进", "改善", FixKind::Replace},
            {"必须履行处罚决定。", "履行", "执行", FixKind::Replace},
            {"认真执行法定职责。", "执行", "履行", FixKind::Replace},
            {"我们要建立优异成绩。", "建立", "取得", FixKind::Replace},
            {"各部门要取得工作机制。", "取得", "建立", FixKind::Replace},
            {"大家要提高重重困难。", "提高", "克服", FixKind::Replace},
            {"尽管预算紧张，因此我们继续推进。", "因此", "但是", FixKind::Replace},
            {"因为下雨，但是比赛取消了。", "但是", "", FixKind::ReviewOnly},
            {"只要措施到位，才能取得成效。", "才", "就", FixKind::Replace},
            {"不是缺少能力，而且缺少准备。", "而且", "", FixKind::ReviewOnly},
            {"围绕群众需求为中心。", "围绕", "以", FixKind::Replace},
            {"从群众需求为出发点。", "从", "以", FixKind::Replace},
            {"原因是由于沟通不足。", "由于", "", FixKind::Delete},
            {"我亲眼目睹到事故发生。", "到", "", FixKind::Delete},
            {"由于暴雨，使道路中断。", "由于暴雨，使", "", FixKind::ReviewOnly},
            {"通过持续努力，使工作有序推进。", "通过持续努力，使", "", FixKind::ReviewOnly}
        };
        for (const auto& example : cases) {
            const auto block = makeBlock("p", example.text);
            const auto issues = detector.check(block, {block});
            QVERIFY2(!issues.empty(), example.text);
            QCOMPARE(issues[0].original, std::string(example.original));
            QCOMPARE(issues[0].suggestion, std::string(example.suggestion));
            QCOMPARE(issues[0].fixKind, example.kind);
            QCOMPARE(unicode::sliceCp(block.textUtf8, issues[0].anchor.span.startCp, issues[0].anchor.span.endCp), issues[0].original);
            QVERIFY(!issues[0].safeToOfferApply);
        }
        for (const auto* text : {"提高工作效率。", "增强责任意识。", "发扬优良传统。", "发挥团队作用。",
                "召开专项工作会议。", "举行项目启动仪式。", "履行法定职责。", "执行处罚决定。",
                "虽然条件艰苦，但是大家没有放弃。", "因为下雨，所以比赛取消了。", "只有三个人，就完成了任务。",
                "只有这样，才能取得进步。", "不仅提高效率，而且降低成本。", "通过持续努力，我们取得了进步。"}) {
            const auto block = makeBlock("p", text);
            QVERIFY2(detector.check(block, {block}).empty(), text);
        }
        for (const auto* text : {"充分发挥优良传统的优势。", "增强工作效率意识。", "扩大服务水平评价范围。",
                "改善工作方法的适应性。", "改进生产条件的保障机制。", "召开项目启动仪式筹备会议。",
                "建立良好成绩评估体系。", "执行法定职责清单中的要求。", "请发送到 test@example.com。"}) {
            const auto block = makeBlock("p", text);
            QVERIFY2(detector.check(block, {block}).empty(), text);
        }
        // The existing concrete wording fix takes precedence over a generic template.
        const auto old = makeBlock("p", "本着以人为本为原则。");
        QVERIFY(runRule({old}, "LANG.EXPRESSION").empty());
        QVERIFY(!runRule({old}, "OFFICIAL.WORDING").empty());
    }
    void documentRulesPreserveAnchors() {
        const auto blocks = std::vector<TextBlock>{
            makeBlock("p1", "一、工作安排"), makeBlock("p2", "三、工作安排"),
            makeBlock("p3", "详见附件2"), makeBlock("p4", "日期2026年13月1日")};
        RuleEngine engine;
        for (auto& d : makeBuiltInDetectors()) engine.registerDetector(std::move(d));
        engine.loadRules(loadRulePack(builtInRulesJson()));
        const auto issues = engine.check(blocks, "docx");
        QVERIFY(issues.size() >= 3);
        for (const auto& issue : issues) {
            const auto b = std::find_if(blocks.begin(), blocks.end(), [&](const TextBlock& b) { return b.id == issue.anchor.blockId; });
            QVERIFY(b != blocks.end());
            QCOMPARE(QString::fromStdString(unicode::sliceCp(b->textUtf8, issue.anchor.span.startCp, issue.anchor.span.endCp)), QString::fromStdString(issue.original));
        }
    }
    void punctuationRunIsFullyCorrected() {
        const auto issues = runRule({makeBlock("p1", "甲，，，，乙")}, "PUNCT.DUPLICATE");
        QCOMPARE(issues.size(), size_t(1));
        QCOMPARE(issues[0].original, std::string("，，，，"));
        QCOMPARE(issues[0].suggestion, std::string("，"));
    }
    void repeatedIssuesAcrossBlocks() {
        const auto issues = runRule({makeBlock("p2", "首段，，内容"),
                                     makeBlock("p10", "首段，，内容")}, "PUNCT.DUPLICATE");
        QCOMPARE(issues.size(), size_t(2));
        QCOMPARE(issues[0].anchor.blockId, std::string("p2"));
        QCOMPARE(issues[1].anchor.blockId, std::string("p10"));
    }
    // ---------- 规则包 ----------
    void incrementalCacheMatchesFullReview() {
        RuleEngine engine;
        for (auto& detector : makeBuiltInDetectors()) engine.registerDetector(std::move(detector));
        engine.loadRules(loadRulePack(builtInRulesJson()));
        BlockCheckCache cache(64);
        CheckObserver observer;
        int hits = 0, misses = 0;
        observer.cache = &cache; observer.cacheNamespace = "resources-v1";
        observer.cacheHits = &hits; observer.cacheMisses = &misses;
        const std::vector<TextBlock> first{makeBlock("a", "研究，，决定。"), makeBlock("b", "事情以经发生。")};
        engine.check(first, "txt", "document", observer);
        QVERIFY(misses > 0);
        hits = misses = 0;
        const auto warm = engine.check(first, "txt", "document", observer);
        QVERIFY(hits > 0); QCOMPARE(misses, 0);
        auto changed = first; changed[1].textUtf8 = "事情已经发生。";
        hits = misses = 0;
        const auto cached = engine.check(changed, "txt", "document", observer);
        const auto full = engine.check(changed, "txt");
        QVERIFY(hits > 0); QVERIFY(misses > 0);
        QCOMPARE(cached.size(), full.size());
        for (size_t i = 0; i < full.size(); ++i) {
            QCOMPARE(cached[i].id, full[i].id); QCOMPARE(cached[i].suggestion, full[i].suggestion);
        }
        observer.cacheNamespace = "resources-v2"; hits = 0;
        engine.check(changed, "txt", "document", observer);
        QCOMPARE(hits, 0); QVERIFY(cache.costKiB() <= 64);
    }
    void rulePackLoadsBuiltIn() {
        const auto pack = loadRulePack(builtInRulesJson());
        // v1.5.0 内置规则包共 19 条（R01–R19）
        QCOMPARE(pack.rules.size(), static_cast<size_t>(19));
        QCOMPARE(pack.warnings.size(), static_cast<size_t>(0));
        int safeCount = 0;
        for (const auto& r : pack.rules) {
            const bool expectSafe = (r.ruleId == "PUNCT.DUPLICATE" ||
                                     r.ruleId == "WORD.REPEATED" ||
                                     r.ruleId == "FORMAT.SPACE_WIDTH" ||
                                     r.ruleId == "TERM.PROPER_NAME" ||
                                     r.ruleId == "SPELL.CHINESE" ||
                                     r.ruleId == "DOCNO.FORMAT" ||
                                     r.ruleId == "NUM.RANGE_PERCENT" ||
                                     r.ruleId == "PUNCT.STANDARD" ||
                                     r.ruleId == "OFFICIAL.WORDING" ||
                                     r.ruleId == "UNIT.SYMBOL_NORM");
            QCOMPARE(r.autofixSafe, expectSafe);
            if (r.autofixSafe) ++safeCount;
            QCOMPARE(r.enabled, true);
            QCOMPARE(QString::fromStdString(r.sourceType).isEmpty(), false);
        }
        QCOMPARE(safeCount, 10);
    }
    void rulePackSkipsInvalid() {
        const std::string json =
            R"({"package":"t","package_version":"0.1","rules":[)"
            R"({"rule_id":"PUNCT.DUPLICATE","version":"1.0.0",)"
            R"("category":"punctuation","severity":"error",)"
            R"("detector":"duplicate-punct"},)"
            R"({"rule_id":"BAD.NO.SEVERITY","category":"x",)"
            R"("detector":"duplicate-punct","version":"1.0.0"},)"
            R"({"rule_id":"BAD.SEV","version":"1.0.0","category":"x",)"
            R"("severity":"critical","detector":"duplicate-punct"},)"
            R"({"category":"x","severity":"error",)"
            R"("detector":"duplicate-punct","version":"1.0.0"}]})";
        const auto pack = loadRulePack(json);
        QCOMPARE(pack.rules.size(), static_cast<size_t>(1));
        QCOMPARE(QString::fromStdString(pack.rules[0].ruleId).toStdString(),
                 std::string("PUNCT.DUPLICATE"));
        QVERIFY(!pack.warnings.empty());
    }
    void rulePackToleratesGarbage() {
        const auto pack1 = loadRulePack("这不是 JSON");
        QCOMPARE(pack1.rules.size(), static_cast<size_t>(0));
        QVERIFY(!pack1.warnings.empty());
        const auto pack2 = loadRulePack(R"({"package":"t","rules":"nope"})");
        QCOMPARE(pack2.rules.size(), static_cast<size_t>(0));
    }

    // ---------- 引擎 ----------
    void engineScopeFilter() {
        const std::string json =
            R"({"package":"t","package_version":"0.1","rules":[)"
            R"({"rule_id":"PUNCT.DUPLICATE","version":"1.0.0",)"
            R"("category":"punctuation","severity":"error",)"
            R"("detector":"duplicate-punct","scope":["title"]}]})";
        const auto pack = loadRulePack(json);
        RuleEngine engine;
        for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
        engine.loadRules(pack);
        // 正文块中的“，，”：scope=title → 不应报
        const auto body = engine.check({makeBlock("para-1", "研究，，决定")}, "docx");
        QCOMPARE(body.size(), static_cast<size_t>(0));
        // 标题块：应报
        const auto title =
            engine.check({makeBlock("t", "研究，，决定", "title")}, "docx");
        QCOMPARE(title.size(), static_cast<size_t>(1));
    }
    void engineDedupSort() {
        Issue a, b;
        a.sourceId = "X"; b.sourceId = "X";
        a.anchor.blockId = "p1"; b.anchor.blockId = "p1";
        a.anchor.span = {3, 5}; b.anchor.span = {3, 5};
        a.original = "同"; b.original = "同";
        a.severity = "warning"; b.severity = "error";
        a.explanation = "x"; b.explanation = "y";
        const auto out = IssueAggregator::aggregate({a, b});
        QCOMPARE(out.size(), static_cast<size_t>(1));
        QCOMPARE(out[0].severity, std::string("error"));
    }
    void engineStampsRuleMetadata() {
        const auto issues =
            runRule({makeBlock("para-1", "研究，，决定")}, "PUNCT.DUPLICATE");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        const Issue& is = issues[0];
        QCOMPARE(is.sourceKind, std::string("rule"));
        QCOMPARE(is.sourceId, std::string("PUNCT.DUPLICATE"));
        QVERIFY(!is.sourceVersion.empty());
        QVERIFY(!is.evidence.empty());
        QCOMPARE(is.category, std::string("punctuation"));
        // PUNCT.DUPLICATE 是规则包中唯一 autofix_safe=true 的规则 → issue 应可回写
        QCOMPARE(is.safeToOfferApply, true);
        QCOMPARE(is.anchor.blockId, std::string("para-1"));
    }

    // ---------- R01 连续异常标点 ----------
    void r01Positives() {
        QCOMPARE(runRule({makeBlock("b", "研究，，决定")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(1));
        QCOMPARE(runRule({makeBlock("b", "结束。。了")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(1));
        QCOMPARE(runRule({makeBlock("b", "好！！")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(1));
        // 三连只报一处
        QCOMPARE(runRule({makeBlock("b", "！！！")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(1));
    }
    void r01HardNegatives() {
        // 省略号“……”合法
        QCOMPARE(runRule({makeBlock("b", "他说：“……”")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(0));
        // 相邻直引号（成对开闭）
        QCOMPARE(runRule({makeBlock("b", "说\"\"\"完")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(0));
        // 不同标点连续
        QCOMPARE(runRule({makeBlock("b", "一，。二")}, "PUNCT.DUPLICATE").size(),
                 static_cast<size_t>(0));
    }
    void r01QuotedText() {
        // 引用语内部的重复标点仍应报
        const auto issues =
            runRule({makeBlock("b", "他说“研究，，决定。”")}, "PUNCT.DUPLICATE");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("，，"));
    }

    // ---------- R02 成对符号 ----------
    void r02Positives() {
        const auto i1 = runRule({makeBlock("b", "（重要】文件")}, "PUNCT.PAIRED");
        QCOMPARE(i1.size(), static_cast<size_t>(1));
        QCOMPARE(i1[0].severity, std::string("error"));
        const auto i2 = runRule({makeBlock("b", "见附件【清单")}, "PUNCT.PAIRED");
        QCOMPARE(i2.size(), static_cast<size_t>(1));
        // 块中未配对右引号（非段首）
        const auto i3 = runRule({makeBlock("b", "文件”内容")}, "PUNCT.PAIRED");
        QCOMPARE(i3.size(), static_cast<size_t>(1));
    }
    void r02HardNegatives() {
        // 书名号嵌套〈〉
        QCOMPARE(runRule({makeBlock("b", "《〈标点符号用法〉规定》")}, "PUNCT.PAIRED")
                     .size(),
                 static_cast<size_t>(0));
        // 正常引号
        QCOMPARE(runRule({makeBlock("b", "他说：“你好。”")}, "PUNCT.PAIRED").size(),
                 static_cast<size_t>(0));
        // 跨段引用：段尾左引号（suggestion 级别不视为 error）、段首右引号
        const auto issues =
            runRule({makeBlock("p1", "他说：“继续说"),
                     makeBlock("p2", "…接着说”结束")},
                    "PUNCT.PAIRED");
        for (const auto& is : issues)
            QVERIFY(is.severity != "error");
    }
    void r02QuotedText() {
        // 引用语内部括号错配仍应报
        const auto issues =
            runRule({makeBlock("b", "他说“（文件]。”")}, "PUNCT.PAIRED");
        bool foundMismatch = false;
        for (const auto& is : issues)
            if (is.severity == "error") foundMismatch = true;
        QVERIFY(foundMismatch);
    }

    // ---------- R03 重复字词 ----------
    void r03Positives() {
        QCOMPARE(runRule({makeBlock("b", "进行进行研究")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(1));
        QCOMPARE(runRule({makeBlock("b", "这的的结果")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(1));
        QCOMPARE(runRule({makeBlock("b", "把把文件")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(1));
    }
    void r03HardNegatives() {
        QCOMPARE(runRule({makeBlock("b", "天天向上")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(0));
        QCOMPARE(runRule({makeBlock("b", "人人平等")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(0));
        QCOMPARE(runRule({makeBlock("b", "等等再说")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(0));
        // VV 动词重叠合法
        QCOMPARE(runRule({makeBlock("b", "先研究研究再说")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(0));
        QCOMPARE(runRule({makeBlock("b", "妈妈说得对")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(0));
        QCOMPARE(runRule({makeBlock("b", "进一步推进推进这项工作")}, "WORD.REPEATED").size(),
                 static_cast<size_t>(0));
    }
    void r03QuotedText() {
        const auto issues =
            runRule({makeBlock("b", "他说“进行进行”")}, "WORD.REPEATED");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("进行进行"));
    }

    // ---------- R04 空白与全半角 ----------
    void r04Positives() {
        // 标题首空格（warning）
        const auto it1 =
            runRule({makeBlock("t", " 标题文字", "title")}, "FORMAT.SPACE_WIDTH");
        QCOMPARE(it1.size(), static_cast<size_t>(1));
        QCOMPARE(it1[0].severity, std::string("warning"));
        // 汉字间半角空格
        const auto it2 =
            runRule({makeBlock("b", "研究 决定")}, "FORMAT.SPACE_WIDTH");
        QVERIFY(it2.size() >= 1);
        // 汉字间半角逗号
        const auto it3 =
            runRule({makeBlock("b", "你好,世界")}, "FORMAT.SPACE_WIDTH");
        bool found = false;
        for (const auto& is : it3)
            if (is.original == ",") found = true;
        QVERIFY(found);
    }
    void r04HardNegatives() {
        // 文号
        QCOMPARE(
            runRule({makeBlock("b", "国发〔2026〕1号")}, "FORMAT.SPACE_WIDTH").size(),
            static_cast<size_t>(0));
        // 英文/数字/百分号相邻
        QCOMPARE(
            runRule({makeBlock("b", "Alpha-2 βγδ 42%")}, "FORMAT.SPACE_WIDTH").size(),
            static_cast<size_t>(0));
        QCOMPARE(
            runRule({makeBlock("b", "Windows 11 系统")}, "FORMAT.SPACE_WIDTH").size(),
            static_cast<size_t>(0));
    }
    void r04QuotedText() {
        // 英文名内部空格不报；引号后空格（引号非汉字）不报
        QCOMPARE(
            runRule({makeBlock("b", "“Open Office 套件” 名称")}, "FORMAT.SPACE_WIDTH")
                .size(),
            static_cast<size_t>(0));
    }

    // ---------- R05 日期表达 ----------
    void r05Positives() {
        QCOMPARE(runRule({makeBlock("b", "2026年2月30日")}, "DATE.EXPRESSION").size(),
                 static_cast<size_t>(1));
        QCOMPARE(runRule({makeBlock("b", "2026年4月31日")}, "DATE.EXPRESSION").size(),
                 static_cast<size_t>(1));
        QCOMPARE(runRule({makeBlock("b", "2026年13月1日")}, "DATE.EXPRESSION").size(),
                 static_cast<size_t>(1));
    }
    void r05HardNegatives() {
        // 闰年
        QCOMPARE(runRule({makeBlock("b", "2024年2月29日")}, "DATE.EXPRESSION").size(),
                 static_cast<size_t>(0));
        QCOMPARE(runRule({makeBlock("b", "2026年2月28日")}, "DATE.EXPRESSION").size(),
                 static_cast<size_t>(0));
        // 不同年度是不同日期，绝不硬判
        QCOMPARE(
            runRule({makeBlock("p1", "2025年1月1日发布"),
                     makeBlock("p2", "2026年1月1日实施")},
                    "DATE.EXPRESSION")
                .size(),
            static_cast<size_t>(0));
    }
    void r05CrossFormWarning() {
        // 同一日期不同写法（跨段）→ 后续出现处 warning
        const auto issues =
            runRule({makeBlock("p1", "自2026年1月1日起"),
                     makeBlock("p2", "截至2026.1.1止")},
                    "DATE.EXPRESSION");
        bool found = false;
        for (const auto& is : issues)
            if (is.severity == "warning" && is.anchor.blockId == "p2") found = true;
        QVERIFY(found);
    }
    void r05QuotedText() {
        // 引用语中的无效日期同样提示
        const auto issues =
            runRule({makeBlock("b", "原文称“2026年2月30日”")}, "DATE.EXPRESSION");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
    }

    // ---------- R06 标题编号 ----------
    void r06Positives() {
        const auto i1 = runRule(
            {makeBlock("p1", "一、总体要求"), makeBlock("p2", "三、重点任务")},
            "HEAD.NUMBERING");
        QCOMPARE(i1.size(), static_cast<size_t>(1));
        QCOMPARE(i1[0].anchor.blockId, std::string("p2"));
        QCOMPARE(i1[0].suggestion, std::string("二、"));
        const auto i2 = runRule({makeBlock("p1", "（一）内容"),
                                 makeBlock("p2", "（三）内容")},
                                "HEAD.NUMBERING");
        QCOMPARE(i2.size(), static_cast<size_t>(1));
        const auto i3 = runRule({makeBlock("p1", "一、甲"),
                                 makeBlock("p2", "一、乙")},
                                "HEAD.NUMBERING");
        QCOMPARE(i3.size(), static_cast<size_t>(1));
        const auto i4 = runRule(
            {makeBlock("p1", "第一章 总则"), makeBlock("p2", "第三章 实施")},
            "HEAD.NUMBERING");
        QCOMPARE(i4.size(), static_cast<size_t>(1));
        QCOMPARE(i4[0].anchor.blockId, std::string("p2"));
        QCOMPARE(i4[0].suggestion, std::string("第二章"));
    }
    void r06HardNegatives() {
        // 正常层级 + 重置
        QCOMPARE(
            runRule({makeBlock("p1", "第一章 总则"), makeBlock("p2", "第二章 细则"),
                     makeBlock("p3", "一、甲"), makeBlock("p4", "二、乙"),
                     makeBlock("p5", "（一）丙"), makeBlock("p6", "（二）丁"),
                     makeBlock("p7", "二、戊"), makeBlock("p8", "（一）己")},
                    "HEAD.NUMBERING")
                .size(),
            static_cast<size_t>(0));
        // 正文“一是…二是…”不是标题
        QCOMPARE(runRule({makeBlock("p1", "一是坚持党的领导，二是落实责任")},
                         "HEAD.NUMBERING")
                     .size(),
                 static_cast<size_t>(0));
        // 日期数字开头不是标题
        QCOMPARE(runRule({makeBlock("p1", "2026年1月1日发布")}, "HEAD.NUMBERING")
                     .size(),
                 static_cast<size_t>(0));
    }
    void r06QuotedText() {
        // 引号内的“一、”不在块首 → 不是标题
        QCOMPARE(
            runRule({makeBlock("p1", "根据“一、总体要求”部分")}, "HEAD.NUMBERING")
                .size(),
            static_cast<size_t>(0));
    }

    // ---------- 规则包 JSON 字段完整性 ----------
    void rulePackJsonFields() {
        // 通过 QJson 校验内置 JSON 含 P2.1 要求字段
        QJsonObject root =
            QJsonDocument::fromJson(builtInRulesJson()).object();
        QVERIFY(root.contains("package_version"));
        const auto rules = root["rules"].toArray();
        QCOMPARE(rules.size(), 19);
        static const char* kRequired[] = {"rule_id", "version", "category",
                                          "severity", "document_types", "scope",
                                          "detector", "source_type", "enabled"};
        for (const auto& v : rules) {
            const QJsonObject r = v.toObject();
            for (const char* k : kRequired) QVERIFY2(r.contains(k), k);
        }
    }

    // ---------- T3：专名词典（R09） ----------
    void termDictLoadsBuiltIn() {
        const auto dict = TermDictionary::load(builtInTerminologyJson());
        QVERIFY(!dict.empty());
        QCOMPARE(dict.version(), std::string("1.1.0"));
        QCOMPARE(dict.warnings().size(), static_cast<size_t>(0));
        QCOMPARE(dict.entryCount(), static_cast<size_t>(25));
    }
    void termDictLoadsRealFile() {
        const QString p =
            QString::fromUtf8(PROOF_TEST_SOURCE_DIR) +
            "/resources/dictionaries/terminology.json";
        QFile f(p);
        QVERIFY2(f.open(QIODevice::ReadOnly), "terminology.json 应存在");
        const auto dict = TermDictionary::load(f.readAll().toStdString());
        QVERIFY(!dict.empty());
        QCOMPARE(dict.entryCount(), static_cast<size_t>(25));
    }
    void termDictMatchSpans() {
        const auto dict = TermDictionary::load(builtInTerminologyJson());
        // “原工商总局发布”：工商总局 位于 cp [1,5)
        auto m = dict.match("原工商总局发布");
        QCOMPARE(m.size(), static_cast<size_t>(1));
        QCOMPARE(m[0].startCp, 1u);
        QCOMPARE(m[0].endCp, 5u);
        // “人民银行”命中简称变体
        auto m2 = dict.match("中国人民银行与人民银行");
        QCOMPARE(m2.size(), static_cast<size_t>(2));
        // 未命中文本
        QVERIFY(dict.match("今天天气不错").empty());
    }
    void termDictToleratesBadJson() {
        const auto dict = TermDictionary::load("这不是 JSON");
        QVERIFY(dict.empty());
        QVERIFY(!dict.warnings().empty());
    }
    void r09HistoricalWarning() {
        const auto dict = TermDictionary::load(builtInTerminologyJson());
        const auto out = runTerm({makeBlock("p1", "原工商总局于1998年成立")}, dict);
        QCOMPARE(out.size(), static_cast<size_t>(1));
        QCOMPARE(out[0].original, std::string("工商总局"));
        QCOMPARE(out[0].suggestion, std::string("国家市场监督管理总局"));
        QCOMPARE(out[0].severity, std::string("warning"));
        QCOMPARE(out[0].anchor.span.startCp, 1u);
        QCOMPARE(out[0].anchor.span.endCp, 5u);
    }
    void r09AbbreviationWarning() {
        const auto dict = TermDictionary::load(builtInTerminologyJson());
        const auto out = runTerm({makeBlock("p1", "人民银行今日发布公告")}, dict);
        QCOMPARE(out.size(), static_cast<size_t>(1));
        QCOMPARE(out[0].original, std::string("人民银行"));
        QCOMPARE(out[0].suggestion, std::string("中国人民银行"));
    }
    void r09CanonicalAndProtectedClean() {
        const auto dict = TermDictionary::load(builtInTerminologyJson());
        // 现行规范名称 / 保护词不提示
        QCOMPARE(
            runTerm({makeBlock("p1", "国家市场监督管理总局发布")}, dict).size(),
            static_cast<size_t>(0));
        QCOMPARE(runTerm({makeBlock("p1", "市场监管总局发布")}, dict).size(),
                 static_cast<size_t>(0));
        QCOMPARE(runTerm({makeBlock("p1", "国家能源主管部门应当履行")}, dict).size(),
                 static_cast<size_t>(0));
        // 词典未覆盖文本不提示
        QCOMPARE(runTerm({makeBlock("p1", "今天天气不错")}, dict).size(),
                 static_cast<size_t>(0));
    }

    // ---------- T3：英文拼写（R10） ----------
    void hunspellGracefulWhenMissing() {
        HunspellEngine engine;
        const bool ok =
            engine.load("/nonexistent/en_US.aff", "/nonexistent/en_US.dic");
        Q_UNUSED(ok);
        QVERIFY(!engine.available());
        QVERIFY(!engine.unavailableReason().empty());
        // 缺功能 → 0 问题、不崩溃
        const auto out = runSpell({makeBlock("p1", "This is teh test")}, engine);
        QCOMPARE(out.size(), static_cast<size_t>(0));
    }
    void r10TypoDetected() {
        const QString dir = testHunspellDir();
        if (dir.isEmpty() || !QFileInfo::exists(dir + "/en_US.aff") ||
            !QFileInfo::exists(dir + "/en_US.dic")) {
            QSKIP("本机无 en_US Hunspell 词典，R10 检测类用例跳过（缺功能不伪装通过）");
        }
        HunspellEngine engine;
        QVERIFY(engine.load((dir + "/en_US.aff").toStdString(),
                            (dir + "/en_US.dic").toStdString()));
        const auto out = runSpell({makeBlock("p1", "This is teh quick brown fox")},
                                  engine);
        QCOMPARE(out.size(), static_cast<size_t>(1));
        QCOMPARE(out[0].original, std::string("teh"));
        QCOMPARE(out[0].suggestion, std::string("the"));
        // 中英混排：码点定位（“错误 ” 占 3 个码点），不能按字节偏移
        const auto out2 = runSpell({makeBlock("p1", "错误 teh 拼写")}, engine);
        QCOMPARE(out2.size(), static_cast<size_t>(1));
        QCOMPARE(out2[0].original, std::string("teh"));
        QCOMPARE(out2[0].anchor.span.startCp, 3u);
        QCOMPARE(out2[0].anchor.span.endCp, 6u);
    }
    void r10Protections() {
        const QString dir = testHunspellDir();
        if (dir.isEmpty() || !QFileInfo::exists(dir + "/en_US.aff") ||
            !QFileInfo::exists(dir + "/en_US.dic")) {
            QSKIP("本机无 en_US Hunspell 词典，R10 检测类用例跳过（缺功能不伪装通过）");
        }
        HunspellEngine engine;
        QVERIFY(engine.load((dir + "/en_US.aff").toStdString(),
                            (dir + "/en_US.dic").toStdString()));
        // URL 保护
        QCOMPARE(
            runSpell({makeBlock("p1", "详见 https://example.com/teh 链接")}, engine)
                .size(),
            static_cast<size_t>(0));
        // 路径 token 保护
        QCOMPARE(runSpell({makeBlock("p1", "文件位于 C:\\data\\teh 目录")}, engine)
                     .size(),
                 static_cast<size_t>(0));
        // 相邻数字（混合编号）保护
        QCOMPARE(runSpell({makeBlock("p1", "对照 v2 版本")}, engine).size(),
                 static_cast<size_t>(0));
        // 全大写缩写保护
        QCOMPARE(runSpell({makeBlock("p1", "TEH is a protected acronym")}, engine)
                     .size(),
                 static_cast<size_t>(0));
        // 内置白名单 + 用户词典
        QCOMPARE(
            runSpell({makeBlock("p1", "Use JSON and UTF8 here")}, engine).size(),
            static_cast<size_t>(0));
        QCOMPARE(runSpell({makeBlock("p1", "This is teh quick")}, engine, {"teh"})
                     .size(),
                 static_cast<size_t>(0));
    }

    // ---------- T3：HTML 导出 ----------
    void htmlEscape() {
        QCOMPARE(proofreader::exporter::escapeHtml("<b>&\"'"),
                 std::string("&lt;b&gt;&amp;&quot;&#39;"));
        QCOMPARE(proofreader::exporter::escapeHtml("普通文本"),
                 std::string("普通文本"));
    }
    void htmlReportEscapesAll() {
        Issue bad;
        bad.id = "x#p1#0";
        bad.category = "spell";
        bad.severity = "warning";
        bad.anchor.blockId = "p1";
        bad.anchor.span = Span{0, 3};
        bad.original = "<script>alert(1)</script>";
        bad.suggestion = "&amp; 候选";
        bad.explanation = "含 \"引号\" 与 <尖括号>";
        const std::string html = proofreader::exporter::renderHtmlReport(
            "a<b>.docx", "docx", "rules", {"警告 <x>"}, {bad});
        QVERIFY(!html.empty());
        QVERIFY(!hasSubstr(html, "<script>"));
        QVERIFY(hasSubstr(html, "&lt;script&gt;"));
        QVERIFY(!hasSubstr(html, "<b>.docx"));
        QVERIFY(hasSubstr(html, "&lt;b&gt;.docx"));
        QVERIFY(!hasSubstr(html, "警告 <x>"));
        QVERIFY(hasSubstr(html, "警告 &lt;x&gt;"));
    }

    void termDictMergeAndSerialize() {
        auto base = TermDictionary::load(builtInTerminologyJson());
        const size_t baseCount = base.entryCount();
        TermEntry custom;
        custom.id = "user.1";
        custom.canonical = "某市大数据管理局";
        custom.notes = "测试自定义机构";
        custom.variants.push_back(TermVariant{"市数据局", "abbreviation", "", ""});
        custom.variants.push_back(TermVariant{"市信息中心", "historical", "2010-01", "2023-12"});
        custom.variants.push_back(TermVariant{"大数据主管部门", "protected", "", ""});

        const std::string json = TermDictionary::toJson({custom}, "user-terminology", "1.0.0");
        const auto userDict = TermDictionary::load(json);
        QCOMPARE(userDict.entryCount(), static_cast<size_t>(1));
        QCOMPARE(userDict.warnings().size(), static_cast<size_t>(0));

        base.merge(userDict);
        QCOMPARE(base.entryCount(), baseCount + 1);

        // 验证合并后 AC 自动机生效（命中简称与保护词共 2 处，R09 仅对非保护词报 1 条提示）
        auto m1 = base.match("由市数据局负责落实，市大数据主管部门协同。");
        QCOMPARE(m1.size(), static_cast<size_t>(2));
        QCOMPARE(base.entry(m1[0].entryIndex).canonical, std::string("某市大数据管理局"));
        QCOMPARE(base.variant(m1[0].entryIndex, m1[0].variantIndex).name, std::string("市数据局"));
        QCOMPARE(base.variant(m1[1].entryIndex, m1[1].variantIndex).status, std::string("protected"));
        auto r09 = makeTermDetector(base);
        const auto issues = r09->check(makeBlock("p1", "由市数据局负责落实，市大数据主管部门协同。"), {});
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("市数据局"));
        QCOMPARE(issues[0].suggestion, std::string("某市大数据管理局"));
    }

    void ruleOverridesApplyAndSerialize() {
        auto pack = loadRulePack(builtInRulesJson());
        std::map<std::string, RuleOverride> ovs;
        ovs["PUNCT.DUPLICATE"] = RuleOverride{false, ""};
        ovs["WORD.REPEATED"] = RuleOverride{true, "suggestion"};
        const std::string json = ruleOverridesToJson(ovs);
        std::vector<std::string> warns;
        const auto parsed = loadRuleOverrides(json, warns);
        QCOMPARE(warns.size(), static_cast<size_t>(0));
        QCOMPARE(parsed.size(), static_cast<size_t>(2));
        applyRuleOverrides(pack, parsed);

        RuleEngine engine;
        for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
        engine.loadRules(pack);
        const auto issues = engine.check({makeBlock("p1", "研究，，进行进行工作。")}, "all", "doc");
        for (const auto& iss : issues) {
            QVERIFY(iss.sourceId != "PUNCT.DUPLICATE");
            if (iss.sourceId == "WORD.REPEATED") {
                QCOMPARE(iss.severity, std::string("suggestion"));
            }
        }
    }

    // ---------- R13 中文错别字、漏字与公文语病检查 ----------
    void r13ChineseTypoPositives() {
        // 1) 公文动宾搭配与规范用字
        {
            const auto b = makeBlock("p1", "研究做出决定并统一布署，截止2026年5月报帐。");
            const auto issues = runRule({b}, "SPELL.CHINESE");
            QCOMPARE(issues.size(), static_cast<size_t>(4));
            QCOMPARE(issues[0].original, std::string("做出决定"));
            QCOMPARE(issues[0].suggestion, std::string("作出决定"));
            QCOMPARE(issues[1].original, std::string("布署"));
            QCOMPARE(issues[1].suggestion, std::string("部署"));
            QCOMPARE(issues[2].original, std::string("截止"));
            QCOMPARE(issues[2].suggestion, std::string("截至"));
            QCOMPARE(issues[3].original, std::string("报帐"));
            QCOMPARE(issues[3].suggestion, std::string("报账"));
            for (const auto& is : issues) {
                QCOMPARE(is.safeToOfferApply, true);
                QCOMPARE(unicode::sliceCp(b.textUtf8, is.anchor.span.startCp, is.anchor.span.endCp),
                         is.original);
            }
        }
        // 2) 高频同音/形近错别字与成语
        {
            const auto b = makeBlock("p2", "事情以经发生，应当再接再励、按步就班推进。");
            const auto issues = runRule({b}, "SPELL.CHINESE");
            QCOMPARE(issues.size(), static_cast<size_t>(3));
            QCOMPARE(issues[0].original, std::string("以经"));
            QCOMPARE(issues[0].suggestion, std::string("已经"));
            QCOMPARE(issues[1].original, std::string("再接再励"));
            QCOMPARE(issues[1].suggestion, std::string("再接再厉"));
            QCOMPARE(issues[2].original, std::string("按步就班"));
            QCOMPARE(issues[2].suggestion, std::string("按部就班"));
        }
        // 3) 公文核心词组中字脱落与句末尾字漏字
        {
            const auto b = makeBlock("p3", "中华人民国始终坚持以人民中心，认真贯彻落，维护人民群的利益。");
            const auto issues = runRule({b}, "SPELL.CHINESE");
            QCOMPARE(issues.size(), static_cast<size_t>(4));
            QCOMPARE(issues[0].original, std::string("中华人民国"));
            QCOMPARE(issues[0].suggestion, std::string("中华人民共和国"));
            QCOMPARE(issues[1].original, std::string("以人民中心"));
            QCOMPARE(issues[1].suggestion, std::string("以人民为中心"));
            QCOMPARE(issues[2].original, std::string("贯彻落"));
            QCOMPARE(issues[2].suggestion, std::string("贯彻落实"));
            QCOMPARE(issues[3].original, std::string("人民群"));
            QCOMPARE(issues[3].suggestion, std::string("人民群众"));
        }
        // 4) 语义赘余、双重否定失当与数词量词误用
        {
            const auto b = makeBlock("p4", "目前的当务之急是防止不再发生事故，大约50人左右分二个小组排查。");
            const auto issues = runRule({b}, "SPELL.CHINESE");
            QCOMPARE(issues.size(), static_cast<size_t>(4));
            QCOMPARE(issues[0].original, std::string("目前的当务之急"));
            QCOMPARE(issues[0].suggestion, std::string("当务之急"));
            QCOMPARE(issues[1].original, std::string("防止不再发生"));
            QCOMPARE(issues[1].suggestion, std::string("防止再次发生"));
            QCOMPARE(issues[2].original, std::string("大约50人左右"));
            QCOMPARE(issues[2].suggestion, std::string("大约50人"));
            QCOMPARE(issues[3].original, std::string("二个"));
            QCOMPARE(issues[3].suggestion, std::string("两个"));
        }
    }

    void r13ChineseTypoHardNegatives() {
        // 规范公文与边界混淆项均不应误报
        QCOMPARE(runRule({makeBlock("n1",
            "中华人民共和国始终坚持以人民为中心，认真贯彻落实部署，切实维护人民群众和人民群体的合法权利。")},
            "SPELL.CHINESE").size(), static_cast<size_t>(0));
        // 右边界守卫：高度重要、高度重合、贯彻落地、实事求是、坚定不移、报名截止、截止到年底均合法
        QCOMPARE(runRule({makeBlock("n2",
            "高度重要、高度重合、贯彻落地的工作已经完成，坚持实事求是、坚定不移，报名工作今日截止，截止到年底前结账。")},
            "SPELL.CHINESE").size(), static_cast<size_t>(0));
        // 数词前缀守卫：第二个、十二个、二十二名、一、二个、大约50人均合法
        QCOMPARE(runRule({makeBlock("n3",
            "第二个阶段共有十二个部门、二十二名干部参加，一、二个细节再核对，大约50人参加。")},
            "SPELL.CHINESE").size(), static_cast<size_t>(0));
    }

    // ---------- R14–R18 精悍公文校审规则测试 ----------
    void compactRulesR14ToR18PositivesAndNegatives() {
        // R14 发文字号六角括号、去前导零与多余“第”字
        {
            const auto pos = runRule({makeBlock("p1", "见国办发[2026]03号与京政发（2026）第12号文件。")}, "DOCNO.FORMAT");
            QCOMPARE(pos.size(), static_cast<size_t>(2));
            QCOMPARE(pos[0].suggestion, std::string("国办发〔2026〕3号"));
            QCOMPARE(pos[1].suggestion, std::string("京政发〔2026〕12号"));
            QCOMPARE(pos[0].safeToOfferApply, true);
            QCOMPARE(runRule({makeBlock("n1", "国办发〔2026〕3号与京政发〔2026〕12号")}, "DOCNO.FORMAT").size(),
                     static_cast<size_t>(0));
        }
        // R15 百分数区间补齐 %、概数去顿号、减少N倍语病提示
        {
            const auto pos = runRule({makeBlock("p2", "增长10~20%，历时三、四天，能耗减少了2倍。")}, "NUM.RANGE_PERCENT");
            QCOMPARE(pos.size(), static_cast<size_t>(3));
            QCOMPARE(pos[0].original, std::string("10~20%"));
            QCOMPARE(pos[0].suggestion, std::string("10%～20%"));
            QCOMPARE(pos[0].safeToOfferApply, true);
            QCOMPARE(pos[1].original, std::string("三、四"));
            QCOMPARE(pos[1].suggestion, std::string("三四"));
            QCOMPARE(pos[1].safeToOfferApply, true);
            QCOMPARE(pos[2].original, std::string("减少了2倍"));
            QCOMPARE(pos[2].fixKind, FixKind::ReviewOnly);
            QCOMPARE(pos[2].safeToOfferApply, false);
            QCOMPARE(runRule({makeBlock("n2", "增长10%～20%，第一、二阶段历时三四天，能耗减少50%。")}, "NUM.RANGE_PERCENT").size(),
                     static_cast<size_t>(0));
        }
        // R16 标点进阶规范（省略号/破折号/顿号连词/冲突点号）
        {
            const auto pos = runRule({makeBlock("p3", "政治、经济、以及文化...研究--决定（见附件。）。")}, "PUNCT.STANDARD");
            QCOMPARE(pos.size(), static_cast<size_t>(4));
            QCOMPARE(pos[0].suggestion, std::string("以及"));
            QCOMPARE(pos[1].suggestion, std::string("……"));
            QCOMPARE(pos[2].suggestion, std::string("——"));
            QCOMPARE(pos[3].suggestion, std::string("）。"));
            QCOMPARE(runRule({makeBlock("n3", "政治、经济以及文化……研究——决定（见附件）。")}, "PUNCT.STANDARD").size(),
                     static_cast<size_t>(0));
        }
        // R17 公文规范用语与句式杂糅
        {
            const auto pos = runRule({makeBlock("p4", "建设法制政府，请新生按时报道，参会人数超过500人以上。")}, "OFFICIAL.WORDING");
            QCOMPARE(pos.size(), static_cast<size_t>(3));
            QCOMPARE(pos[0].suggestion, std::string("法治政府"));
            QCOMPARE(pos[1].suggestion, std::string("按时报到"));
            QCOMPARE(pos[2].suggestion, std::string("超过500人"));
            QCOMPARE(runRule({makeBlock("n4", "建设法治政府，请新生按时报到，参会人数超过500人。")}, "OFFICIAL.WORDING").size(),
                     static_cast<size_t>(0));
        }
        // R18 法定计量单位与常见缩写大小写规范
        {
            const auto pos = runRule({makeBlock("p5", "全长20KM，功率50KW，耗电100kwh，推进5g网络与ipv6部署，gdp稳步增长。")}, "UNIT.SYMBOL_NORM");
            QCOMPARE(pos.size(), static_cast<size_t>(6));
            QCOMPARE(pos[0].suggestion, std::string("km"));
            QCOMPARE(pos[1].suggestion, std::string("kW"));
            QCOMPARE(pos[2].suggestion, std::string("kWh"));
            QCOMPARE(pos[3].suggestion, std::string("5G"));
            QCOMPARE(pos[4].suggestion, std::string("IPv6"));
            QCOMPARE(pos[5].suggestion, std::string("GDP"));
            QCOMPARE(runRule({makeBlock("n5", "全长20km，功率50kW，耗电100kWh，推进5G网络与IPv6部署，GDP稳步增长。")}, "UNIT.SYMBOL_NORM").size(),
                     static_cast<size_t>(0));
        }
    }

    // ---------- 商业化门禁：任何自动替换建议绝不混入提示说明词 ----------
    void noAdvisoryTextInAutoReplacements() {
        const std::vector<TextBlock> doc = {
            makeBlock("t", " 关于加强安全生产工作的通知 ", "title"),
            makeBlock("p1", "国办发[2026]03号（重要】文件）研究 决定，，2026年13月1日详见附件2。"),
            makeBlock("p2", "华东师范大学与华东师范大学出版社对成本减少了2倍“未闭合引号"),
        };
        RuleEngine engine;
        for (auto& d : makeBuiltInDetectors()) engine.registerDetector(std::move(d));
        engine.registerDetector(makeTermDetector(TermDictionary::load(builtInTerminologyJson())));
        engine.loadRules(loadRulePack(builtInRulesJson()));
        const auto issues = engine.check(doc, "docx");
        QVERIFY(issues.size() >= 8);

        for (const auto& is : issues) {
            if (is.fixKind == FixKind::ReviewOnly) {
                QVERIFY2(is.suggestion.empty(), is.sourceId.c_str());
                QCOMPARE(is.safeToOfferApply, false);
            } else if (is.fixKind == FixKind::Delete) {
                QVERIFY2(is.suggestion.empty(), is.sourceId.c_str());
            } else {
                QVERIFY2(!is.suggestion.empty(), is.sourceId.c_str());
                QVERIFY(!hasSubstr(is.suggestion, "改为"));
                QVERIFY(!hasSubstr(is.suggestion, "建议"));
                QVERIFY(!hasSubstr(is.suggestion, "请补充"));
                QVERIFY(!hasSubstr(is.suggestion, "请核实"));
                QVERIFY(!hasSubstr(is.suggestion, "删除"));
                QVERIFY(!hasSubstr(is.suggestion, "核对"));
            }
        }
    }
};

QTEST_MAIN(TestRules)
#include "test_rules.moc"
