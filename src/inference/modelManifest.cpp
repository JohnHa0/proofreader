// ModelManifest 加载与校验（implement.md §P5.1 / T8）。
// 完全离线：只读取本地文件；失败给出可读原因，绝不伪造模型结果。
#include "inference/modelManifest.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <cctype>

namespace proofreader {

namespace {

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string getString(const QJsonObject& o, const char* key,
                      const std::string& def = "") {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isString() ? v.toString().toStdString() : def;
}

int getInt(const QJsonObject& o, const char* key, int def) {
    const QJsonValue v = o.value(QString::fromUtf8(key));
    return v.isDouble() ? static_cast<int>(v.toDouble()) : def;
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

// 读取整文件字节；失败返回 false。
bool readFileBytes(const QString& path, std::string* out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray data = f.readAll();
    out->assign(data.constData(), static_cast<size_t>(data.size()));
    return true;
}

// 文件 SHA256（hex 小写）；读取失败返回空串。
std::string fileSha256Hex(const std::string& path) {
    std::string bytes;
    if (!readFileBytes(QString::fromStdString(path), &bytes)) return std::string();
    return QCryptographicHash::hash(
               QString::fromStdString(bytes).toUtf8(),
               QCryptographicHash::Sha256)
        .toHex()
        .toStdString();
}

}  // namespace

bool loadModelManifest(const std::string& jsonText, ModelManifest& out,
                       std::string& error) {
    out = ModelManifest{};
    const QJsonDocument doc =
        QJsonDocument::fromJson(QString::fromStdString(jsonText).toUtf8());
    if (!doc.isObject()) {
        error = "manifest.json 解析失败：不是 JSON 对象";
        return false;
    }
    const QJsonObject o = doc.object();
    out.id = getString(o, "id");
    out.version = getString(o, "version");
    out.runtime = toLower(getString(o, "runtime"));
    out.format = toLower(getString(o, "format"));
    out.opset = getInt(o, "opset", 0);
    out.maxTokens = getInt(o, "max_tokens", 0);
    out.inputNames = getStringArray(o, "input_names");
    out.outputNames = getStringArray(o, "output_names");
    out.tokenizerType = getString(o, "tokenizer_type");
    out.normalization = getString(o, "normalization");
    out.sha256 = toLower(getString(o, "sha256"));
    const std::string mf = getString(o, "model_file");
    if (!mf.empty()) out.modelFile = mf;
    if (out.modelFile.empty()) out.modelFile = "model.onnx";

    // 必填字段校验（P5.1 至少包含字段）。
    if (out.id.empty()) { error = "manifest 缺少 id"; return false; }
    if (out.version.empty()) { error = "manifest 缺少 version"; return false; }
    if (out.runtime.empty()) { error = "manifest 缺少 runtime"; return false; }
    if (out.format.empty()) { error = "manifest 缺少 format"; return false; }
    if (out.opset <= 0) { error = "manifest.opset 非法（需 >0）"; return false; }
    if (out.maxTokens <= 0) { error = "manifest.max_tokens 非法（需 >0）"; return false; }
    if (out.inputNames.empty()) { error = "manifest 缺少 input_names"; return false; }
    if (out.outputNames.empty()) { error = "manifest 缺少 output_names"; return false; }
    if (out.tokenizerType.empty()) { error = "manifest 缺少 tokenizer_type"; return false; }
    if (out.sha256.empty()) { error = "manifest 缺少 sha256"; return false; }
    return true;
}

ManifestValidation validateModelPack(const std::string& modelPackDir,
                                     const ModelManifest& manifest,
                                     bool onnxRuntimeCompiled) {
    ManifestValidation v;
    // 1) 运行时/格式兼容性（当前仅接受 onnx 运行时；其它视为不兼容）。
    if (manifest.runtime != "onnx" && manifest.runtime != "onnxruntime") {
        v.problems.push_back("不支持的 runtime：" + manifest.runtime);
    }
    if (manifest.format != "onnx") {
        v.problems.push_back("不支持的模型格式：" + manifest.format);
    }
    if (!onnxRuntimeCompiled) {
        v.problems.push_back("ONNX Runtime 未编译（-DPROOF_WITH_ONNX=OFF）");
    }

    // 2) 模型文件存在性与 SHA256（即使兼容性不满足也继续检查，便于完整展示原因）。
    const QString dir = QString::fromStdString(modelPackDir);
    const QString modelPath = QDir(dir).filePath(QString::fromStdString(manifest.modelFile));
    if (!QFileInfo::exists(modelPath)) {
        v.problems.push_back("模型文件不存在：" + manifest.modelFile);
    } else {
        const std::string actual = fileSha256Hex(modelPath.toStdString());
        if (actual.empty()) {
            v.problems.push_back("模型文件不可读：" + manifest.modelFile);
        } else if (toLower(actual) != toLower(manifest.sha256)) {
            v.problems.push_back("SHA256 不匹配：" + manifest.modelFile +
                                 "（期望 " + manifest.sha256 + "，实际 " + actual + "）");
        }
    }

    v.ok = v.problems.empty();
    return v;
}

}  // namespace proofreader
