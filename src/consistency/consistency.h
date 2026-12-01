#pragma once
// 一致性引擎公共抽取（implement.md §P2.4 / T4）：
// 实体（机构名）提及、日期提及、数字与单位事实的文档内抽取与索引。
// 所有 span 均为块内 Unicode 码点半开区间 [startCp, endCp)。
// 纯离线启发式，不请求网络；结果仅供规则提示，不构成事实判定。
#include "proofreader/api/types.h"
#include <QString>
#include <cstdint>
#include <string>
#include <vector>

namespace proofreader::consistency {

// 将 UTF-16 下标映射为 codepoint 下标，含代理对与段末边界，长度为 text.size()+1
std::vector<uint32_t> buildUtf16ToCpMap(const QString& text);

// 机构名类实体提及（以机构后缀为锚点的启发式，非 NER）
struct OrgMention {
    std::string blockId;
    uint32_t startCp = 0;
    uint32_t endCp = 0;
    std::string name;
};

// 日期提及（中文“X年X月X日”“X年X月”与数字日期）
struct DateMention {
    std::string blockId;
    uint32_t startCp = 0;
    uint32_t endCp = 0;
    int y = -1;
    int mo = -1;
    int d = -1;
    bool hasYear = false;
    std::string form;  // 表面形式
};

// 数字与单位事实（含句内 主体/指标/期间 上下文，供 R11 可比性判断）
struct NumericFact {
    std::string blockId;
    uint32_t startCp = 0;  // 数字+单位 的 span
    uint32_t endCp = 0;
    double value = 0.0;  // 口径归一后的数值
    std::string surface;  // 数字表面形式（含千分位逗号）
    std::string original; // 原数字与单位区间，包含小数/空格
    std::string dimension; // 归一单位维度（元/%/人等）
    std::string unit;  // 单位（亿元/万元/元/% …）
    std::string subject;  // 句内主体（机构名，可为空）
    std::string indicator;  // 指标（数字前汉字串，可为空）
    std::string period;  // 期间（“2026年”/“2026年3月”，可为空）
};

// 全文档抽取；返回顺序即文档顺序（块序，块内 span 序）
std::vector<OrgMention> extractOrgMentions(const std::vector<TextBlock>& doc);
std::vector<DateMention> extractDateMentions(const std::vector<TextBlock>& doc);
std::vector<NumericFact> extractNumericFacts(const std::vector<TextBlock>& doc);

}  // namespace proofreader::consistency
