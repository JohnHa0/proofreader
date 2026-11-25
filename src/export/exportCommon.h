#pragma once
// 导出层公共：报告头元数据 + SHA256 + 回写白名单判断（T6/P3）。
// 完全离线：不访问网络、不上传内容、不埋点。
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "document/documentSnapshot.h"
#include "proofreader/api/types.h"

namespace proofreader::exporter {

// 报告头元数据（issue-schema-v1 报告头必填项）。
struct ReportMeta {
    std::map<std::string, std::string> reviewStates; // issue_id → accepted/ignored/added_to_dict
    std::vector<std::string> warnings;
    std::string sourcePath;         // 输入文件路径
    std::string fileSha256;         // 输入文件 SHA256（hex 小写）
    std::string kind;               // docx / txt
    std::string runMode;            // rules（当前仅规则；模型为 null）
    std::string rulesPackVersion;   // 规则包版本
    bool hasModel = false;          // 是否含模型
    std::string modelPackVersion;   // 模型包版本（无模型时为空 → JSON null）
    std::string softwareVersion;    // 软件版本
    std::string platformArch;       // 平台架构
    std::string generatedAt;        // 生成时间（ISO-8601 UTC）
    std::string checkScope;         // 检查范围
    std::vector<std::string> uncheckedStructures;  // 未检查结构/例外（稳定去重）
};

// 仅校验位置安全性：块非只读/保护区，且跨度落在单一连续 w:t 内。
bool isPatchLocationSafe(const DocumentSnapshot& snap, const Issue& iss);

// V1 白名单：该 issue 是否可安全回写到单一 w:t（规则允许 + 有建议 + 位置安全）。
// 跨 Run / 修订 / 域 / 超链接 / 图形等一律返回 false。
bool isApplySupported(const DocumentSnapshot& snap, const Issue& iss);

// 文件 SHA256（hex 小写）；读取失败返回空串。
std::string fileSha256Hex(const std::string& path);
// 字节串 SHA256（hex 小写）。
std::string sha256Hex(const std::string& bytes);

// 汇总未检查结构：合并各块 notes 与读取警告，去重并稳定排序。
std::vector<std::string> collectUncheckedStructures(const DocumentSnapshot& snap);

}  // namespace proofreader::exporter
