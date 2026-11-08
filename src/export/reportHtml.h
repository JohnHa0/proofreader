#ifndef PROOFREADER_EXPORT_REPORTHTML_H
#define PROOFREADER_EXPORT_REPORTHTML_H

#include "document/documentSnapshot.h"
#include "export/exportCommon.h"
#include "proofreader/api/types.h"

#include <string>
#include <vector>

namespace proofreader {
namespace exporter {

// 文本全转义（& < > " '），防止注入。
std::string escapeHtml(const std::string& in);

// 生成完整离线 HTML 报告（无外部资源、无脚本）。
std::string renderHtmlReport(const std::string& file,
                             const std::string& kind,
                             const std::string& mode,
                             const std::vector<std::string>& warnings,
                             const std::vector<Issue>& issues);

// 增强版：含报告头（sha256、版本、架构、未检结构等）+ per-issue apply_supported。
std::string renderHtmlReport(const ReportMeta& meta,
                             const DocumentSnapshot& snap,
                             const std::vector<Issue>& issues);

}  // namespace exporter
}  // namespace proofreader

#endif  // PROOFREADER_EXPORT_REPORTHTML_H
