#pragma once
// P1 文档快照与安全限额（implement.md §P1）
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "proofreader/api/types.h"
#include "sourceMap.h"

namespace proofreader {

// 轻量级段落视觉样式（仅用于 GUI 原生风格多页预览，不参与回写逻辑）
struct BlockStyle {
    std::string align;              // left / center / right / both
    bool bold = false;
    bool italic = false;
    double fontSizePt = 0.0;        // 0 = 按角色默认
    std::string fontFamily;         // 优先东亚字体（如 方正小标宋简体 / 仿宋 / 黑体 / 楷体）
    std::string colorHex;           // 如 "#FF0000" 红头标题色（空表示默认深色）
    bool bottomRuleRed = false;     // 公文版头红色分隔横线（w:pBdr/w:bottom）
    bool firstLineIndent = false;
    double firstLineChars = 0.0;    // 首行缩进字符数（如 2.0 对应 2em）
    double spaceBeforePt = 0.0;     // 段前磅值
    double spaceAfterPt = 0.0;      // 段后磅值
    double lineSpacingMult = 0.0;   // 多倍行距（如 1.5）
    bool pageBreakBefore = false;   // 段落前换页（显式分页符 / 分节符 / Word 渲染分页点）
    int tableId = 0;                // >0 表示所属顶层表格序号（1..N）
    int tableRow = 0;               // 0-based 行号
    int tableCol = 0;               // 0-based 起始列号
    int gridSpan = 1;               // 横向跨列数
};

// 解析产物：只读快照。inspect 不得产生任何修改后的 DOCX。
struct DocumentSnapshot {
    std::string kind;        // "docx" | "txt"
    std::string sourcePath;
    std::vector<TextBlock> blocks;
    // TXT keeps the decoded original and block offsets for lossless surrounding text.
    std::string textUtf8;
    std::string textEncoding = "UTF-8";
    bool textHasBom = false;
    std::map<std::string, int> textBlockStartsU16;
    std::map<std::string, SourceMap> maps;   // blockId -> 码点落点（DOCX）
    std::map<std::string, BlockStyle> styles; // blockId -> 轻量视觉样式
    std::vector<std::string> warnings;

    const SourceMap* mapFor(const std::string& blockId) const {
        auto it = maps.find(blockId);
        return it == maps.end() ? nullptr : &it->second;
    }
    const BlockStyle* styleFor(const std::string& blockId) const {
        auto it = styles.find(blockId);
        return it == styles.end() ? nullptr : &it->second;
    }
};

struct SecurityLimits {
    uint64_t maxInputBytes = 50ull * 1024 * 1024;      // 输入文件上限
    uint64_t maxUnzippedBytes = 200ull * 1024 * 1024;  // 累计解压上限
    uint32_t maxZipMembers = 5000;                     // ZIP 成员数上限
    double maxCompressionRatio = 20.0;                 // 压缩比上限
};

enum class ReaderError {
    Ok = 0,
    FileNotFound,
    TooLargeInput,
    TooLargeUnzipped,
    TooManyMembers,
    CompressionBomb,
    BadArchive,
    BadXml,
    ZipPathTraversal,
    UnrecognizedDocx,
    BadTextEncoding,
    UnsupportedType,
    Internal
};

const char* readerErrorMessage(ReaderError e);

}  // namespace proofreader
