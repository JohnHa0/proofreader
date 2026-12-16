#pragma once
#include <string>
#include "documentSnapshot.h"

namespace proofreader {

// TXT 读取：BOM 探测（UTF-8/UTF-16LE/BE），默认 UTF-8；
// 无法确认编码时返回 BadTextEncoding，而不是强行乱码导入（P1.1.1）。
class TxtReader {
public:
    static bool read(const std::string& path, const SecurityLimits& lim,
                     DocumentSnapshot& out, ReaderError& err);
    static DocumentSnapshot fromText(const std::string& utf8Text,
                                     const std::string& sourcePath = "");
};

}  // namespace proofreader
