#pragma once
// 标准 SARIF v2.1.0 与 Unified Diff 导出器：
// 支持一行命令将离线公文校审接入 GitLab CI / GitHub Code Scanning / Gitee / VS Code SARIF Viewer
// 以及终端 git diff 风格逐段修订对比。完全离线，零外部网络请求。
#include <string>
#include <vector>

#include "document/documentSnapshot.h"
#include "export/exportCommon.h"
#include "proofreader/api/types.h"

namespace proofreader::exporter {

// 渲染 OASIS SARIF v2.1.0 JSON 报告（含 rules 描述、字符级物理定位与可自动回写项 fixes）。
std::string renderSarifReport(const ReportMeta& meta,
                              const DocumentSnapshot& snap,
                              const std::vector<Issue>& issues);

// 渲染段落级 Unified Diff 校审对照预览（仅自动应用高确定性 safeToOfferApply 建议，其余以注释列出供人工核阅）。
std::string renderUnifiedDiffReport(const ReportMeta& meta,
                                    const DocumentSnapshot& snap,
                                    const std::vector<Issue>& issues);

}  // namespace proofreader::exporter
