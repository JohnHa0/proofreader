#include "txtReader.h"
#include <QFile>
#include <QRegularExpression>
#include <QString>
#include <cstring>
#include <utility>

namespace proofreader {

namespace {
bool strictUtf8Ok(const QByteArray& data) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData());
    const unsigned char* end = p + data.size();
    while (p < end) {
        auto v = *p;
        int extra = 0;
        if (v < 0x80) { ++p; continue; }
        if ((v & 0xE0) == 0xC0) extra = 1;
        else if ((v & 0xF0) == 0xE0) extra = 2;
        else if ((v & 0xF8) == 0xF0) extra = 3;
        else return false;
        if (p + 1 + extra > end) return false;
        for (int i = 1; i <= extra; ++i)
            if ((p[i] & 0xC0) != 0x80) return false;
        p += 1 + extra;
    }
    return true;
}
}  // namespace

bool TxtReader::read(const std::string& path, const SecurityLimits& lim,
                     DocumentSnapshot& out, ReaderError& err) {
    QFile f(QString::fromStdString(path));
    if (!f.exists()) { err = ReaderError::FileNotFound; return false; }
    if (static_cast<uint64_t>(f.size()) > lim.maxInputBytes) {
        err = ReaderError::TooLargeInput; return false;
    }
    if (!f.open(QIODevice::ReadOnly)) { err = ReaderError::FileNotFound; return false; }
    const QByteArray raw = f.readAll();
    f.close();

    QString text;
    const unsigned char* b = reinterpret_cast<const unsigned char*>(raw.constData());
    const int n = raw.size();
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        if (!strictUtf8Ok(raw.mid(3))) { err = ReaderError::BadTextEncoding; return false; }
        out.textHasBom = true;
        text = QString::fromUtf8(raw.constData() + 3, n - 3);
    } else if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE) {
        out.textEncoding = "UTF-16LE";
        out.textHasBom = true;
        const ushort* u = reinterpret_cast<const ushort*>(raw.constData() + 2);
        text = QString::fromUtf16(u, (n - 2) / 2);
    } else if (n >= 2 && b[0] == 0xFE && b[1] == 0xFF) {
        out.textEncoding = "UTF-16BE";
        out.textHasBom = true;
        // 大端 UTF-16：逐字节交换
        QByteArray swapped = raw.mid(2);
        char* c = swapped.data();
        for (int i = 0; i + 1 < swapped.size(); i += 2) {
            const char t = c[i]; c[i] = c[i + 1]; c[i + 1] = t;
        }
        text = QString::fromUtf16(reinterpret_cast<const ushort*>(swapped.constData()),
                                  swapped.size() / 2);
    } else if (n >= 2 && b[0] == 0x00 && b[1] != 0x00) {
        err = ReaderError::BadTextEncoding;  // 疑似 UTF-16LE 但无 BOM：不明确提示
        return false;
    } else {
        if (!strictUtf8Ok(raw)) { err = ReaderError::BadTextEncoding; return false; }
        text = QString::fromUtf8(raw);
    }

    const std::string enc = out.textEncoding;
    const bool bom = out.textHasBom;
    out = fromText(text.toUtf8().toStdString(), path);
    out.textEncoding = enc;
    out.textHasBom = bom;
    return true;
}

DocumentSnapshot TxtReader::fromText(const std::string& utf8Text,
                                     const std::string& sourcePath) {
    DocumentSnapshot out;
    out.kind = "txt";
    out.sourcePath = sourcePath;
    const QString text = QString::fromUtf8(utf8Text.data(), static_cast<int>(utf8Text.size()));
    out.textUtf8 = text.toUtf8().toStdString();
    int idx = 0;
    auto addParagraph = [&](int start, int end) {
        const QString para = text.mid(start, end - start);
        const QString trimmed = para.trimmed();
        if (trimmed.isEmpty()) return;
        TextBlock block;
        block.id = QString("para-%1").arg(++idx).toStdString();
        block.role = "body";
        block.textUtf8 = trimmed.toUtf8().toStdString();
        out.textBlockStartsU16[block.id] = start + para.indexOf(trimmed);
        out.blocks.push_back(std::move(block));
    };
    const QRegularExpression separator("(\\R\\s*\\R)+");
    auto matches = separator.globalMatch(text);
    int start = 0;
    while (matches.hasNext()) {
        const auto match = matches.next();
        addParagraph(start, match.capturedStart());
        start = match.capturedEnd();
    }
    addParagraph(start, text.size());
    return out;
}

}  // namespace proofreader
