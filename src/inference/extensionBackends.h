#pragma once
// 预留模型扩展槽位后端接口实现（v0.6.0）：
//   - ElectraSuspectBackend : ~13MB ELECTRA-Small 疑似错漏字片段判别器（onnx_electra）
//   - KenlmNgramBackend     : 8~25MB KenLM 量化 N-gram 统计语言模型（kenlm_ngram）
//   - GgufMicroLlmBackend   : ~360MB Qwen3-0.6B/0.5B GGUF 局部 Diff 语病模型（gguf_llm）
// 全部统一遵循 ICscBackend 契约，未安装对应包或运行库时诚实返回 unavailableReason() 并平滑回退。
#include "proofreader/api/types.h"
#include "inference/modelConfig.h"

#include <QDir>
#include <QFileInfo>
#include <string>
#include <vector>

namespace proofreader {

class ElectraSuspectBackend final : public ICscBackend {
public:
    explicit ElectraSuspectBackend(const std::string& packDir, const std::string& param = "")
        : packDir_(packDir), param_(param) {
        if (packDir_.empty()) {
            reason_ = "未配置 ELECTRA-Small 疑似判错模型包目录";
        } else if (!QFileInfo::exists(QDir(QString::fromStdString(packDir_)).filePath("manifest.json"))) {
            reason_ = "ELECTRA 模型包目录缺少 manifest.json：" + packDir_;
        } else {
            reason_ = "ELECTRA 疑似片段判别扩展接口已预留（当前主推使用 ONNX CSC 编码器槽位）";
        }
    }
    std::string backendName() const override { return "onnx_electra"; }
    bool available() const override { return false; }
    std::string unavailableReason() const override { return reason_; }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }

private:
    std::string packDir_;
    std::string param_;
    std::string reason_;
};

class KenlmNgramBackend final : public ICscBackend {
public:
    explicit KenlmNgramBackend(const std::string& packDir, const std::string& param = "")
        : packDir_(packDir), param_(param) {
        if (packDir_.empty()) {
            reason_ = "未配置 KenLM 统计语言模型包目录（需包含 lm.klm / lm.bin 与 confusion.txt）";
        } else {
            reason_ = "KenLM 统计语言模型扩展接口已预留（待链接 libkenlm 运行时后激活）";
        }
    }
    std::string backendName() const override { return "kenlm_ngram"; }
    bool available() const override { return false; }
    std::string unavailableReason() const override { return reason_; }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }

private:
    std::string packDir_;
    std::string param_;
    std::string reason_;
};

class GgufMicroLlmBackend final : public ICscBackend {
public:
    explicit GgufMicroLlmBackend(const std::string& packDir, const std::string& param = "")
        : packDir_(packDir), param_(param) {
        if (packDir_.empty()) {
            reason_ = "未配置 GGUF 微型指令纠错模型目录（推荐 Qwen3-0.6B-CTC Q4_K_M）";
        } else {
            reason_ = "GGUF 微型指令模型（llama.cpp 局部 Diff 模式）扩展接口已预留，待接入 libllama 运行时后激活";
        }
    }
    std::string backendName() const override { return "gguf_llm"; }
    bool available() const override { return false; }
    std::string unavailableReason() const override { return reason_; }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }

private:
    std::string packDir_;
    std::string param_;
    std::string reason_;
};

}  // namespace proofreader
