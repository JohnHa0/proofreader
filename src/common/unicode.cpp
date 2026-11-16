#include "common/unicode.h"
#include <cstddef>
#include <algorithm>
namespace proofreader::unicode {

static uint32_t decodeNext(const unsigned char*& p, const unsigned char* end, size_t* consumed) {
    const unsigned char* start = p;
    if (p >= end) return UINT32_MAX;
    auto v = p[0];
    if (v < 0x80) { ++p; *consumed = 1; return v; }
    int extra = 0; uint32_t cp = 0;
    if ((v & 0xE0) == 0xC0) { extra = 1; cp = v & 0x1F; }
    else if ((v & 0xF0) == 0xE0) { extra = 2; cp = v & 0x0F; }
    else if ((v & 0xF8) == 0xF0) { extra = 3; cp = v & 0x07; }
    else { ++p; *consumed = 1; return UINT32_MAX; }  // 非法字节按单字节跳过
    if (static_cast<size_t>(end - p) < static_cast<size_t>(1 + extra)) { ++p; *consumed = 1; return UINT32_MAX; }
    for (int i = 0; i < extra; ++i) {
        if ((p[1 + i] & 0xC0) != 0x80) { ++p; *consumed = 1; return UINT32_MAX; }
        cp = (cp << 6) | (p[1 + i] & 0x3F);
    }
    p += 1 + extra;
    *consumed = static_cast<size_t>(1 + extra);
    return cp;
}

TextIndex::TextIndex(const std::string& text) : text_(text) {
    const auto* base = reinterpret_cast<const unsigned char*>(text.data());
    const auto* p = base;
    const auto* end = base + text.size();
    size_t consumed = 0;
    while (p < end) {
        offsets_.push_back(static_cast<size_t>(p - base));
        points_.push_back(decodeNext(p, end, &consumed));
    }
    offsets_.push_back(text.size());
}

std::string TextIndex::slice(uint32_t start, uint32_t end) const {
    const size_t s = offsets_[std::min<size_t>(start, points_.size())];
    const size_t e = offsets_[std::min<size_t>(end, points_.size())];
    return s > e ? std::string() : text_.substr(s, e - s);
}

uint32_t countCodePoints(const std::string& utf8) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8.data());
    const unsigned char* end = p + utf8.size();
    uint32_t n = 0; size_t c = 0;
    while (p < end) { decodeNext(p, end, &c); ++n; }
    return n;
}

uint32_t codePointAt(const std::string& utf8, uint32_t cpIndex) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8.data());
    const unsigned char* end = p + utf8.size();
    uint32_t i = 0; size_t c = 0;
    while (p < end) {
        uint32_t cp = decodeNext(p, end, &c);
        if (i == cpIndex) return cp;
        ++i;
    }
    return UINT32_MAX;
}

bool isCodePointBoundary(const std::string& utf8, size_t byteOffset) {
    if (byteOffset == 0 || byteOffset >= utf8.size()) return true;
    return (static_cast<unsigned char>(utf8[byteOffset]) & 0xC0) != 0x80;
}

std::string sliceCp(const std::string& utf8, uint32_t startCp, uint32_t endCp) {
    const unsigned char* base = reinterpret_cast<const unsigned char*>(utf8.data());
    auto byteAt = [&](uint32_t cpIndex) -> size_t {
        const unsigned char* p = base; const unsigned char* end = base + utf8.size();
        uint32_t i = 0; size_t c = 0; size_t off = 0;
        while (p < end) { size_t prev = static_cast<size_t>(p - base); decodeNext(p, end, &c);
                          if (i == cpIndex) return prev; ++i; }
        return utf8.size();
    };
    size_t s = byteAt(startCp), e = byteAt(endCp);
    if (s > e) return {};
    return utf8.substr(s, e - s);
}

}  // namespace proofreader::unicode
