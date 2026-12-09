#include "inference/modelConfig.h"
#include "inference/modelManifest.h"

#include <QCoreApplication>
#include "export/exportCommon.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>

#include <cstdio>

namespace proofreader {

std::string resolveContextModelPack(const ModelRuntimeConfig& config) {
    if (!config.contextReviewEnabled) return {};
    if (!config.contextPackDir.empty()) return config.contextPackDir;
    QFile file(QDir(QString::fromStdString(config.modelPackDir)).filePath("manifest.json"));
    ModelManifest manifest;
    std::string error;
    if (!file.open(QIODevice::ReadOnly) || !loadModelManifest(file.readAll().toStdString(), manifest, error) || manifest.contextPack.empty()) return {};
    QDir directory(QString::fromStdString(config.modelPackDir));
    directory.cdUp();
    const QString candidate = directory.filePath(QString::fromStdString(manifest.contextPack));
    if (!QFileInfo::exists(QDir(candidate).filePath("manifest.json"))) return {};
    return candidate.toStdString();
}

std::string modelResourceFingerprint(const ModelRuntimeConfig& config) {
    const std::string resolvedCtxDir = resolveContextModelPack(config);
    QJsonArray signature{config.enabled, static_cast<int>(config.activeBackend), config.threads, config.minConfidence,
        config.requireConfusionSet, config.suspectOnly, QString::fromStdString(config.inferenceStrategy),
        QString::fromStdString(config.accuracyProfile),
        config.contextReviewEnabled, QString::fromStdString(config.contextPackDir),
        QString::fromStdString(resolvedCtxDir),
        QString::fromStdString(config.ortLibraryPath), QString::fromStdString(config.modelPackDir)};
    auto appendPackSignature = [&](const std::string& dirPath) {
        if (dirPath.empty()) return;
        const QDir directory(QString::fromStdString(dirPath));
        for (const auto& entry : directory.entryInfoList(QDir::Files, QDir::Name)) {
            signature.append(entry.fileName());
            signature.append(entry.size());
            signature.append(entry.lastModified().toMSecsSinceEpoch());
            // Hash small manifests, tokenizer and confusion dictionaries; weights are
            // hash-validated when a changed resource causes a new backend to load.
            if (entry.suffix() != "onnx") {
                signature.append(QString::fromStdString(
                    exporter::fileSha256Hex(entry.absoluteFilePath().toStdString())));
            }
        }
    };
    appendPackSignature(config.modelPackDir);
    if (!resolvedCtxDir.empty() && resolvedCtxDir != config.modelPackDir) {
        appendPackSignature(resolvedCtxDir);
    }
    for (const auto& slot : config.extensionSlots) {
        signature.append(QString::fromStdString(slot.slotId)); signature.append(slot.enabled);
        signature.append(QString::fromStdString(slot.packDir)); signature.append(QString::fromStdString(slot.extraParam));
    }
    return exporter::sha256Hex(QJsonDocument(signature).toJson(QJsonDocument::Compact).toStdString());
}

std::string backendKindToId(ModelBackendKind k) {
    switch (k) {
        case ModelBackendKind::OnnxCscEncoder: return "onnx_csc";
        case ModelBackendKind::OnnxElectraDetector: return "onnx_electra";
        case ModelBackendKind::KenlmNgram: return "kenlm_ngram";
        case ModelBackendKind::GgufMicroLlm: return "gguf_llm";
    }
    return "onnx_csc";
}

ModelBackendKind backendKindFromId(const std::string& id) {
    if (id == "onnx_electra") return ModelBackendKind::OnnxElectraDetector;
    if (id == "kenlm_ngram") return ModelBackendKind::KenlmNgram;
    if (id == "gguf_llm") return ModelBackendKind::GgufMicroLlm;
    return ModelBackendKind::OnnxCscEncoder;
}

ModelRuntimeConfig ModelRuntimeConfig::defaults() {
    ModelRuntimeConfig c;
    c.enabled = true;
    c.activeBackend = ModelBackendKind::OnnxCscEncoder;
    c.threads = 2;
    c.minConfidence = 0.85;
    c.requireConfusionSet = true;
    c.inferenceStrategy = "auto";
    c.extensionSlots = {
        {"onnx_electra", "扩展槽位 A：ELECTRA-Small 疑似错漏片段检测接口（预留）", false, "", "suspect_threshold=0.75"},
        {"kenlm_ngram", "扩展槽位 B：KenLM 量化 N-gram 统计语言模型接口（预留）", false, "", "ppl_margin=4.0"},
        {"gguf_llm", "扩展槽位 C：GGUF 微型指令局部语病复核接口（预留）", false, "", "ctx=512,max_diff=4"},
    };
    return c;
}

ModelRuntimeConfig ModelRuntimeConfig::loadFromFile(const std::string& jsonPath) {
    ModelRuntimeConfig cfg = defaults();
    if (jsonPath.empty() || !QFileInfo::exists(QString::fromStdString(jsonPath))) {
        return cfg;
    }
    QFile f(QString::fromStdString(jsonPath));
    if (!f.open(QIODevice::ReadOnly)) return cfg;

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return cfg;

    const QJsonObject o = doc.object();
    cfg.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    cfg.activeBackend = backendKindFromId(
        o.value(QStringLiteral("active_backend")).toString(QStringLiteral("onnx_csc")).toStdString());
    cfg.modelPackDir = o.value(QStringLiteral("model_pack_path")).toString().trimmed().toStdString();
    cfg.ortLibraryPath = o.value(QStringLiteral("ort_library_path")).toString().trimmed().toStdString();
    cfg.threads = o.value(QStringLiteral("threads")).toInt(2);
    if (cfg.threads < 1) cfg.threads = 1;
    if (cfg.threads > 16) cfg.threads = 16;
    cfg.minConfidence = o.value(QStringLiteral("min_confidence")).toDouble(0.85);
    if (cfg.minConfidence < 0.50) cfg.minConfidence = 0.50;
    if (cfg.minConfidence > 0.99) cfg.minConfidence = 0.99;
    cfg.suspectOnly = o.value("suspect_only").toBool(false);
    cfg.contextReviewEnabled = o.value("context_review_enabled").toBool(true);
    cfg.contextPackDir = o.value("context_pack_path").toString().trimmed().toStdString();
    cfg.requireConfusionSet = o.value(QStringLiteral("require_confusion_set")).toBool(true);
    cfg.inferenceStrategy = o.value(QStringLiteral("inference_strategy"))
                                .toString(QStringLiteral("auto"))
                                .toStdString();
    cfg.accuracyProfile = o.value(QStringLiteral("accuracy_profile"))
                              .toString(QStringLiteral("balanced"))
                              .toStdString();
    if (cfg.accuracyProfile != "precision_guard" &&
        cfg.accuracyProfile != "balanced" &&
        cfg.accuracyProfile != "recall_explore") {
        cfg.accuracyProfile = "balanced";
    }

    if (o.contains(QStringLiteral("extension_slots")) && o.value(QStringLiteral("extension_slots")).isArray()) {
        const QJsonArray arr = o.value(QStringLiteral("extension_slots")).toArray();
        for (const QJsonValue& v : arr) {
            if (!v.isObject()) continue;
            const QJsonObject so = v.toObject();
            const std::string sid = so.value(QStringLiteral("slot_id")).toString().toStdString();
            for (auto& dst : cfg.extensionSlots) {
                if (dst.slotId == sid) {
                    dst.enabled = so.value(QStringLiteral("enabled")).toBool(false);
                    dst.packDir = so.value(QStringLiteral("pack_dir")).toString().trimmed().toStdString();
                    const QString ep = so.value(QStringLiteral("extra_param")).toString();
                    if (!ep.isEmpty()) dst.extraParam = ep.toStdString();
                    break;
                }
            }
        }
    }
    return cfg;
}

bool ModelRuntimeConfig::saveToFile(const std::string& jsonPath, std::string* errorOut) const {
    if (jsonPath.empty()) {
        if (errorOut) *errorOut = "模型配置文件路径为空";
        return false;
    }
    const QString qpath = QString::fromStdString(jsonPath);
    const QDir dir = QFileInfo(qpath).absoluteDir();
    if (!dir.mkpath(".")) {
        if (errorOut) *errorOut = "无法创建配置目录：" + dir.absolutePath().toStdString();
        return false;
    }

    QJsonObject o;
    o.insert(QStringLiteral("schema"), QStringLiteral("proofreader-model-config-v2"));
    o.insert(QStringLiteral("enabled"), enabled);
    o.insert(QStringLiteral("active_backend"), QString::fromStdString(backendKindToId(activeBackend)));
    o.insert(QStringLiteral("model_pack_path"), QString::fromStdString(modelPackDir));
    o.insert(QStringLiteral("ort_library_path"), QString::fromStdString(ortLibraryPath));
    o.insert(QStringLiteral("threads"), threads);
    o.insert(QStringLiteral("min_confidence"), minConfidence);
    o.insert("suspect_only", suspectOnly);
    o.insert("context_review_enabled", contextReviewEnabled);
    o.insert("context_pack_path", QString::fromStdString(contextPackDir));
    o.insert(QStringLiteral("require_confusion_set"), requireConfusionSet);
    o.insert(QStringLiteral("inference_strategy"), QString::fromStdString(inferenceStrategy));
    o.insert(QStringLiteral("accuracy_profile"), QString::fromStdString(accuracyProfile));

    QJsonArray slotsArr;
    for (const auto& s : extensionSlots) {
        QJsonObject so;
        so.insert(QStringLiteral("slot_id"), QString::fromStdString(s.slotId));
        so.insert(QStringLiteral("display_name"), QString::fromStdString(s.displayName));
        so.insert(QStringLiteral("enabled"), s.enabled);
        so.insert(QStringLiteral("pack_dir"), QString::fromStdString(s.packDir));
        so.insert(QStringLiteral("extra_param"), QString::fromStdString(s.extraParam));
        slotsArr.append(so);
    }
    o.insert(QStringLiteral("extension_slots"), slotsArr);

    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Indented);
    QSaveFile f(qpath);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString().toStdString();
        return false;
    }
    return true;
}

