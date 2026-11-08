// 规则包加载器（implement.md §P2.1）
#include "ruleMetadata.h"
#include "builtinRulesJson.inc"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <cstdlib>

namespace proofreader::rules {

const char* builtInRulesJson() { return kBuiltInRulesJson; }

namespace {

bool readWholeFile(const QString& path, std::string* out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    out->assign(f.readAll().constData(), static_cast<size_t>(f.size()));
    return true;
}

std::string getString(const QJsonObject& o, const char* key,
                      const std::string& def = "") {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isString() ? v.toString().toStdString() : def;
}

std::vector<std::string> getStringArray(const QJsonObject& o, const char* key) {
    std::vector<std::string> out;
    const QJsonValue v = o.value(QString::fromUtf8(key));
    if (v.isArray()) {
        for (const QJsonValue& e : v.toArray())
            if (e.isString()) out.push_back(e.toString().toStdString());
    }
    return out;
}

bool getBool(const QJsonObject& o, const char* key, bool def) {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isBool() ? v.toBool() : def;
}

}  // namespace

bool Rule::appliesToDocType(const std::string& docType) const {
    for (const auto& d : documentTypes)
        if (d == "all" || d == docType) return true;
    return false;
}

bool Rule::appliesToScope(const std::string& blockRole) const {
    for (const auto& s : scope)
        if (s == "all" || s == blockRole) return true;
    return false;
}

RulePack loadRulePack(const std::string& jsonText) {
    RulePack pack;
    const QJsonDocument doc =
        QJsonDocument::fromJson(QString::fromStdString(jsonText).toUtf8());
    if (!doc.isObject()) {
        pack.warnings.push_back("规则包 JSON 解析失败：不是对象");
        return pack;
    }
    const QJsonObject root = doc.object();
    pack.packageVersion = getString(root, "package_version");
    const QJsonValue rulesVal = root.value("rules");
    if (!rulesVal.isArray()) {
        pack.warnings.push_back("规则包缺少 rules 数组，未加载任何规则");
        return pack;
    }
    int idx = 0;
    for (const QJsonValue& rv : rulesVal.toArray()) {
        ++idx;
        if (!rv.isObject()) {
            pack.warnings.push_back("跳过无效规则 #" + std::to_string(idx) + "：不是对象");
            continue;
        }
        const QJsonObject o = rv.toObject();
        Rule r;
        r.ruleId = getString(o, "rule_id");
        r.version = getString(o, "version");
        r.category = getString(o, "category");
        r.severity = getString(o, "severity");
        r.detector = getString(o, "detector");
        r.sourceType = getString(o, "source_type", "product-rule");
        r.sourceTitle = getString(o, "source_title");
        r.sourceClause = getString(o, "source_clause");
        r.effectiveFrom = getString(o, "effective_from");
        r.effectiveTo = getString(o, "effective_to");
        r.autofixSafe = getBool(o, "autofix_safe", false);
        r.enabled = getBool(o, "enabled", true);
        r.documentTypes = getStringArray(o, "document_types");
        if (r.documentTypes.empty()) r.documentTypes.push_back("all");
        r.scope = getStringArray(o, "scope");
        if (r.scope.empty()) r.scope.push_back("all");
        // 必填字段校验：缺任一即跳过（不崩溃）
        std::string reason;
        if (r.ruleId.empty()) reason = "缺少 rule_id";
        else if (r.detector.empty()) reason = "缺少 detector";
        else if (r.version.empty()) reason = "缺少 version";
        else if (r.category.empty()) reason = "缺少 category";
        else if (r.severity != "error" && r.severity != "warning" &&
                 r.severity != "suggestion")
            reason = "severity 非法（需 error/warning/suggestion）";
        if (!reason.empty()) {
            pack.warnings.push_back("跳过无效规则 " +
                                    (r.ruleId.empty() ? std::to_string(idx) : r.ruleId) +
                                    "：" + reason);
            continue;
        }
        pack.rules.push_back(std::move(r));
    }
    return pack;
}

std::string resolveRulesJson(const std::string& explicitPath,
                             std::vector<std::string>& warnings) {
    auto tryRead = [&](const QString& path, const std::string& label) -> std::string {
        std::string text;
        if (readWholeFile(path, &text)) {
            warnings.push_back("规则包来源：" + label);
            return text;
        }
        return std::string();
    };
    if (!explicitPath.empty()) {
        std::string text = tryRead(QString::fromStdString(explicitPath),
                                   "显式路径 " + explicitPath);
        if (!text.empty()) return text;
        warnings.push_back("显式规则包不可读：" + explicitPath + "，回退内置规则包");
    }
    if (const char* env = std::getenv("PROOFREADER_RULES_DIR")) {
        std::string text =
            tryRead(QDir(QString::fromUtf8(env)).filePath("builtin_rules.json"),
                    "PROOFREADER_RULES_DIR=" + std::string(env));
        if (!text.empty()) return text;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        std::string text = tryRead(QDir(appDir).filePath("builtin_rules.json"),
                                   "可执行目录 builtin_rules.json");
        if (!text.empty()) return text;
    }
    warnings.push_back("未找到外部规则包，使用内置规则包");
    return builtInRulesJson();
}

}  // namespace proofreader::rules
