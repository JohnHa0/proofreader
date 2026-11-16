#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace proofreader::unicode {
// Build once per detector call: constant-time codepoint access and slicing.
class TextIndex {
public:
    explicit TextIndex(const std::string& text);
    uint32_t size() const { return static_cast<uint32_t>(points_.size()); }
    uint32_t at(uint32_t i) const { return i < points_.size() ? points_[i] : UINT32_MAX; }
    std::string slice(uint32_t start, uint32_t end) const;
private:
    const std::string& text_;
    std::vector<uint32_t> points_;
    std::vector<size_t> offsets_;
};
// 统计 UTF-8 字符串的 Unicode 码点数。
uint32_t countCodePoints(const std::string& utf8);
// 第 cpIndex 个码点（UTF-32 值），越界返回 UINT32_MAX。
uint32_t codePointAt(const std::string& utf8, uint32_t cpIndex);
// 按码点半开区间 [startCp,endCp) 截取 UTF-8 子串（边界自动对齐码点边界）。
std::string sliceCp(const std::string& utf8, uint32_t startCp, uint32_t endCp);
// 判断字节偏移是否位于码点边界。
bool isCodePointBoundary(const std::string& utf8, size_t byteOffset);
}  // namespace proofreader::unicode
