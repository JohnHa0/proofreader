#pragma once
// 增量缓存键（implement.md §P5.2 / T9）：对 (段落内容哈希, 模型版本, tokenizer 版本,
// 词典版本, 配置版本) 生成稳定缓存键，用户修改一段后只重审该段与受影响邻域。
// 纯函数，不依赖 ONNX Runtime。
#include <QString>
#include <string>

namespace proofreader::inference {

struct CacheKeyInputs {
    std::string paragraphHash;     // 段落内容哈希（必填）
    std::string modelVersion;      // 模型 id:version（必填）
    std::string tokenizerVersion;  // tokenizer / 词表版本（必填）
    std::string dictionaryVersion; // 术语/用户词典版本（可空 → "none"）
    std::string configVersion;     // 校审配置版本（可空 → "none"）

    // 校验必填项非空，且各字段不含单元分隔符 \x1F / NUL（保证规范化无歧义）。
    bool valid(QString* error = nullptr) const;
};

// 无歧义规范化串：字段以 \x1F 分隔，形如 "paragraphHash\x1F<h>\x1FmodelVersion\x1F<v>\x1F..."。
// 可空字段以 "none" 归一。
std::string cacheKeyCanonical(const CacheKeyInputs& in);
// 稳定缓存键：规范化串的 SHA256（小写十六进制）。
std::string makeCacheKey(const CacheKeyInputs& in);
// 供日志/调试的可读形式（"para=..|model=..|tok=..|dict=..|cfg=.."，值已净化）。
std::string cacheKeyReadable(const CacheKeyInputs& in);

}  // namespace proofreader::inference
