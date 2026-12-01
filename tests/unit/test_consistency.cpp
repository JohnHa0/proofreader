// 一致性引擎单元测试（T4/P2.4）：R07 附件引用、R08 公文结构、R11 数字与单位、
// R12 名称一致性，以及公共抽取（日期/UTF-16 映射）。
// 门禁：文档级一致性冲突默认不自动修改（safeToOfferApply 必须为 false）。
#include <QtTest/QtTest>
#include <set>
#include <string>
#include "consistency/consistency.h"
#include "rules/detectors.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"

using namespace proofreader;
using namespace proofreader::rules;
using namespace proofreader::consistency;

namespace {
TextBlock makeBlock(const std::string& id, const std::string& text,
                    const std::string& role = "body") {
    TextBlock b;
    b.id = id;
    b.textUtf8 = text;
    b.role = role;
    return b;
}

std::vector<Issue> runConsistency(const std::vector<TextBlock>& blocks,
                                  const std::string& sourceId) {
    const auto pack = loadRulePack(builtInRulesJson());
    RuleEngine engine;
    for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
    engine.loadRules(pack);
    std::vector<Issue> out;
    for (auto is : engine.check(blocks, "docx"))
        if (is.sourceId == sourceId) out.push_back(std::move(is));
    return out;
}
}  // namespace

