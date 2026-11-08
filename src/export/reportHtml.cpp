#include "export/reportHtml.h"

#include <QString>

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
            h += "<td>" + escapeHtml(iss.suggestion) + "</td>";
            h += "<td>" + escapeHtml(iss.explanation) + "</td>";
            h += "</tr>\n";
        }
        h += "</tbody>\n</table>\n";
    }
    h += "<p class=\"warn\">本报告仅含候选建议，不修改原文。完全离线生成。</p>\n";
    h += "</body>\n</html>\n";
    return h;
}

}  // namespace exporter
}  // namespace proofreader
