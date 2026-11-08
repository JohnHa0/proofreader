#include "inference/cacheKey.h"

#include <QCryptographicHash>

namespace proofreader::inference {
namespace {
constexpr char kUnitSep = '\x1F';
constexpr char kNone[] = "none";

bool containsForbidden(const std::string& s) {
    for (char c : s) {
        if (c == kUnitSep || c == '\0') return true;
    }
    return false;
}
std::string norm(const std::string& s) {
    return s.empty() ? std::string(kNone) : s;
}
// 可读形式：净化分隔/换行，仅用于日志。
std::string clean(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    for (char c : s) {
        if (c == '|' || c == '\n' || c == '\r' || c == kUnitSep) r.push_back('_');
        else r.push_back(c);
    }
    return r;
}
}  // namespace

bool CacheKeyInputs::valid(QString* error) const {
    auto fail = [&](const char* msg) {
        if (error) *error = QString::fromUtf8(msg);
        return false;
    };
    if (paragraphHash.empty()) return fail("paragraphHash 必填");
    if (modelVersion.empty()) return fail("modelVersion 必填");
    if (tokenizerVersion.empty()) return fail("tokenizerVersion 必填");
    static const std::string fields[5] = {
        paragraphHash, modelVersion, tokenizerVersion, dictionaryVersion, configVersion};
    for (const auto& f : fields) {
        if (containsForbidden(f)) return fail("字段含非法分隔符 \\x1F 或 NUL");
    }
    return true;
}

std::string cacheKeyCanonical(const CacheKeyInputs& in) {
    std::string c;
    auto push = [&](const char* label, const std::string& value) {
        c += label;
        c += kUnitSep;
        c += norm(value);
        c += kUnitSep;
    };
    push("paragraphHash", in.paragraphHash);
    push("modelVersion", in.modelVersion);
    push("tokenizerVersion", in.tokenizerVersion);
    push("dictionaryVersion", in.dictionaryVersion);
    push("configVersion", in.configVersion);
    return c;
}

std::string makeCacheKey(const CacheKeyInputs& in) {
    const std::string canonical = cacheKeyCanonical(in);
    const auto digest =
        QCryptographicHash::hash(QByteArray::fromStdString(canonical),
                                 QCryptographicHash::Sha256);
    return digest.toHex().toStdString();
}

std::string cacheKeyReadable(const CacheKeyInputs& in) {
    std::string r;
    r += "para=" + clean(in.paragraphHash);
    r += "|model=" + clean(in.modelVersion);
    r += "|tok=" + clean(in.tokenizerVersion);
    r += "|dict=" + clean(norm(in.dictionaryVersion));
    r += "|cfg=" + clean(norm(in.configVersion));
    return r;
}

}  // namespace proofreader::inference
