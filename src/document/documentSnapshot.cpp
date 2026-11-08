#include "documentSnapshot.h"

namespace proofreader {

const char* readerErrorMessage(ReaderError e) {
    switch (e) {
        case ReaderError::Ok: return "ok";
        case ReaderError::FileNotFound: return "文件不存在或无法访问";
        case ReaderError::TooLargeInput: return "输入文件超过 50MB 限额";
        case ReaderError::TooLargeUnzipped: return "解压后内容超过 200MB 限额";
        case ReaderError::TooManyMembers: return "ZIP 成员数超过 5000 限额";
        case ReaderError::CompressionBomb: return "压缩比超过 20:1 限额（疑似压缩炸弹）";
        case ReaderError::BadArchive: return "ZIP 归档损坏或无法读取";
        case ReaderError::BadXml: return "XML 解析失败";
        case ReaderError::ZipPathTraversal: return "检测到 ZIP 路径穿越成员，已拒绝";
        case ReaderError::UnrecognizedDocx: return "无法识别为 DOCX（缺少 word/document.xml）";
        case ReaderError::BadTextEncoding: return "文本编码无法识别或包含非法字节";
        case ReaderError::UnsupportedType: return "不支持的文件类型";
        case ReaderError::Internal: return "内部错误";
    }
    return "未知错误";
}
}  // namespace proofreader