std::vector<DiscoveredModelPack> discoverLocalModelPacks() {
    std::vector<DiscoveredModelPack> found;
    QStringList roots;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        roots << QDir(appDir).filePath("models")
              << QDir(appDir).filePath("../share/proofreader/models")
              << QDir(appDir).filePath("../../models");
    }
    roots << QDir::current().filePath("models");

    auto addIfValid = [&](const QString& candDir) {
        const QString mpath = QDir(candDir).filePath(QStringLiteral("manifest.json"));
        if (!QFileInfo::exists(mpath)) return;
        const std::string canon = QFileInfo(candDir).canonicalFilePath().toStdString();
        if (canon.empty()) return;
        for (const auto& ex : found) {
            if (ex.path == canon) return;
        }
        ModelManifest manifest;
        std::string error;
        QFile mf(mpath);
        if (!mf.open(QIODevice::ReadOnly) || !loadModelManifest(mf.readAll().toStdString(), manifest, error)) return;
        const QString id = QString::fromStdString(manifest.id);
        double sizeMb = 0.0;
        const QFileInfo onnxFi(QDir(candDir).filePath(QString::fromStdString(manifest.modelFile)));
        if (!onnxFi.exists() || !QFileInfo::exists(QDir(candDir).filePath("vocab.txt"))) return;
        sizeMb = onnxFi.size() / (1024.0 * 1024.0);
        const QString kind = manifest.normalization == "mlm_mask_verify" ? "预训练·掩码复核" : "CSC·单遍纠错";
        const auto label = QString("%1 (%2 MiB, %3%4)").arg(id).arg(sizeMb, 0, 'f', 1).arg(kind)
            .arg(manifest.releaseStatus == "experimental" ? "·实验模型" : "");
        found.push_back({id.toStdString(), canon, label.toStdString(), manifest.normalization});
    };

    static const char* kPreferredNames[] = {
        "albert-tiny-csc-int8",
        "rbt3-csc-int8",
        "rbt3-csc-distilled-int8",
        "albert-tiny-csc-distilled-int8",
        "macbert4csc-int8",
        "csc-default"
    };

    for (const QString& r : roots) {
        const QDir rootDir(r);
        if (!rootDir.exists()) continue;
        for (const char* sub : kPreferredNames) {
            addIfValid(rootDir.filePath(QString::fromUtf8(sub)));
        }
        const QStringList subDirs = rootDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString& sub : subDirs) {
            addIfValid(rootDir.filePath(sub));
        }
    }
    return found;
}

