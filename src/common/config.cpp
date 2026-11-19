#include "common/config.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace proofreader {
AppConfig AppConfig::defaults() { return AppConfig{}; }

SecurityLimits AppConfig::securityLimits() const {
    SecurityLimits lim;
    lim.maxInputBytes = maxInputBytes;
    lim.maxUnzippedBytes = maxUnzippedBytes;
    lim.maxZipMembers = maxZipMembers;
    lim.maxCompressionRatio = maxCompressionRatio;
    return lim;
}

AppConfig AppConfig::resolve(const std::string& explicitPath) {
    if (!explicitPath.empty()) {
        auto cfg = load(explicitPath);
        if (!cfg.error) return cfg;
    }
    const QByteArray envCfg = qgetenv("PROOF_CONFIG");
    if (!envCfg.isEmpty()) {
        auto cfg = load(envCfg.constData());
        if (!cfg.error) return cfg;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString candidate = appDir + "/app.json";
    if (QFileInfo::exists(candidate)) {
        auto cfg = load(candidate.toStdString());
        if (!cfg.error) return cfg;
    }
    const QString defConfig = appDir + "/../config/app.default.json";
    if (QFileInfo::exists(defConfig)) {
        auto cfg = load(defConfig.toStdString());
        if (!cfg.error) return cfg;
    }
    return defaults();
}

AppConfig AppConfig::load(const std::string& jsonPath) {
    AppConfig cfg = defaults();
    QFile f(QString::fromStdString(jsonPath));
    if (!f.open(QIODevice::ReadOnly)) {
        cfg.error = "无法打开配置文件: " + jsonPath;
        return cfg;
    }
    QJsonParseError err{};
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        cfg.error = "配置 JSON 解析失败: " + QString::fromUtf8(err.errorString().toUtf8()).toStdString();
        return cfg;
    }
    QJsonObject o = doc.object();
    if (o.contains("rules_path")) cfg.rulesPath = o["rules_path"].toString().toStdString();
    if (o.contains("user_dictionary_path")) cfg.userDictionaryPath = o["user_dictionary_path"].toString().toStdString();
    if (o.contains("model_pack_path")) cfg.modelPackPath = o["model_pack_path"].toString().toStdString();
    if (o.contains("doc_type")) cfg.docType = o["doc_type"].toString().toStdString();
    if (o.contains("hunspell_enabled")) cfg.hunspellEnabled = o["hunspell_enabled"].toBool(true);
    if (o.contains("limits")) {
        QJsonObject l = o["limits"].toObject();
        if (l.contains("max_input_bytes")) cfg.maxInputBytes = l["max_input_bytes"].toDouble();
        if (l.contains("max_unzipped_bytes")) cfg.maxUnzippedBytes = l["max_unzipped_bytes"].toDouble();
        if (l.contains("max_zip_members")) cfg.maxZipMembers = l["max_zip_members"].toDouble();
        if (l.contains("max_compression_ratio")) cfg.maxCompressionRatio = l["max_compression_ratio"].toDouble();
    }
    return cfg;
}
}  // namespace proofreader
