#pragma once
// OnnxCscBackend 骨架（implement.md §P5.1 / T8）。
// 按 ModelManifest 校验本地模型包；ONNX Runtime 未编译或缺权重时
// available()==false 并给出诚实原因，由调用方自动回退规则模式。
// 绝不伪造错字结果；真实 CPU 推理（ORT Session）属 T9（当前 BLOCKED）。
#include "proofreader/api/types.h"
#include "inference/modelManifest.h"

#include <string>
#include <vector>

namespace proofreader {

class OnnxCscBackend final : public ICscBackend {
public:
    // modelPackDir 为空表示“未配置模型包”（回退规则模式）。
    explicit OnnxCscBackend(const std::string& modelPackDir);

    std::string backendName() const override { return "onnx"; }
    bool available() const override { return available_; }
    std::string unavailableReason() const override { return unavailableReason_; }
    // 骨架阶段不产生任何候选；即便 available_ 为 true（未来 ORT 构建）也在此实现推理。
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }

    // 供测试/诊断：加载得到的清单与校验问题（诚实暴露）。
    const ModelManifest& manifest() const { return manifest_; }
    const ManifestValidation& validation() const { return validation_; }

private:
    void init(const std::string& modelPackDir);
    bool onnxRuntimeCompiled() const;

    ModelManifest manifest_{};
    ManifestValidation validation_{};
    bool available_ = false;
    std::string unavailableReason_;
};

}  // namespace proofreader
