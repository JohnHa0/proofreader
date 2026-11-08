#pragma once
// 模型后端工厂（implement.md §P5.1 / T8）：程序只依赖 ICscBackend。
// 未配置模型包 → NullCscBackend（无模型、不造虚假结果）；
// 配置了模型包 → OnnxCscBackend（加载失败自动回退，见其 available()/unavailableReason()）。
// 完全离线。
#include "proofreader/api/types.h"
#include "inference/nullCscBackend.h"
#include "inference/onnxBackend.h"

#include <memory>
#include <string>

namespace proofreader {

// modelPackDir 为空 → NullCscBackend；否则 → OnnxCscBackend（自校验 + 自动回退）。
inline std::unique_ptr<ICscBackend> makeCscBackend(const std::string& modelPackDir) {
    if (modelPackDir.empty()) {
        return std::make_unique<NullCscBackend>();
    }
    return std::make_unique<OnnxCscBackend>(modelPackDir);
}

}  // namespace proofreader
