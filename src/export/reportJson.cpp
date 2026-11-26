// issue-schema-v1 JSON 报告导出实现（T6/P3）。完全离线。
#include "export/reportJson.h"

#include <QByteArray>
#include <QFile>

#include <cstdint>

namespace proofreader::exporter {

std::string jsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (const unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\b': o += "\\b"; break;
            case '\f': o += "\\f"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    // 控制字符 → \u00XX
                    const char* hex = "0123456789abcdef";
                    o += "\\u00";
                    o += hex[(c >> 4) & 0xF];
                    o += hex[c & 0xF];
                } else {
                    o += static_cast<char>(c);
                }
                break;
        }
    }
    return o;
}

namespace {
std::string jsonStringArray(const std::vector<std::string>& v) {
    std::string o = "[";
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) o += ", ";
        o += "\"" + jsonEscape(v[i]) + "\"";
    }
    o += "]";
    return o;
}
}  // namespace

std::string renderJsonReport(const ReportMeta& meta,
                             const DocumentSnapshot& snap,
                             const std::vector<Issue>& issues) {
    std::string j;
    j.reserve(4096 + issues.size() * 256);
    j += "{\n";
    j += "  \"schema\": \"issue-schema-v1\",\n";
    j += "  \"report\": {\n";
    j += "    \"file\": \"" + jsonEscape(meta.sourcePath) + "\",\n";
    j += "    \"file_sha256\": \"" + jsonEscape(meta.fileSha256) + "\",\n";
    j += "    \"kind\": \"" + jsonEscape(meta.kind) + "\",\n";
    j += "    \"run_mode\": \"" + jsonEscape(meta.runMode) + "\",\n";
    j += "    \"rules_pack_version\": \"" + jsonEscape(meta.rulesPackVersion) +
         "\",\n";
    j += "    \"has_model\": " + std::string(meta.hasModel ? "true" : "false") +
         ",\n";
    j += "    \"model_pack_version\": " +
         (meta.hasModel ? ("\"" + jsonEscape(meta.modelPackVersion) + "\"")
                        : "null") +
         ",\n";
    j += "    \"software_version\": \"" + jsonEscape(meta.softwareVersion) +
         "\",\n";
    j += "    \"platform_arch\": \"" + jsonEscape(meta.platformArch) + "\",\n";
    j += "    \"generated_at\": \"" + jsonEscape(meta.generatedAt) + "\",\n";
    j += "    \"check_scope\": \"" + jsonEscape(meta.checkScope) + "\",\n";
    j += "    \"unchecked_structures\": " +
         jsonStringArray(collectUncheckedStructures(snap)) + "\n";
    j += "  },\n";
    j += "  \"warnings\": " + jsonStringArray(meta.warnings) + ",\n";
    j += "  \"issues\": [\n";
    for (size_t i = 0; i < issues.size(); ++i) {
        const Issue& iss = issues[i];
        j += "    {\n";
        j += "      \"issue_id\": \"" + jsonEscape(iss.id) + "\",\n";
        j += "      \"category\": \"" + jsonEscape(iss.category) + "\",\n";
        j += "      \"severity\": \"" + jsonEscape(iss.severity) + "\",\n";
        j += "      \"source\": \"" + jsonEscape(iss.sourceKind) + "\",\n";
        j += "      \"source_id\": \"" + jsonEscape(iss.sourceId) + "\",\n";
        j += "      \"source_version\": \"" + jsonEscape(iss.sourceVersion) +
             "\",\n";
        j += "      \"anchor\": {\n";
        j += "        \"part\": \"" + jsonEscape(iss.anchor.part) + "\",\n";
        j += "        \"block_id\": \"" + jsonEscape(iss.anchor.blockId) +
             "\",\n";
        j += "        \"start_cp\": " + std::to_string(iss.anchor.span.startCp) +
             ",\n";
        j += "        \"end_cp\": " + std::to_string(iss.anchor.span.endCp) +
             "\n";
        j += "      },\n";
        const char* fkStr = (iss.fixKind == FixKind::Delete) ? "delete"
                          : (iss.fixKind == FixKind::ReviewOnly) ? "review_only"
                          : "replace";
        j += "      \"original\": \"" + jsonEscape(iss.original) + "\",\n";
        j += "      \"fix_kind\": \"" + std::string(fkStr) + "\",\n";
        j += "      \"suggestion\": \"" + jsonEscape(iss.suggestion) + "\",\n";
        j += "      \"advisory_hint\": \"" + jsonEscape(iss.advisoryHint) + "\",\n";
        j += "      \"explanation\": \"" + jsonEscape(iss.explanation) + "\",\n";
        j += "      \"evidence\": \"" + jsonEscape(iss.evidence) + "\",\n";
        const auto state = meta.reviewStates.find(iss.id);
        j += "      \"review_state\": \"" + jsonEscape(state == meta.reviewStates.end() ? "pending" : state->second) + "\",\n";
        j += "      \"apply_supported\": " +
             std::string(isApplySupported(snap, iss) ? "true" : "false") + "\n";
        j += "    }" + std::string(i + 1 < issues.size() ? "," : "") + "\n";
    }
    j += "  ]\n";
    j += "}\n";
    return j;
}

bool writeJsonReport(const ReportMeta& meta, const DocumentSnapshot& snap,
                     const std::vector<Issue>& issues,
                     const std::string& outputPath) {
    const std::string text = renderJsonReport(meta, snap, issues);
    QFile f(QString::fromStdString(outputPath));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    // renderJsonReport 输出即 UTF-8；直接以字节写出，避免 QTextStream 编码歧义。
    const QByteArray bytes(text.data(), static_cast<qsizetype>(text.size()));
    const qint64 written = f.write(bytes);
    f.close();
    return written == bytes.size();
}

}  // namespace proofreader::exporter
