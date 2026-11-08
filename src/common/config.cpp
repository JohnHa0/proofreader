#include "common/config.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
namespace proofreader {
AppConfig AppConfig::defaults() { return AppConfig{}; }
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
