#pragma once
// 预留模型扩展槽位契约、清单校验与后端骨架（v0.8.0）：
//   - ElectraSuspectBackend : ~13MB ELECTRA-Small 疑似错漏字片段判别器（onnx_electra）
//   - KenlmNgramBackend     : 8~25MB KenLM 量化 N-gram 统计语言模型（kenlm_ngram）
//   - GgufMicroLlmBackend   : ~360MB Qwen3-0.6B/0.5B GGUF 局部 Diff 语病模型（gguf_llm）
// 全部统一遵循 ICscBackend 契约；支持对预登记扩展模型包执行离线 manifest.json + SHA-256 完整性预检，
// 在对应原生推理运行时接入前 available() 诚实返回 false 并平滑回退，绝不伪造校审结果。
#include "proofreader/api/types.h"
#include "export/exportCommon.h"
#include "inference/modelConfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace proofreader {

struct ExtensionSlotStatus {
    std::string slotId;
    std::string expectedRuntime;
    std::string expectedFormat;
    std::string defaultModelFile;
    bool configured = false;
    bool manifestValid = false;
    bool runtimeLinked = false;
    std::string modelId;
    std::string modelVersion;
    std::string summary;
};

inline ExtensionSlotStatus inspectExtensionSlotPack(const std::string& slotId,
                                                    const std::string& packDir) {
    ExtensionSlotStatus st;
    st.slotId = slotId;
    if (slotId == "onnx_electra") {
        st.expectedRuntime = "onnx_electra";
        st.expectedFormat = "onnx";
        st.defaultModelFile = "model.onnx";
    } else if (slotId == "kenlm_ngram") {
        st.expectedRuntime = "kenlm";
        st.expectedFormat = "klm";
        st.defaultModelFile = "lm.klm";
    } else {
        st.expectedRuntime = "gguf";
        st.expectedFormat = "gguf";
        st.defaultModelFile = "model.gguf";
    }

    if (packDir.empty()) {
        st.configured = false;
        st.summary = "未配置本地扩展包目录（可预先登记包含 manifest.json 与 " +
                     st.defaultModelFile + " 的目录，当前运行时未启用）";
        return st;
    }

    st.configured = true;
    const QDir dir(QString::fromStdString(packDir));
    if (!dir.exists()) {
        st.summary = "扩展模型包目录不存在：" + packDir;
        return st;
    }

    const QString mPath = dir.filePath(QStringLiteral("manifest.json"));
    if (!QFileInfo::exists(mPath)) {
        st.summary = "扩展模型包缺少 manifest.json：" + packDir;
        return st;
    }

    QFile mf(mPath);
    if (!mf.open(QIODevice::ReadOnly)) {
        st.summary = "无法读取扩展模型包 manifest.json：" + packDir;
        return st;
    }

    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(mf.readAll(), &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        st.summary = "扩展 manifest.json 解析失败：不是合法 JSON 对象";
        return st;
    }

    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };

    const QJsonObject o = doc.object();
    st.modelId = o.value(QStringLiteral("id")).toString().trimmed().toStdString();
    st.modelVersion = o.value(QStringLiteral("version")).toString().trimmed().toStdString();
    const std::string runtime = lower(o.value(QStringLiteral("runtime")).toString().trimmed().toStdString());
    const std::string format = lower(o.value(QStringLiteral("format")).toString().trimmed().toStdString());
    const std::string sha = lower(o.value(QStringLiteral("sha256")).toString().trimmed().toStdString());
    std::string modelFile = o.value(QStringLiteral("model_file")).toString().trimmed().toStdString();
    if (modelFile.empty()) modelFile = st.defaultModelFile;

    if (st.modelId.empty() || st.modelVersion.empty() || runtime.empty() || format.empty() || sha.empty()) {
        st.summary = "扩展 manifest.json 缺少必填字段（需包含 id / version / runtime / format / sha256）";
        return st;
    }

    bool runtimeMatch = false;
    bool formatMatch = false;
    if (slotId == "onnx_electra") {
        runtimeMatch = (runtime == "onnx" || runtime == "onnxruntime" || runtime == "onnx_electra");
        formatMatch = (format == "onnx");
    } else if (slotId == "kenlm_ngram") {
        runtimeMatch = (runtime == "kenlm" || runtime == "kenlm_ngram");
        formatMatch = (format == "klm" || format == "kenlm" || format == "bin" || format == "arpa");
    } else if (slotId == "gguf_llm") {
        runtimeMatch = (runtime == "gguf" || runtime == "llamacpp" || runtime == "llama.cpp" || runtime == "gguf_llm");
        formatMatch = (format == "gguf");
    }

    if (!runtimeMatch || !formatMatch) {
        st.summary = "扩展包 runtime/format 与槽位不匹配（当前 " + runtime + "/" + format +
                     "，期望 " + st.expectedRuntime + "/" + st.expectedFormat + "）";
        return st;
    }

    const QString weightPath = dir.filePath(QString::fromStdString(modelFile));
    if (!QFileInfo::exists(weightPath)) {
        st.summary = "扩展权重文件不存在：" + modelFile;
        return st;
    }

    const std::string actualSha = lower(exporter::fileSha256Hex(weightPath.toStdString()));
    if (actualSha.empty() || actualSha != sha) {
        st.summary = "扩展权重 SHA-256 校验不匹配：" + modelFile;
        return st;
    }

    st.manifestValid = true;
    st.runtimeLinked = false;
    st.summary = "扩展包预校验通过（" + st.modelId + " v" + st.modelVersion +
                 "）；对应推理运行时暂未启用，校审时将安全保持主引擎/规则模式";
    return st;
}

