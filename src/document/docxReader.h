#pragma once
#include <string>
#include "documentSnapshot.h"

namespace proofreader {

// DOCX（ZIP/OOXML）只读解析（implement.md §P1.1/§P1.3）。
// 安全防护：大小/成员数/压缩比限额、ZIP 路径穿越、无外部实体/网络解析。
// 受保护区域（修订/域/脚注/图形/超链接）标记 readOnly/unsupportedForPatch，
// 文本不丢失，仅第一版禁止回写。
class DocxReader {
public:
    static bool read(const std::string& path, const SecurityLimits& lim,
                     DocumentSnapshot& out, ReaderError& err);
};

}  // namespace proofreader
