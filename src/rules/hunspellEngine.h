#ifndef PROOFREADER_RULES_HUNSPELLENGINE_H
#define PROOFREADER_RULES_HUNSPELLENGINE_H

#include <string>
#include <vector>

namespace proofreader {
namespace rules {

// Hunspell 封装：完全离线；未编译 Hunspell 或词典缺失时优雅降级（available()=false）。
class HunspellEngine {
public:
    HunspellEngine() = default;
    ~HunspellEngine();

    HunspellEngine(const HunspellEngine&) = delete;
    HunspellEngine& operator=(const HunspellEngine&) = delete;

    // 加载 aff/dic；失败返回 false 并设置 unavailableReason()。
    bool load(const std::string& affPath, const std::string& dicPath);
    bool available() const { return available_; }
    std::string unavailableReason() const { return reason_; }

    bool isKnown(const std::string& word) const;
    std::vector<std::string> suggest(const std::string& word, int maxCount = 3) const;

private:
    bool available_ = false;
    std::string reason_;
#ifdef PROOF_HAVE_HUNSPELL
    void* speller_ = nullptr; // Hunspell*
#endif
};

} // namespace rules
} // namespace proofreader

#endif // PROOFREADER_RULES_HUNSPELLENGINE_H
