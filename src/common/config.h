#pragma once
#include <optional>
#include <string>
#include "proofreader/api/types.h"
#include "document/documentSnapshot.h"

namespace proofreader {
// 应用配置（config/app.default.json 的内存表示）
struct AppConfig {
    std::string rulesPath;
    std::string userDictionaryPath;
    std::string modelPackPath;   // 空 = 规则模式
    std::string docType = "all"; // all / notice / request / report / letter
    bool hunspellEnabled = true;
    // 安全阈值（implement.md §P1.3 默认值）
    size_t maxInputBytes = 50ULL * 1024 * 1024;
    size_t maxUnzippedBytes = 200ULL * 1024 * 1024;
    size_t maxZipMembers = 5000;
    double maxCompressionRatio = 20.0;
    std::optional<std::string> error;
    static AppConfig load(const std::string& jsonPath);
    static AppConfig defaults();
    static AppConfig resolve(const std::string& explicitPath = "");
    SecurityLimits securityLimits() const;
};
}  // namespace proofreader
