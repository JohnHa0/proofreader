#pragma once
// issue-schema-v1 JSON 报告导出（T6/P3）。完全离线。
#include <string>
#include <vector>

#include "document/documentSnapshot.h"
#include "export/exportCommon.h"
#include "proofreader/api/types.h"

namespace proofreader::exporter {

// 渲染 issue-schema-v1 JSON 报告（含报告头与逐 issue 字段）。
std::string renderJsonReport(const ReportMeta& meta,
                             const DocumentSnapshot& snap,
                             const std::vector<Issue>& issues);

// 写 JSON 报告到文件（UTF-8）。返回是否成功。
bool writeJsonReport(const ReportMeta& meta, const DocumentSnapshot& snap,
                     const std::vector<Issue>& issues,
                     const std::string& outputPath);

// JSON 字符串转义（含控制字符）。
std::string jsonEscape(const std::string& s);

}  // namespace proofreader::exporter