class TestConsistency : public QObject {
    Q_OBJECT
private slots:
    // ---------- R07 附件引用 ----------
    void r07RefWithoutList() {
        const auto issues = runConsistency(
            {makeBlock("b1", "现将有关事项通知如下。具体办法详见附件1。")},
            "ATTACH.REFERENCE");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("附件1"));
        QCOMPARE(issues[0].severity, std::string("warning"));
        QCOMPARE(issues[0].safeToOfferApply, false);  // 门禁：不自动修改
        QCOMPARE(issues[0].anchor.span.startCp, static_cast<uint32_t>(17));
        QCOMPARE(issues[0].anchor.span.endCp, static_cast<uint32_t>(20));
    }
    void r07RefWithList() {
        const auto issues = runConsistency(
            {makeBlock("b1", "现将相关事项通知如下。"),
             makeBlock("b2", "附件：1.《管理办法》；2.《实施细则》")},
            "ATTACH.REFERENCE");
        QCOMPARE(issues.size(), static_cast<size_t>(0));
    }
    void r07RefExceedsList() {
        const auto issues = runConsistency(
            {makeBlock("b1", "请参照附件一和附件二执行。"),
             makeBlock("b2", "附件：1.《办法》")},
            "ATTACH.REFERENCE");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("附件二"));
        QVERIFY(issues[0].explanation.find("仅 1 项") != std::string::npos);
    }
    void r07BareRefWithoutList() {
        const auto issues = runConsistency(
            {makeBlock("b1", "现将附件印发给你们，请遵照执行。")},
            "ATTACH.REFERENCE");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("附件"));
        QVERIFY(issues[0].explanation.find("未找到附件条目") != std::string::npos);
    }
    void r07ListWithoutRefs() {
        const auto issues = runConsistency(
            {makeBlock("b1", "现将相关事项通知如下。"),
             makeBlock("b2", "附件：1.《管理办法》")},
            "ATTACH.REFERENCE");
        QCOMPARE(issues.size(), static_cast<size_t>(0));
    }

    // ---------- R08 公文结构要素 ----------
    void r08IncompleteDoc() {
        const auto blocks = {
            makeBlock("t", "关于进一步加强安全生产工作的通知"),
            makeBlock("m", "各市、各县人民政府："),
            makeBlock("b1", "请认真执行相关要求。"),
        };
        const auto issues = runConsistency(blocks, "STRUCT.OFFICIAL");
        // 缺 文号/落款/成文日期，主送机关存在。
        // 多个缺失要素在标题锚点合并为一条 issue（避免 sourceId+span+original
        // 相同被 IssueAggregator 去重折叠），故期望 1 条。
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        for (const auto& is : issues) {
            QCOMPARE(is.category, std::string("structure"));
            QCOMPARE(is.severity, std::string("warning"));
            QCOMPARE(is.safeToOfferApply, false);
            QCOMPARE(is.anchor.blockId, std::string("t"));  // 仅标题锚点块上报
        }
        std::string all;
        for (const auto& is : issues) all += is.explanation;
        QVERIFY(all.find("文号") != std::string::npos);
        QVERIFY(all.find("落款") != std::string::npos);
        QVERIFY(all.find("成文日期") != std::string::npos);
        QVERIFY(all.find("主送机关") == std::string::npos);
    }
    void r08CompleteDoc() {
        const auto blocks = {
            makeBlock("t", "关于进一步加强安全生产工作的通知"),
            makeBlock("wh", "国办发〔2026〕12号"),
            makeBlock("m", "各市、各县人民政府："),
            makeBlock("b1", "请认真执行相关要求。"),
            makeBlock("sg", "省人民政府"),
            makeBlock("dt", "2026年1月2日"),
        };
        const auto issues = runConsistency(blocks, "STRUCT.OFFICIAL");
        QCOMPARE(issues.size(), static_cast<size_t>(0));
    }
    void r08NonFourDocTypes() {
        const auto blocks = {
            makeBlock("t", "会议纪要"),
            makeBlock("b1", "会议讨论了相关事项。"),
        };
        const auto issues = runConsistency(blocks, "STRUCT.OFFICIAL");
        QCOMPARE(issues.size(), static_cast<size_t>(0));
    }

    // ---------- R11 数字与单位一致性 ----------
    void r11DecimalNormalizedAndEveryConflict() {
        const auto blocks = {makeBlock("a", "2026年，国家电网公司营业收入为1.5万元。"),
            makeBlock("b", "2026年，国家电网公司营业收入为15000元。"),
            makeBlock("c", "2026年，国家电网公司营业收入为2.5 万元。"),
            makeBlock("d", "2026年，国家电网公司营业收入为3万元。")};
        const auto issues = runConsistency(blocks, "NUMERIC.UNIT_CONSISTENCY");
        QCOMPARE(issues.size(), size_t(2));
        QCOMPARE(issues[0].original, std::string("2.5 万元"));
        QCOMPARE(issues[1].original, std::string("3万元"));
        const auto facts = extractNumericFacts(blocks);
        QCOMPARE(facts[0].value, 15000.0);
        QCOMPARE(facts[0].dimension, std::string("元"));
    }
    void r11SameKeyDifferentValue() {
        const auto blocks = {makeBlock(
            "b1", "2026年1月，国家电网公司营业收入为10万元。"
                  "2026年1月，国家电网公司营业收入为20万元。")};
        const auto issues =
            runConsistency(blocks, "NUMERIC.UNIT_CONSISTENCY");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].original, std::string("20万元"));
        QCOMPARE(issues[0].severity, std::string("warning"));
        QVERIFY(issues[0].explanation.find("10万元") != std::string::npos);
        QVERIFY(issues[0].explanation.find("20万元") != std::string::npos);
    }
    void r11UnitScaleNormalized() {
        const auto blocks = {makeBlock(
            "b1", "2026年1月，国家电网公司营业收入为10万元。"
                  "2026年1月，国家电网公司营业收入为100000元。")};
        QCOMPARE(runConsistency(blocks, "NUMERIC.UNIT_CONSISTENCY").size(),
                 static_cast<size_t>(0));
    }
    void r11DifferentSubject() {
        const auto blocks = {makeBlock(
            "b1", "2026年1月，国家电网公司营业收入为10万元。"
                  "2026年1月，南方电网公司营业收入为20万元。")};
        QCOMPARE(runConsistency(blocks, "NUMERIC.UNIT_CONSISTENCY").size(),
                 static_cast<size_t>(0));
    }
    void r11DifferentPeriod() {
        const auto blocks = {makeBlock(
            "b1", "2025年1月，国家电网公司营业收入为10万元。"
                  "2026年1月，国家电网公司营业收入为20万元。")};
        QCOMPARE(runConsistency(blocks, "NUMERIC.UNIT_CONSISTENCY").size(),
                 static_cast<size_t>(0));
    }

    // ---------- R12 名称使用一致性 ----------
    void r12PrefixNames() {
        const auto blocks = {
            makeBlock("b1", "华东师范大学完成招生工作。"),
            makeBlock("b2", "华东师范大学出版社表示将跟进。"),
        };
        const auto issues = runConsistency(blocks, "NAME.CONSISTENCY");
        QCOMPARE(issues.size(), static_cast<size_t>(1));
        QCOMPARE(issues[0].anchor.blockId, std::string("b2"));
        QCOMPARE(issues[0].original, std::string("华东师范大学出版社"));
        QCOMPARE(issues[0].severity, std::string("suggestion"));
        QCOMPARE(issues[0].safeToOfferApply, false);
    }
    void r12SingleForm() {
        const auto blocks = {
            makeBlock("b1", "国家电网公司完成年度检修。"),
            makeBlock("b2", "国家电网公司表示将继续推进。"),
        };
        QCOMPARE(runConsistency(blocks, "NAME.CONSISTENCY").size(),
                 static_cast<size_t>(0));
    }
    void r12UnrelatedNames() {
        const auto blocks = {
            makeBlock("b1", "国家工商总局发布通报。"),
            makeBlock("b2", "财政部印发通知。"),
        };
        QCOMPARE(runConsistency(blocks, "NAME.CONSISTENCY").size(),
                 static_cast<size_t>(0));
    }

    // ---------- 门禁：一致性规则一律不自动修改 ----------
    void gateAutofixSafeFalse() {
        const auto blocks = {
            makeBlock("b1", "现将有关事项通知如下。具体办法详见附件1。"),
            makeBlock("b2", "2026年1月，国家电网公司营业收入为10万元。"
                            "2026年1月，国家电网公司营业收入为20万元。"),
            makeBlock("b3", "国家电网有限公司表示将继续推进。"),
        };
        const auto pack = loadRulePack(builtInRulesJson());
        RuleEngine engine;
        for (auto& det : makeBuiltInDetectors()) engine.registerDetector(std::move(det));
        engine.loadRules(pack);
        const auto issues = engine.check(blocks, "docx");
        int n = 0;
        for (const auto& is : issues) {
            if (is.sourceId == "ATTACH.REFERENCE" || is.sourceId == "STRUCT.OFFICIAL" ||
                is.sourceId == "NUMERIC.UNIT_CONSISTENCY" ||
                is.sourceId == "NAME.CONSISTENCY") {
                QCOMPARE(is.safeToOfferApply, false);
                ++n;
            }
        }
        QVERIFY(n >= 3);  // 至少覆盖 R07/R11/R12 三类
    }

    // ---------- 公共抽取 ----------
    void extractDates() {
        const auto doc = {
            makeBlock("b1", "2026年1月2日召开。2026-01-02 生效。"),
            makeBlock("b2", "自2026年3月起执行。2026年3月31日截止。"),
        };
        const auto dates = extractDateMentions(doc);
        std::set<std::string> forms;
        for (const auto& d : dates) {
            forms.insert(d.form);
            if (d.d > 0)
                QVERIFY2(d.y > 0 && d.mo > 0, "完整日期必须含年月");
        }
        QVERIFY(forms.count("2026年1月2日"));
        QVERIFY(forms.count("2026-01-02"));
        QVERIFY(forms.count("2026年3月"));
        QVERIFY(!forms.count("2026年3月31"));  // 完整日期不应再按“年月”重报
    }
    void utf16CpMapWithSurrogates() {
        // U+1D11E 需以 UTF-16 代理对表示。QChar(int) 对 >0xFFFF 会截断成单个
        // 码元，故用高/低代理两个 QChar 显式构造，才能验证代理对处理。
        const QString s =
            QString("A") + QChar(0xD834) + QChar(0xDC1E) + QString("B");
        QCOMPARE(s.size(), 4);
        const auto map = buildUtf16ToCpMap(s);
        QCOMPARE(map.size(), static_cast<size_t>(5));
        QCOMPARE(map[4], static_cast<uint32_t>(3)); // 段末半开区间边界
        QCOMPARE(map[0], static_cast<uint32_t>(0));
        QCOMPARE(map[1], static_cast<uint32_t>(1));
        QCOMPARE(map[2], static_cast<uint32_t>(1));  // 低代理项映射同码元
        QCOMPARE(map[3], static_cast<uint32_t>(2));
    }
};

QTEST_MAIN(TestConsistency)
#include "test_consistency.moc"
