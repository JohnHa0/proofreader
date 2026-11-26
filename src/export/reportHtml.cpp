#include "export/reportHtml.h"
#include "version.h"

#include <QString>

#include <algorithm>

namespace proofreader {
namespace exporter {

std::string escapeHtml(const std::string& in)
{
    QString s = QString::fromUtf8(in.c_str());
    s.replace(QString::fromUtf8("&"), QString::fromUtf8("&amp;"));
    s.replace(QString::fromUtf8("<"), QString::fromUtf8("&lt;"));
    s.replace(QString::fromUtf8(">"), QString::fromUtf8("&gt;"));
    s.replace(QString::fromUtf8("\""), QString::fromUtf8("&quot;"));
    s.replace(QString::fromUtf8("'"), QString::fromUtf8("&#39;"));
    return s.toStdString();
}

std::string renderHtmlReport(const std::string& file,
                             const std::string& kind,
                             const std::string& mode,
                             const std::vector<std::string>& warnings,
                             const std::vector<Issue>& issues)
{
    // 不使用 raw string：本机 g++-13 对带定界符的 raw string 有扫描缺陷，统一用普通字符串拼接。
    std::string h;
    h += "<!DOCTYPE html>\n";
    h += "<html lang=\"zh-CN\">\n<head>\n<meta charset=\"utf-8\">\n";
    h += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    h += "<title>proofreader report</title>\n";
    h += "<style>\n";
    h += "body{font-family:'Noto Sans CJK SC','Source Han Sans SC',sans-serif;margin:2rem auto;max-width:60rem;color:#222;}\n";
    h += "table{border-collapse:collapse;width:100%;margin:1rem 0;}\n";
    h += "th,td{border:1px solid #ccc;padding:.4rem .6rem;text-align:left;vertical-align:top;}\n";
    h += "th{background:#f2f2f2;}\n";
    h += ".sev-error{color:#b00020;font-weight:600;}\n";
    h += ".sev-warning{color:#b26a00;font-weight:600;}\n";
    h += ".sev-info{color:#0057b8;font-weight:600;}\n";
    h += "code{background:#f5f5f5;padding:0 .2rem;}\n";
    h += ".warn{color:#b26a00;}\n";
    h += "</style>\n</head>\n<body>\n";
    h += "<h1>proofreader 校审报告</h1>\n";
    h += "<p>文件：<code>" + escapeHtml(file) + "</code>｜类型：" + escapeHtml(kind)
         + "｜模式：" + escapeHtml(mode)
         + "｜问题数：" + std::to_string(issues.size()) + "</p>\n";
    if (!warnings.empty()) {
        h += "<ul>";
        for (const auto& w : warnings)
            h += "<li class=\"warn\">" + escapeHtml(w) + "</li>\n";
        h += "</ul>\n";
    }
    if (issues.empty()) {
        h += "<p>未发现问题。</p>\n";
    } else {
        h += "<table>\n<thead>\n";
        h += "<tr><th>#</th><th>严重性</th><th>分类</th><th>位置</th><th>原文</th><th>建议</th><th>说明</th></tr>\n";
        h += "</thead>\n<tbody>\n";
        int i = 1;
        for (const auto& iss : issues) {
            h += "<tr>";
            h += "<td>" + std::to_string(i++) + "</td>";
            h += "<td class=\"sev-" + escapeHtml(iss.severity) + "\">" + escapeHtml(iss.severity) + "</td>";
            h += "<td>" + escapeHtml(iss.category) + "</td>";
            h += "<td>" + escapeHtml(iss.anchor.blockId) + " [" + std::to_string(iss.anchor.span.startCp)
                 + "," + std::to_string(iss.anchor.span.endCp) + ")</td>";
            h += "<td>" + escapeHtml(iss.original) + "</td>";
            if (iss.fixKind == FixKind::Delete && iss.suggestion.empty()) {
                h += "<td><code>[删除]</code></td>";
            } else if (iss.fixKind == FixKind::ReviewOnly && iss.suggestion.empty()) {
                h += "<td>[人工核阅] " + escapeHtml(iss.advisoryHint) + "</td>";
            } else {
                h += "<td>" + escapeHtml(iss.suggestion) + "</td>";
            }
            h += "<td>" + escapeHtml(iss.explanation) + "</td>";
            h += "</tr>\n";
        }
        h += "</tbody>\n</table>\n";
    }
    h += "<p class=\"warn\">本报告仅含候选建议，不修改原文。完全离线生成。</p>\n";
    h += "<p style=\"margin-top:2rem;padding-top:.8rem;border-top:1px solid #e5e7eb;color:#64748b;font-size:.82rem;\">"
      + escapeHtml(PROOFREADER_APP_NAME) + " v" + escapeHtml(PROOFREADER_VERSION)
      + " · " + escapeHtml(PROOFREADER_COPYRIGHT) + "</p>\n";
    h += "</body>\n</html>\n";
    return h;
}

static std::string metaRow(const std::string& label, const std::string& value)
{
    return "<tr><th>" + escapeHtml(label) + "</th><td>" + escapeHtml(value) + "</td></tr>\n";
}

std::string renderHtmlReport(const ReportMeta& meta,
                             const DocumentSnapshot& snap,
                             const std::vector<Issue>& issues)
{
    // 统计各严重度数量
    int errCount = 0, warnCount = 0, sugCount = 0;
    for (const auto& iss : issues) {
        if (iss.severity == "error") ++errCount;
        else if (iss.severity == "warning") ++warnCount;
        else ++sugCount;
    }

    std::string h;
    h += "<!DOCTYPE html>\n";
    h += "<html lang=\"zh-CN\">\n<head>\n<meta charset=\"utf-8\">\n";
    h += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    h += "<title>proofreader report</title>\n";
    h += "<style>\n";
    h += "body{font-family:'Noto Sans CJK SC','Source Han Sans SC',sans-serif;margin:2rem auto;max-width:70rem;color:#222;}\n";
    h += "table{border-collapse:collapse;width:100%;margin:1rem 0;}\n";
    h += "th,td{border:1px solid #ccc;padding:.4rem .6rem;text-align:left;vertical-align:top;}\n";
    h += "th{background:#f2f2f2;}\n";
    h += "table.meta th{width:14rem;}\n";
    h += ".sev-error{color:#b00020;font-weight:600;}\n";
    h += ".sev-warning{color:#b26a00;font-weight:600;}\n";
    h += ".sev-suggestion{color:#0057b8;font-weight:600;}\n";
    h += ".sev-info{color:#0057b8;font-weight:600;}\n";
    h += "code{background:#f5f5f5;padding:0 .2rem;border-radius:3px;}\n";
    h += ".warn{color:#b26a00;}\n";
    h += ".summary{display:flex;gap:1.5rem;margin:1rem 0;padding:.8rem 1rem;background:#fafafa;border:1px solid #e0e0e0;border-radius:4px;}\n";
    h += ".summary-item{text-align:center;}\n";
    h += ".summary-num{font-size:1.8rem;font-weight:700;line-height:1;}\n";
    h += ".summary-label{font-size:.8rem;color:#666;margin-top:.2rem;}\n";
    h += ".err-num{color:#b00020;} .warn-num{color:#b26a00;} .sug-num{color:#0057b8;} .total-num{color:#333;}\n";
    h += ".nav-links{margin:.5rem 0 1rem;}\n";
    h += ".nav-links a{margin-right:1rem;color:#0057b8;text-decoration:none;}\n";
    h += ".nav-links a:hover{text-decoration:underline;}\n";
    h += ".apply-yes{color:#2e7d32;font-weight:600;}\n";
    h += ".apply-no{color:#999;}\n";
    h += ".state-accepted{color:#2e7d32;}\n";
    h += ".state-ignored{color:#999;}\n";
    h += ".state-pending{color:#666;}\n";
    h += "tr.row-error{background:#fff8f8;}\n";
    h += "tr.row-warning{background:#fffdf0;}\n";
    h += "tr.row-suggestion{background:#f0f7ff;}\n";
    h += "</style>\n</head>\n<body>\n";
    h += "<h1>proofreader 校审报告</h1>\n";

    // 报告头：元数据表
    h += "<table class=\"meta\">\n";
    h += metaRow("文件", meta.sourcePath);
    if (!meta.fileSha256.empty())
        h += metaRow("文件 SHA-256", meta.fileSha256);
    h += metaRow("类型", meta.kind);
    h += metaRow("运行模式", meta.runMode);
    h += metaRow("规则包版本", meta.rulesPackVersion);
    if (meta.hasModel) {
        h += metaRow("模型", "启用");
        h += metaRow("模型包版本", meta.modelPackVersion);
    } else {
        h += metaRow("模型", "未启用（纯规则）");
    }
    h += metaRow("软件版本", meta.softwareVersion);
    h += metaRow("平台架构", meta.platformArch);
    if (!meta.generatedAt.empty()) h += metaRow("生成时间", meta.generatedAt);
    h += metaRow("检查范围", meta.checkScope);
    h += metaRow("问题总数", std::to_string(issues.size()));
    h += "</table>\n";

    // 统计摘要卡片
    h += "<div class=\"summary\">\n";
    h += "<div class=\"summary-item\"><div class=\"summary-num total-num\">" + std::to_string(issues.size()) + "</div><div class=\"summary-label\">共计</div></div>\n";
    h += "<div class=\"summary-item\"><div class=\"summary-num err-num\">" + std::to_string(errCount) + "</div><div class=\"summary-label\">错误</div></div>\n";
    h += "<div class=\"summary-item\"><div class=\"summary-num warn-num\">" + std::to_string(warnCount) + "</div><div class=\"summary-label\">警告</div></div>\n";
    h += "<div class=\"summary-item\"><div class=\"summary-num sug-num\">" + std::to_string(sugCount) + "</div><div class=\"summary-label\">建议</div></div>\n";
    h += "</div>\n";

    // 分类锚点导航
    if (!issues.empty()) {
        h += "<div class=\"nav-links\">";
        if (errCount > 0) h += "<a href=\"#sec-error\">错误（" + std::to_string(errCount) + "）</a>";
        if (warnCount > 0) h += "<a href=\"#sec-warning\">警告（" + std::to_string(warnCount) + "）</a>";
        if (sugCount > 0) h += "<a href=\"#sec-suggestion\">建议（" + std::to_string(sugCount) + "）</a>";
        h += "</div>\n";
    }

    if (!meta.warnings.empty()) {
        h += "<p>校审提示：</p><ul>";
        for (const auto& w : meta.warnings) h += "<li>" + escapeHtml(w) + "</li>";
        h += "</ul>";
    }
    if (!meta.uncheckedStructures.empty()) {
        h += "<p class=\"warn\">以下结构未纳入自动检查（请人工复核）：</p>\n<ul>";
        for (const auto& u : meta.uncheckedStructures)
            h += "<li class=\"warn\">" + escapeHtml(u) + "</li>\n";
        h += "</ul>\n";
    }

    if (issues.empty()) {
        h += "<p>未发现问题。</p>\n";
    } else {
        // 按严重度分组输出
        const std::vector<std::string> sevOrder = {"error", "warning", "suggestion"};
        const std::vector<std::string> sevLabel = {"错误", "警告", "建议"};
        for (size_t si = 0; si < sevOrder.size(); ++si) {
            const std::string& sev = sevOrder[si];
            std::vector<const Issue*> group;
            for (const auto& iss : issues)
                if (iss.severity == sev) group.push_back(&iss);
            if (group.empty()) continue;
            h += "<h2 id=\"sec-" + sev + "\">" + escapeHtml(sevLabel[si]) + "（" + std::to_string(group.size()) + "）</h2>\n";
            h += "<table>\n<thead>\n";
            h += "<tr><th>#</th><th>严重性</th><th>分类</th><th>位置</th><th>原文</th>"
                 "<th>建议</th><th>说明</th><th>可应用</th><th>审阅状态</th></tr>\n";
            h += "</thead>\n<tbody>\n";
            int i = 1;
            for (const Issue* issPtr : group) {
                const Issue& iss = *issPtr;
                const bool applyable = isApplySupported(snap, iss);
                std::string rowClass = "row-" + sev;
                h += "<tr class=\"" + rowClass + "\">";
                h += "<td>" + std::to_string(i++) + "</td>";
                h += "<td class=\"sev-" + escapeHtml(iss.severity) + "\">" + escapeHtml(iss.severity) + "</td>";
                h += "<td>" + escapeHtml(iss.category) + "</td>";
                h += "<td><code>" + escapeHtml(iss.anchor.blockId) + "</code> ["
                     + std::to_string(iss.anchor.span.startCp) + ","
                     + std::to_string(iss.anchor.span.endCp) + ")</td>";
                h += "<td><code>" + escapeHtml(iss.original) + "</code></td>";
                if (iss.fixKind == FixKind::Delete && iss.suggestion.empty()) {
                    h += "<td><code>[删除该处]</code></td>";
                } else if (iss.fixKind == FixKind::ReviewOnly && iss.suggestion.empty()) {
                    h += "<td style=\"color:#64748b;\">[人工核阅] " + escapeHtml(iss.advisoryHint) + "</td>";
                } else {
                    h += "<td><code>" + escapeHtml(iss.suggestion) + "</code></td>";
                }
                h += "<td>" + escapeHtml(iss.explanation) + "</td>";
                h += "<td class=\"" + std::string(applyable ? "apply-yes" : "apply-no") + "\">"
                     + (applyable ? "是" : "否") + "</td>";
                const auto state = meta.reviewStates.find(iss.id);
                std::string stateStr = (state == meta.reviewStates.end()) ? "pending" : state->second;
                std::string stateCls = "state-" + stateStr;
                h += "<td class=\"" + escapeHtml(stateCls) + "\">" + escapeHtml(stateStr) + "</td>";
                h += "</tr>\n";
            }
            h += "</tbody>\n</table>\n";
        }
    }
    h += "<p class=\"warn\">本报告仅含候选建议，不修改原文。完全离线生成。</p>\n";
    h += "<p style=\"margin-top:2rem;padding-top:.8rem;border-top:1px solid #e5e7eb;color:#64748b;font-size:.82rem;\">"
      + escapeHtml(PROOFREADER_APP_NAME) + " v" + escapeHtml(PROOFREADER_VERSION)
      + " · " + escapeHtml(PROOFREADER_COPYRIGHT) + "</p>\n";
    h += "</body>\n</html>\n";
    return h;
}

}  // namespace exporter
}  // namespace proofreader
