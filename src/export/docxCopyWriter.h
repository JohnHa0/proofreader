#pragma once
// DOCX 副本回写事务（T6/P3）。
// 红线：绝不静默修改原始 DOCX——只读源、只产新副本、原子落盘。
// V1 白名单：确定性替换、完全落在单个普通 w:t 内、无域/修订/复杂结构。
// macro/签名/加密文档 → 拒绝回写并给原因。
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "document/documentSnapshot.h"
#include "export/exportCommon.h"
#include "proofreader/api/types.h"

namespace proofreader::exporter {

// DOCX 导出模式（借鉴 LanguageTool / OOXML 政企流转工作流）：
enum class DocxExportMode : uint8_t {
    CleanCopy = 0,               // 干净定稿副本（直接覆写普通 w:t 文本，默认）
    TrackChanges = 1,            // Word 原生修订留痕副本（<w:del> + <w:ins>，完整继承原 <w:rPr> 字体样式）
    TrackChangesWithComments = 2 // Word 修订留痕 + 待核/核阅提示页边批注副本（含 word/comments.xml）
};

struct DocxExportOptions {
    DocxExportMode mode = DocxExportMode::CleanCopy;
    std::string author = "公文智能校审";
    std::string initials = "校";
    std::string timestampIso;           // 为空时自动取当前 UTC ISO-8601
    std::vector<Issue> commentIssues;   // 在 TrackChangesWithComments 模式下写为 Word 页边批注气泡的条目
};

// 单个 issue 的回写决定（默认拒绝，须显式接受）。
struct ApplyDecision {
    Issue issue;
    bool accepted = false;
};

struct WriteResult {
    bool ok = false;
    std::string error;   // ok=false 时的原因
    int applied = 0;     // 实际回写成功的修订/更正 issue 数
    int commented = 0;   // 实际注入成功的 Word 页边批注数
    int skipped = 0;     // 因不满足白名单被跳过的 issue 数
    std::string outputPath;
    std::string sourceSha256Before;  // 源文件 SHA256（写前）
    std::string sourceSha256After;   // 源文件 SHA256（写后，应等于 Before）
    // (part, 解压内容 sha256) —— 写前/写后，便于校验未修改部件逐字节一致。
    std::vector<std::pair<std::string, std::string>> partHashesBefore;
    std::vector<std::pair<std::string, std::string>> partHashesAfter;
};

class DocxCopyWriter {
public:
    // 只读 srcPath，把 accepted 的 issue 回写到 outPath（新副本，绝不覆盖）。
    // 源文件保持逐字节不变。outPath 已存在 → 拒绝。
    static WriteResult writeCopy(const std::string& srcPath,
                                 const std::string& outPath,
                                 const std::vector<ApplyDecision>& decisions,
                                 const DocumentSnapshot& snap,
                                 const SecurityLimits& lim);

    static WriteResult writeCopy(const std::string& srcPath,
                                 const std::string& outPath,
                                 const std::vector<ApplyDecision>& decisions,
                                 const DocumentSnapshot& snap,
                                 const SecurityLimits& lim,
                                 const DocxExportOptions& options);
};

}  // namespace proofreader::exporter