namespace {
std::string autoDiscoverLocalModelPack() {
    const auto packs = discoverLocalModelPacks();
    // Base MLMs remain manually selectable; their presence alone does not
    // silently turn an experimental language model into the default corrector.
    for (const auto& pack : packs) if (pack.strategy != "mlm_mask_verify") return pack.path;
    return {};
}
}  // namespace

ModelRuntimeConfig resolveActiveModelConfig(const std::string& userConfigPath) {
    const bool hasExplicitFile =
        !userConfigPath.empty() && QFileInfo::exists(QString::fromStdString(userConfigPath));
    ModelRuntimeConfig cfg = ModelRuntimeConfig::loadFromFile(userConfigPath);
    if (hasExplicitFile && !cfg.enabled) {
        cfg.modelPackDir.clear();
        return cfg;
    }
    if (cfg.modelPackDir.empty()) {
        const QByteArray envPack = qgetenv("PROOF_MODEL_PACK_DIR");
        if (!envPack.isEmpty()) {
            cfg.modelPackDir = QString::fromUtf8(envPack).trimmed().toStdString();
        }
    }
    if (cfg.modelPackDir.empty() && !hasExplicitFile) {
        cfg.modelPackDir = autoDiscoverLocalModelPack();
    }
    if (cfg.ortLibraryPath.empty()) {
        const QByteArray envOrt = qgetenv("PROOF_ORT_LIB");
        if (!envOrt.isEmpty()) {
            cfg.ortLibraryPath = QString::fromUtf8(envOrt).trimmed().toStdString();
        }
    }
    return cfg;
}

}  // namespace proofreader
