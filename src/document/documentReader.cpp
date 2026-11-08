#include "documentReader.h"
#include "docxReader.h"
#include "txtReader.h"
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace proofreader {

static std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

bool DocumentReader::load(const std::string& path) {
    snap_ = DocumentSnapshot{};
    err_ = ReaderError::Ok;
    std::string lower = toLower(path);
    // 输入大小限额（P1.3）
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        err_ = ReaderError::FileNotFound;
        return false;
    }
    std::fclose(f);
    {
        std::FILE* g = std::fopen(path.c_str(), "rb");
        if (g) {
            std::fseek(g, 0, SEEK_END);
            long sz = std::ftell(g);
            std::fclose(g);
            if (sz >= 0 && static_cast<uint64_t>(sz) > lim_.maxInputBytes) {
                err_ = ReaderError::TooLargeInput;
                return false;
            }
        }
    }
    if (lower.size() > 5 && lower.compare(lower.size() - 5, 5, ".docx") == 0) {
        if (!DocxReader::read(path, lim_, snap_, err_)) return false;
    } else if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".txt") == 0 ||
               lower.size() > 5 && lower.compare(lower.size() - 5, 5, ".text") == 0) {
        if (!TxtReader::read(path, lim_, snap_, err_)) return false;
    } else {
        err_ = ReaderError::UnsupportedType;
        return false;
    }
    return true;
}

std::vector<TextBlock> DocumentReader::blocks() const { return snap_.blocks; }

std::string DocumentReader::lastError() const {
    if (err_ == ReaderError::Ok) return "";
    return readerErrorMessage(err_);
}

}  // namespace proofreader
