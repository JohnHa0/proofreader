#ifndef PROOFREADER_RULES_TERMDICTIONARY_H
#define PROOFREADER_RULES_TERMDICTIONARY_H

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace proofreader {
namespace rules {

// 专名词典：机构名称的规范名 / 非规范变体（历史名、简称、禁用慎用表述）/ 用户保护词。
struct TermVariant {
    std::string name;
    std::string status; // current | historical | abbreviation | forbidden | protected
    std::string validFrom; // "YYYY-MM" 或空
    std::string validTo; // "YYYY-MM" 或空
};

struct TermEntry {
    std::string id;
    std::string canonical;
    std::string notes;
    std::vector<TermVariant> variants;
};

class TermDictionary {
public:
    struct Match {
        uint32_t startCp;
        uint32_t endCp; // 半开区间
        int entryIndex;
        int variantIndex;
    };

    struct FuzzyMatch {
        uint32_t startCp = 0;
        uint32_t endCp = 0;
        int entryIndex = -1;
        std::string matchedSurface;
        std::string canonicalTarget;
        bool isTransposition = false;
    };

    static TermDictionary load(const std::string& jsonText);
    static std::string toJson(const std::vector<TermEntry>& entries,
                              const std::string& packageName = "user-terminology",
                              const std::string& version = "1.0.0");

    // Vale 风格 CSV / TSV 批量导入导出（格式：规范全称,变体或禁用词,类型,备注说明）
    static std::vector<TermEntry> parseCsv(const std::string& csvUtf8,
                                           std::vector<std::string>* warningsOut = nullptr);
    static std::string toCsv(const std::vector<TermEntry>& entries);

    // 合并另一词典（同 canonical/id 合并变体，新词条追加），并重建 AC 自动机与模糊索引。
    void merge(const TermDictionary& other);

    bool empty() const { return entries_.empty(); }
    std::size_t entryCount() const { return entries_.size(); }
    const std::string& version() const { return version_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
    const std::vector<TermEntry>& entries() const { return entries_; }
    const TermEntry& entry(int i) const { return entries_.at(i); }
    const TermVariant& variant(int e, int v) const { return entries_.at(e).variants.at(v); }

    // Aho-Corasick 批量精确匹配：一次遍历文本，返回全部命中（含重叠）。
    std::vector<Match> match(const std::string& textUtf8, bool suppressNested = true) const;

    // ECSpell / pycorrector 风格专名引导模糊检错：检出规范专名（>=4汉字）的 1 字同音形近误写或相邻字颠倒。
    std::vector<FuzzyMatch> matchFuzzy(const std::string& textUtf8) const;

private:
    struct AcOut {
        int entry;
        int variant;
        int len; // 模式长度（码点数）
    };
    struct AcNode {
        std::map<uint32_t, int> next;
        int fail = 0;
        std::vector<AcOut> out;
    };
    struct FuzzyTarget {
        int entryIndex = -1;
        std::string canonicalUtf8;
        std::vector<uint32_t> cps;
    };

    TermDictionary() {}
    void buildAc();

    std::string version_;
    std::vector<std::string> warnings_;
    std::vector<TermEntry> entries_;
    std::vector<AcNode> ac_;
    std::vector<FuzzyTarget> fuzzyTargets_;
    std::unordered_map<uint64_t, std::vector<int>> prefix2Index_;
    std::unordered_map<uint64_t, std::vector<int>> suffix2Index_;
    bool acReady_ = false;
};

// 内嵌的内置词典（构建期生成）。
const char* builtInTerminologyJson();

} // namespace rules
} // namespace proofreader

#endif // PROOFREADER_RULES_TERMDICTIONARY_H
