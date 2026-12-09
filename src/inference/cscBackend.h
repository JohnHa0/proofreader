#pragma once
// 多后端模型工厂（v0.6.0）：
//   - 默认主引擎：OnnxCscBackend（hfl/rbt3、albert-tiny-chinese、macbert4csc INT8）
//   - 扩展预留槽位：ElectraSuspectBackend / KenlmNgramBackend / GgufMicroLlmBackend
//   - 未配置或校验失败自动回退，完全离线。
#include "proofreader/api/types.h"
#include "inference/extensionBackends.h"
#include "inference/modelConfig.h"
#include "inference/nullCscBackend.h"
#include "inference/onnxBackend.h"

#include <memory>
#include <string>

namespace proofreader {

inline std::unique_ptr<ICscBackend> makeCscBackend(
    const std::string& modelPackDir,
    const OnnxRuntimeOptions& opts = OnnxRuntimeOptions{}) {
    if (modelPackDir.empty()) {
        return std::make_unique<NullCscBackend>();
    }
    return std::make_unique<OnnxCscBackend>(modelPackDir, opts);
}

inline std::unique_ptr<ICscBackend> makeConfiguredModelBackend(const ModelRuntimeConfig& cfg) {
    if (!cfg.enabled) {
        return std::make_unique<NullCscBackend>();
    }
    auto findExtSlot = [&](const char* slotId) -> const ModelExtensionSlot* {
        for (const auto& s : cfg.extensionSlots) {
            if (s.slotId == slotId) return &s;
        }
        return nullptr;
    };

    switch (cfg.activeBackend) {
        case ModelBackendKind::OnnxElectraDetector: {
            const auto* s = findExtSlot("onnx_electra");
            return std::make_unique<ElectraSuspectBackend>(
                s ? s->packDir : "", s ? s->extraParam : "");
        }
        case ModelBackendKind::KenlmNgram: {
            const auto* s = findExtSlot("kenlm_ngram");
            return std::make_unique<KenlmNgramBackend>(
                s ? s->packDir : "", s ? s->extraParam : "");
        }
        case ModelBackendKind::GgufMicroLlm: {
            const auto* s = findExtSlot("gguf_llm");
            return std::make_unique<GgufMicroLlmBackend>(
                s ? s->packDir : "", s ? s->extraParam : "");
        }
        case ModelBackendKind::OnnxCscEncoder:
        default: {
            OnnxRuntimeOptions opts;
            opts.threads = cfg.threads;
            opts.minConfidence = cfg.minConfidence;
            opts.requireConfusionSet = cfg.requireConfusionSet;
            opts.inferenceStrategy = cfg.inferenceStrategy;
            opts.accuracyProfile = cfg.accuracyProfile;
            opts.allowContextRescue = cfg.contextReviewEnabled && !resolveContextModelPack(cfg).empty();
            return makeCscBackend(cfg.modelPackDir, opts);
        }
    }
}

}  // namespace proofreader
