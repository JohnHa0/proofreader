#pragma once
#include "proofreader/api/types.h"
namespace proofreader {
// 无模型后端：不加载模型，不制造虚假的错字结果（implement.md §P5.1）
class NullCscBackend final : public ICscBackend {
public:
    std::string backendName() const override { return "null"; }
    bool available() const override { return false; }
    std::string unavailableReason() const override {
        return "未安装模型包；当前为规则模式，中文 CSC 模型为可选增强。";
    }
    std::vector<Issue> suggest(const TextBlock&) const override { return {}; }
};
}  // namespace proofreader
