#pragma once
// proofreader 公共 DTO 与接口（implement.md §2.4）
// 偏移单位统一为 Unicode scalar value (code point)，半开区间 [startCp, endCp)。
#include <cstdint>
#include <string>
#include <vector>
#include <optional>

namespace proofreader {

struct Span {
    uint32_t startCp = 0;  // inclusive
    uint32_t endCp = 0;    // exclusive
    bool valid() const { return endCp >= startCp; }
};

struct SourceAnchor {
    std::string part;     // e.g. "word/document.xml"
    std::string blockId;  // document-local stable paragraph ID
    Span span;
};

struct TextBlock {
    std::string id;
    std::string textUtf8;
    std::string role;     // body/title/table/header/footer...
    bool readOnly = false;               // 修订/域代码/脚注等受保护区域
    bool unsupportedForPatch = false;    // 第一版禁止回写
    std::vector<std::string> notes;      // 结构备注（图形/域代码/合并单元格等，不丢失信息）
    int tableId = 0;                     // >0 表示所属顶层表格序号（1..N）
    int tableRow = 0;                    // 0-based 表格行号
    int tableCol = 0;                    // 0-based 表格起始列号
    int gridSpan = 1;                    // 单元格横向跨列数
};

enum class FixKind : uint8_t {
    Replace = 0,     // 字面替换：将 original 直接替换为 suggestion（纯目标文本）
    Delete = 1,      // 字面删除：将 original 直接删除（suggestion 为空串）
    ReviewOnly = 2,  // 人工核阅提示：不自动替换正文，指引文案存于 advisoryHint
};

struct Issue {
    std::string id;
    std::string category;
    std::string severity;      // error / warning / suggestion
    SourceAnchor anchor;
    std::string original;
    std::string suggestion;    // 仅存放纯替换文本（Delete/ReviewOnly 时为空）
    std::string advisoryHint;  // 人工核阅指引或删除说明（绝不直接写入正文）
    std::string explanation;
    std::string sourceKind;    // rule / model / consistency
    std::string sourceId;
    std::string sourceVersion;
    std::string evidence;
    FixKind fixKind = FixKind::Replace;
    bool safeToOfferApply = false;
    bool suppressAutoApply = false;  // 单条建议显式要求人工确认（如模糊专名匹配），不随规则默认进入高置信自动批改
};

enum class ReviewMode { Rules, CscModel, CscSuspectFragment };

class IDocumentReader {
public:
    virtual ~IDocumentReader() = default;
    // 只读解析；失败返回结构化错误，不崩溃、不修改输入。
    virtual bool load(const std::string& path) = 0;
    virtual std::vector<TextBlock> blocks() const = 0;
    virtual std::string lastError() const = 0;
};

class IRuleChecker {
public:
    virtual ~IRuleChecker() = default;
    virtual std::string ruleId() const = 0;
    virtual bool blockLocal() const { return false; }
    // Document rules can extract context once. Each returned issue identifies its block.
    virtual std::optional<std::vector<Issue>> checkDocument(const std::vector<TextBlock>&) const {
        return std::nullopt;
    }
    virtual std::vector<Issue> check(const TextBlock& block,
                                     const std::vector<TextBlock>& doc) const = 0;
};

class IConsistencyChecker {
public:
    virtual ~IConsistencyChecker() = default;
    virtual std::string checkerId() const = 0;
    virtual std::vector<Issue> check(const std::vector<TextBlock>& doc) const = 0;
};

class ICscBackend {
public:
    virtual ~ICscBackend() = default;
    virtual std::string backendName() const = 0;
    virtual std::string modelId() const { return backendName(); }
    virtual std::string modelVersion() const { return ""; }
    virtual bool available() const = 0;
    virtual std::string unavailableReason() const = 0;
    // 候选建议（位置+候选+分数），绝不整段替换；失败返回空并给原因。
    virtual std::vector<Issue> suggest(const TextBlock& block) const = 0;
    // Optional contextual ranking of a literal edit, including deletion and
    // length changes. Positive scores favor the proposal, not calibrated accuracy.
    virtual std::optional<double> replacementLogRatio(const TextBlock&, const Issue&) const { return std::nullopt; }
};

class IReviewExporter {
public:
    virtual ~IReviewExporter() = default;
    virtual bool exportReport(const std::vector<Issue>& issues,
                              const std::string& outputPath,
                              const std::string& format) const = 0;  // json / html
};

}  // namespace proofreader
