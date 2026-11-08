#pragma once
#include <memory>
#include <string>
#include "proofreader/api/types.h"
#include "documentSnapshot.h"

namespace proofreader {

// IDocumentReader 实现：按扩展名路由到 TXT / DOCX 读取器。
// 只读；load 成功后 blocks() 返回文本块，mapFor() 提供码点落点。
class DocumentReader : public IDocumentReader {
public:
    explicit DocumentReader(SecurityLimits lim = SecurityLimits{}) : lim_(lim) {}

    bool load(const std::string& path) override;
    std::vector<TextBlock> blocks() const override;
    std::string lastError() const override;

    ReaderError error() const { return err_; }
    const DocumentSnapshot& snapshot() const { return snap_; }
    const SourceMap* mapFor(const std::string& blockId) const {
        return snap_.mapFor(blockId);
    }

private:
    SecurityLimits lim_;
    DocumentSnapshot snap_;
    ReaderError err_ = ReaderError::Ok;
};

}  // namespace proofreader
