// OnnxCscBackend 骨架实现（implement.md §P5.1 / T8）。
// 完全离线：只读取本地模型包；失败给可读原因，绝不伪造模型结果。
#include "inference/onnxBackend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <sstream>

namespace proofreader {

bool OnnxCscBackend::onnxRuntimeCompiled() const {
#if defined(PROOF_WITH_ONNX)
    return true;
#else
    return false;
#endif
}

void OnnxCscBackend::init(const std::string& modelPackDir) {
    if (modelPackDir.empty()) {
        available_ = false;
        unavailableReason_ =
            "未配置模型包目录（可通过 PROOF_MODEL_PACK_DIR 或构造参数指定）";
        return;
    }

    // 读取 manifest.json。
    const QString manifestPath =
        QDir(QString::fromStdString(modelPackDir)).filePath("manifest.json");
    if (!QFileInfo::exists(manifestPath)) {
        available_ = false;
        unavailableReason_ = "模型包缺少 manifest.json：" + modelPackDir;
        return;
    }
    QFile f(manifestPath);
    if (!f.open(QIODevice::ReadOnly)) {
        available_ = false;
        unavailableReason_ = "manifest.json 不可读：" + modelPackDir;
        return;
    }
    const std::string json = f.readAll().toStdString();

    std::string parseErr;
    if (!loadModelManifest(json, manifest_, parseErr)) {
        available_ = false;
        unavailableReason_ = "manifest 校验失败：" + parseErr;
        return;
    }

    // 校验清单 + 模型文件（哈希/兼容/存在性）。
    validation_ =
        validateModelPack(modelPackDir, manifest_, onnxRuntimeCompiled());
    if (validation_.ok) {
        available_ = true;
        unavailableReason_.clear();
    } else {
        available_ = false;
        std::ostringstream oss;
        for (size_t i = 0; i < validation_.problems.size(); ++i) {
            if (i) oss << "；";
            oss << validation_.problems[i];
        }
        unavailableReason_ = oss.str();
    }
}

OnnxCscBackend::OnnxCscBackend(const std::string& modelPackDir) {
    init(modelPackDir);
}

}  // namespace proofreader
