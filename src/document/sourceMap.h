#pragma once
// 码点 -> OOXML w:t 落点映射（implement.md §P1.1.4：跨 Run 可定位）
#include <cstdint>
#include <string>
#include <vector>

namespace proofreader {

// 单个码点在 OOXML 中的落点：part 内第 wtIndex 个 w:t/w:delText，其内部第 cpOffset 个码点
struct WtPosition {
    std::string part;     // "word/document.xml"
    uint32_t wtIndex = 0; // 该 part 内 w:t 出现序号（解析顺序）
    uint32_t cpOffset = 0;// 在该 w:t 文本内的码点偏移
};

// 一个 TextBlock 内码点 i 的落点数组；长度 == 块文本码点数
class SourceMap {
public:
    std::vector<WtPosition> positions;
    bool empty() const { return positions.empty(); }
    uint32_t size() const { return static_cast<uint32_t>(positions.size()); }
    WtPosition at(uint32_t cp) const {
        return cp < positions.size() ? positions[cp] : WtPosition{};
    }
};

}  // namespace proofreader
