// 规则引擎单元测试（P2）：每条规则 ≥3 正例 + ≥3 困难负例 + 带引用语样例。
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest/QtTest>
#include "rules/detectors.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"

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
}  // namespace

class TestRules : public QObject {
    Q_OBJECT
private slots:
    // ---------- 规则包 ----------
    void rulePackLoadsBuiltIn() {
        const auto pack = loadRulePack(builtInRulesJson());
        QCOMPARE(pack.rules.size(), static_cast<size_t>(6));
        QCOMPARE(pack.warnings.size(), static_cast<size_t>(0));
        for (const auto& r : pack.rules) {
            QCOMPARE(r.autofixSafe, false);
            QCOMPARE(r.enabled, true);
            QCOMPARE(QString::fromStdString(r.sourceType).isEmpty(), false);
        }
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
        a.anchor.blockId = "p2"; b.anchor.blockId = "p1";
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
        QCOMPARE(is.safeToOfferApply, false);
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
        const auto i2 = runRule({makeBlock("p1", "（一）内容"),
                                 makeBlock("p2", "（三）内容")},
                                "HEAD.NUMBERING");
        QCOMPARE(i2.size(), static_cast<size_t>(1));
        const auto i3 = runRule({makeBlock("p1", "一、甲"),
                                 makeBlock("p2", "一、乙")},
                                "HEAD.NUMBERING");
        QCOMPARE(i3.size(), static_cast<size_t>(1));
    }
    void r06HardNegatives() {
        // 正常层级 + 重置
        QCOMPARE(
            runRule({makeBlock("p1", "一、甲"), makeBlock("p2", "二、乙"),
                     makeBlock("p3", "（一）丙"), makeBlock("p4", "（二）丁"),
                     makeBlock("p5", "二、戊"), makeBlock("p6", "（一）己")},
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
        QCOMPARE(rules.size(), 6);
        static const char* kRequired[] = {"rule_id", "version", "category",
                                          "severity", "document_types", "scope",
                                          "detector", "source_type", "enabled"};
        for (const auto& v : rules) {
            const QJsonObject r = v.toObject();
            for (const char* k : kRequired) QVERIFY2(r.contains(k), k);
        }
    }
};

QTEST_MAIN(TestRules)
#include "test_rules.moc"
