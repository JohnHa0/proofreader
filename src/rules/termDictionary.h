#ifndef PROOFREADER_RULES_TERMDICTIONARY_H
#define PROOFREADER_RULES_TERMDICTIONARY_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace proofreader {
namespace rules {

// 专名词典：机构名称的规范名 / 非规范变体（历史名、简称）/ 用户保护词。
// 词典命中只用于关联提示，不判定违规。
struct TermVariant {
    std::string name;
    std::string status; // current | historical | abbreviation | protected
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

    static TermDictionary load(const std::string& jsonText);
    static std::string toJson(const std::vector<TermEntry>& entries,
                              const std::string& packageName = "user-terminology",
                              const std::string& version = "1.0.0");

    // 合并另一词典（同 canonical/id 合并变体，新词条追加），并重建 AC 自动机。
    void merge(const TermDictionary& other);

    bool empty() const { return entries_.empty(); }
    std::size_t entryCount() const { return entries_.size(); }
    const std::string& version() const { return version_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
    const std::vector<TermEntry>& entries() const { return entries_; }
    const TermEntry& entry(int i) const { return entries_.at(i); }
    const TermVariant& variant(int e, int v) const { return entries_.at(e).variants.at(v); }

    // Aho-Corasick 批量匹配：一次遍历文本，返回全部命中（含重叠）。
    std::vector<Match> match(const std::string& textUtf8, bool suppressNested = true) const;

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

    TermDictionary() {}
    void buildAc();

    std::string version_;
    std::vector<std::string> warnings_;
    std::vector<TermEntry> entries_;
    std::vector<AcNode> ac_;
    bool acReady_ = false;
};

// 内嵌的内置词典（构建期生成）。
const char* builtInTerminologyJson();

} // namespace rules
} // namespace proofreader

#endif // PROOFREADER_RULES_TERMDICTIONARY_H
