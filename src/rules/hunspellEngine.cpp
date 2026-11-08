#include "rules/hunspellEngine.h"

#include <QFile>

#ifdef PROOF_HAVE_HUNSPELL
#include <hunspell/hunspell.hxx>
#endif

namespace proofreader {
namespace rules {
namespace {
#ifdef PROOF_HAVE_HUNSPELL
Hunspell* asSpeller(void* p)
{
    return static_cast<Hunspell*>(p);
}
#endif
} // namespace

HunspellEngine::~HunspellEngine()
{
#ifdef PROOF_HAVE_HUNSPELL
    if (speller_ != nullptr)
        delete asSpeller(speller_);
#endif
}

bool HunspellEngine::load(const std::string& affPath, const std::string& dicPath)
{
    available_ = false;
#ifdef PROOF_HAVE_HUNSPELL
    if (QFile::exists(QString::fromUtf8(affPath.c_str())) == false) {
        reason_ = QString("缺少 Hunspell 词典文件：%1").arg(affPath.c_str()).toStdString();
        return false;
    }
    if (QFile::exists(QString::fromUtf8(dicPath.c_str())) == false) {
        reason_ = QString("缺少 Hunspell 词典文件：%1").arg(dicPath.c_str()).toStdString();
        return false;
    }
    Hunspell* sp = new Hunspell(affPath.c_str(), dicPath.c_str());
    if (sp == nullptr) {
        reason_ = QString("Hunspell 词典加载失败：%1").arg(dicPath.c_str()).toStdString();
        return false;
    }
    speller_ = sp;
    available_ = true;
    reason_.clear();
    return true;
#else
    Q_UNUSED(affPath);
    Q_UNUSED(dicPath);
    reason_ = QString("未启用 Hunspell（以 PROOF_WITH_HUNSPELL=OFF 编译，英文拼写检查不可用）").toStdString();
    return false;
#endif
}

bool HunspellEngine::isKnown(const std::string& word) const
{
    if (word.empty() || word.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos)
        return true; // 非纯英文词不判定
#ifndef PROOF_HAVE_HUNSPELL
    return true;
#endif
    if (!available_)
        return true;
    return asSpeller(speller_)->spell(word.c_str());
}

std::vector<std::string> HunspellEngine::suggest(const std::string& word, int maxCount) const
{
    std::vector<std::string> res;
#ifndef PROOF_HAVE_HUNSPELL
    return res;
#endif
    if (!available_ || word.empty())
        return res;
    const std::vector<std::string> v = asSpeller(speller_)->suggest(word);
    for (std::size_t i = 0; i < v.size() && static_cast<int>(i) < maxCount; ++i)
        res.push_back(v[i]);
    return res;
}

} // namespace rules
} // namespace proofreader