class ElectraSuspectBackend final : public ICscBackend {
public:
    explicit ElectraSuspectBackend(const std::string& packDir, const std::string& param = "")
        : packDir_(packDir), param_(param), status_(inspectExtensionSlotPack("onnx_electra", packDir)) {}
    std::string backendName() const override { return "onnx_electra"; }
    std::string modelId() const override { return status_.modelId.empty() ? "onnx_electra" : status_.modelId; }
    std::string modelVersion() const override { return status_.modelVersion; }
    bool available() const override { return false; }
    std::string unavailableReason() const override { return status_.summary; }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }
    const ExtensionSlotStatus& slotStatus() const { return status_; }

private:
    std::string packDir_;
    std::string param_;
    ExtensionSlotStatus status_;
};

class KenlmNgramBackend final : public ICscBackend {
public:
    explicit KenlmNgramBackend(const std::string& packDir, const std::string& param = "")
        : packDir_(packDir), param_(param), status_(inspectExtensionSlotPack("kenlm_ngram", packDir)) {}
    std::string backendName() const override { return "kenlm_ngram"; }
    std::string modelId() const override { return status_.modelId.empty() ? "kenlm_ngram" : status_.modelId; }
    std::string modelVersion() const override { return status_.modelVersion; }
    bool available() const override { return false; }
    std::string unavailableReason() const override { return status_.summary; }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }
    const ExtensionSlotStatus& slotStatus() const { return status_; }

private:
    std::string packDir_;
    std::string param_;
    ExtensionSlotStatus status_;
};

class GgufMicroLlmBackend final : public ICscBackend {
public:
    explicit GgufMicroLlmBackend(const std::string& packDir, const std::string& param = "")
        : packDir_(packDir), param_(param), status_(inspectExtensionSlotPack("gguf_llm", packDir)) {}
    std::string backendName() const override { return "gguf_llm"; }
    std::string modelId() const override { return status_.modelId.empty() ? "gguf_llm" : status_.modelId; }
    std::string modelVersion() const override { return status_.modelVersion; }
    bool available() const override { return false; }
    std::string unavailableReason() const override { return status_.summary; }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }
    const ExtensionSlotStatus& slotStatus() const { return status_; }

private:
    std::string packDir_;
    std::string param_;
    ExtensionSlotStatus status_;
};

}  // namespace proofreader
