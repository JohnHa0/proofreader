#include "inference/wordpieceTokenizer.h"
#include "common/unicode.h"

#include <QFile>
#include <QString>

#include <algorithm>
#include <cctype>
#include <sstream>

namespace proofreader::inference {

namespace {

bool isCjkChar(uint32_t cp) {
    return (cp >= 0x4E00 && cp <= 0x9FFF) ||
           (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0x20000 && cp <= 0x2A6DF) ||
           (cp >= 0xF900 && cp <= 0xFAFF);
}

bool isWhitespaceCp(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x3000 || cp == 0x00A0;
}

bool isPunctCp(uint32_t cp) {
    if (cp >= 33 && cp <= 126) {
        const char c = static_cast<char>(cp);
        return !std::isalnum(static_cast<unsigned char>(c));
    }
    return (cp >= 0x2000 && cp <= 0x206F) ||
           (cp >= 0x3000 && cp <= 0x303F) ||
           (cp >= 0xFF00 && cp <= 0xFFEF);
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool isSingleBasicHanUtf8(const std::string& tok) {
    if (unicode::countCodePoints(tok) != 1) return false;
    const uint32_t cp = unicode::codePointAt(tok, 0);
    return cp >= 0x4E00 && cp <= 0x9FFF;
}

}  // namespace

bool WordPieceTokenizer::loadVocabFile(const std::string& vocabPath, std::string* errorOut) {
    QFile f(QString::fromStdString(vocabPath));
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "无法打开词表文件：" + vocabPath;
        return false;
    }
    const QByteArray bytes = f.readAll();
    return loadVocabText(std::string(bytes.constData(), static_cast<size_t>(bytes.size())), errorOut);
}

bool WordPieceTokenizer::loadVocabText(const std::string& vocabContent, std::string* errorOut) {
    tokenToId_.clear();
    idToToken_.clear();
    singleHanMask_.clear();

    std::istringstream iss(vocabContent);
    std::string line;
    int64_t idx = 0;
    while (std::getline(iss, line)) {
        if (idx == 0 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        idToToken_.push_back(line);
        if (!tokenToId_.count(line)) {
            tokenToId_[line] = idx;
        }
        singleHanMask_.push_back(isSingleBasicHanUtf8(line) ? 1 : 0);
        ++idx;
    }
    if (idToToken_.size() < 10) {
        if (errorOut) *errorOut = "词表条目过少，不是有效的 WordPiece vocab.txt";
        tokenToId_.clear();
        idToToken_.clear();
        singleHanMask_.clear();
        return false;
    }

    for (const auto* token : {"[PAD]", "[UNK]", "[CLS]", "[SEP]", "[MASK]"}) {
        if (!tokenToId_.count(token)) {
            if (errorOut) *errorOut = std::string("词表缺少必需特殊标记：") + token;
            tokenToId_.clear(); idToToken_.clear(); singleHanMask_.clear();
            return false;
        }
    }
    auto findSpecial = [&](const char* name, int64_t fallback) -> int64_t {
        auto it = tokenToId_.find(name);
        return (it != tokenToId_.end()) ? it->second : fallback;
    };
    padId_ = findSpecial("[PAD]", 0);
    unkId_ = findSpecial("[UNK]", 100);
    clsId_ = findSpecial("[CLS]", 101);
    sepId_ = findSpecial("[SEP]", 102);
    maskId_ = findSpecial("[MASK]", 103);
    return true;
}

int64_t WordPieceTokenizer::tokenToId(const std::string& tok) const {
    const auto it = tokenToId_.find(tok);
    return (it != tokenToId_.end()) ? it->second : unkId_;
}

std::string WordPieceTokenizer::idToToken(int64_t id) const {
    if (id < 0 || static_cast<size_t>(id) >= idToToken_.size()) return "[UNK]";
    return idToToken_[static_cast<size_t>(id)];
}

bool WordPieceTokenizer::isSingleHanTokenId(int64_t id) const {
    if (id < 0 || static_cast<size_t>(id) >= singleHanMask_.size()) return false;
    return singleHanMask_[static_cast<size_t>(id)] != 0;
}

EncodedSequence WordPieceTokenizer::encode(const std::string& textUtf8,
                                           uint32_t baseCpOffset,
                                           int maxSeqLen,
                                           bool doLowerCase) const {
    EncodedSequence seq;
    if (!ready()) return seq;
    if (maxSeqLen < 4) maxSeqLen = 4;
    const int maxBodyTokens = maxSeqLen - 2;

    seq.tokens.push_back(EncodedToken{clsId_, baseCpOffset, baseCpOffset, false, "[CLS]"});

    const unicode::TextIndex idx(textUtf8);
    const uint32_t n = idx.size();
    uint32_t i = 0;
    while (i < n && static_cast<int>(seq.tokens.size()) - 1 < maxBodyTokens) {
        const uint32_t cp = idx.at(i);
        if (isWhitespaceCp(cp)) {
            ++i;
            continue;
        }
        // CJK 汉字或标点：单码点独立成词
        if (isCjkChar(cp) || isPunctCp(cp)) {
            std::string surf = idx.slice(i, i + 1);
            const int64_t tid = tokenToId(surf);
            const bool singleHan = (cp >= 0x4E00 && cp <= 0x9FFF) && (tid != unkId_);
            seq.tokens.push_back(EncodedToken{
                tid, baseCpOffset + i, baseCpOffset + i + 1, singleHan, std::move(surf)});
            ++i;
            continue;
        }

        // 连续西文/数字词段：使用贪心最长前缀 WordPiece 切分
        uint32_t j = i + 1;
        while (j < n && !isWhitespaceCp(idx.at(j)) && !isCjkChar(idx.at(j)) && !isPunctCp(idx.at(j))) {
            ++j;
        }
        const std::string rawWord = idx.slice(i, j);
        const std::string normWord = doLowerCase ? toLowerAscii(rawWord) : rawWord;
        const unicode::TextIndex wIdx(normWord);
        const uint32_t wLen = wIdx.size();

        uint32_t subStart = 0;
        bool isBad = false;
        std::vector<EncodedToken> subTokens;
        while (subStart < wLen) {
            uint32_t subEnd = wLen;
            int64_t curId = -1;
            while (subStart < subEnd) {
                std::string cand = wIdx.slice(subStart, subEnd);
                if (subStart > 0) cand = "##" + cand;
                const auto it = tokenToId_.find(cand);
                if (it != tokenToId_.end()) {
                    curId = it->second;
                    break;
                }
                --subEnd;
            }
            if (curId < 0) {
                isBad = true;
                break;
            }
            subTokens.push_back(EncodedToken{
                curId,
                baseCpOffset + i + subStart,
                baseCpOffset + i + subEnd,
                false,
                idx.slice(i + subStart, i + subEnd)});
            subStart = subEnd;
        }

        if (isBad) {
            seq.tokens.push_back(EncodedToken{
                unkId_, baseCpOffset + i, baseCpOffset + j, false, rawWord});
        } else {
            for (auto& st : subTokens) {
                if (static_cast<int>(seq.tokens.size()) - 1 >= maxBodyTokens) break;
                seq.tokens.push_back(std::move(st));
            }
        }
        i = j;
    }

    const uint32_t tailCp = baseCpOffset + n;
    seq.tokens.push_back(EncodedToken{sepId_, tailCp, tailCp, false, "[SEP]"});

    const size_t total = seq.tokens.size();
    seq.inputIds.reserve(total);
    seq.attentionMask.assign(total, 1);
    seq.tokenTypeIds.assign(total, 0);
    for (const auto& t : seq.tokens) {
        seq.inputIds.push_back(t.id);
    }
    return seq;
}

}  // namespace proofreader::inference
