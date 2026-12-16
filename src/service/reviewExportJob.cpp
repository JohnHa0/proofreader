#include "service/reviewExportJob.h"
#include "export/reportJson.h"
#include "export/reportHtml.h"
#include "export/reportSarif.h"
#include "common/unicode.h"
#include <QFileInfo>
#include <QSaveFile>
#include <QTextCodec>
#include <algorithm>
namespace proofreader {
namespace {
int cpToU16(const std::string& text, uint32_t cp) {
    return QString::fromStdString(unicode::sliceCp(text, 0, cp)).size();
}
}
bool ReviewExportJob::saveReport(const QString& path, QString& error) const {
    if (!result_->file.empty() && QFileInfo::exists(QString::fromStdString(result_->file)) &&
        QFileInfo(path).canonicalFilePath() == QFileInfo(QString::fromStdString(result_->file)).canonicalFilePath()) {
        error = "报告路径不能与源文档相同"; return false;
    }
    const auto& meta = metadata;
    const auto text = path.endsWith(".sarif", Qt::CaseInsensitive)
        ? exporter::renderSarifReport(meta, result_->snapshot, issues_)
        : (path.endsWith(".diff", Qt::CaseInsensitive) || path.endsWith(".patch", Qt::CaseInsensitive))
            ? exporter::renderUnifiedDiffReport(meta, result_->snapshot, issues_)
            : path.endsWith(".json", Qt::CaseInsensitive)
                ? exporter::renderJsonReport(meta, result_->snapshot, issues_)
                : exporter::renderHtmlReport(meta, result_->snapshot, issues_);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(text.data(), text.size()) != static_cast<qint64>(text.size()) || !file.commit()) {
        error = file.errorString(); return false;
    }
    return true;
}

exporter::WriteResult ReviewExportJob::saveDocx(const QString& path,
                                                exporter::DocxExportMode mode) const {
    exporter::WriteResult failure;
    if (result_->kind != "docx") {
        failure.error = "请先完成 DOCX 校审"; return failure;
    }
    if (exporter::fileSha256Hex(result_->file) != result_->sourceSha256) {
        failure.error = "源文档已变化，请重新校审后再导出副本"; return failure;
    }

    // 按段落内不重叠顺序筛选可安全自动更正的已接受项，确保与定稿预览 100% 一致
    std::map<std::string, std::vector<const Issue*>> byBlock;
    for (const auto& i : issues_) {
        auto it = decisionMap_.find(i.id);
        if (it != decisionMap_.end() && it->second == ReviewDecision::Action::Accepted &&
            exporter::isApplySupported(result_->snapshot, i)) {
            byBlock[i.anchor.blockId].push_back(&i);
        }
    }
    std::vector<exporter::ApplyDecision> accepted;
    std::map<std::string, std::vector<Span>> occupiedByBlock;
    for (auto& kv : byBlock) {
        auto& vec = kv.second;
        std::stable_sort(vec.begin(), vec.end(), [](const Issue* a, const Issue* b) {
            if (a->anchor.span.startCp != b->anchor.span.startCp)
                return a->anchor.span.startCp < b->anchor.span.startCp;
            return (a->anchor.span.endCp - a->anchor.span.startCp) >
                   (b->anchor.span.endCp - b->anchor.span.startCp);
        });
        uint32_t lastEnd = 0;
        for (const Issue* ip : vec) {
            if (ip->anchor.span.startCp >= lastEnd) {
                lastEnd = ip->anchor.span.endCp;
                accepted.push_back({*ip, true});
                occupiedByBlock[kv.first].push_back(ip->anchor.span);
            }
        }
    }

    exporter::DocxExportOptions opts;
    opts.mode = mode;
    opts.timestampIso = metadata.generatedAt;
    if (mode == exporter::DocxExportMode::TrackChangesWithComments) {
        for (const auto& iss : issues_) {
            const auto dit = decisionMap_.find(iss.id);
            if (dit != decisionMap_.end() &&
                (dit->second == ReviewDecision::Action::Ignored ||
                 dit->second == ReviewDecision::Action::AddedToDict)) {
                continue;
            }
            // 已作为自动修订写入正文的可应用项无需重复挂批注；人工核阅项（ReviewOnly）及未采纳待办项写入页边批注
            if (dit != decisionMap_.end() && dit->second == ReviewDecision::Action::Accepted &&
                exporter::isApplySupported(result_->snapshot, iss)) {
                continue;
            }
            if (!exporter::isPatchLocationSafe(result_->snapshot, iss)) continue;
            auto& occ = occupiedByBlock[iss.anchor.blockId];
            const bool clash = std::any_of(occ.begin(), occ.end(), [&](const Span& sp) {
                return iss.anchor.span.startCp < sp.endCp && sp.startCp < iss.anchor.span.endCp;
            });
            if (clash) continue;
            occ.push_back(iss.anchor.span);
            opts.commentIssues.push_back(iss);
        }
    }

    if (accepted.empty() && opts.commentIssues.empty()) {
        failure.error = (mode == exporter::DocxExportMode::TrackChangesWithComments)
                            ? "当前没有可写入的已接受修改或待批注审阅项"
                            : "请先接受至少一条可自动更正的建议";
        return failure;
    }
    return exporter::DocxCopyWriter::writeCopy(result_->file, path.toStdString(), accepted, result_->snapshot, {}, opts);
}

QString ReviewExportJob::renderRevisedText(int* appliedOut) const {
    if (appliedOut) *appliedOut = 0;
    if (!result_ || result_->kind != "txt") return {};

    std::unordered_map<std::string, std::vector<const Issue*>> byBlock;
    for (const auto& iss : issues_) {
        const auto dit = decisionMap_.find(iss.id);
        if (dit != decisionMap_.end() && dit->second == ReviewDecision::Action::Accepted &&
            exporter::isApplySupported(result_->snapshot, iss)) {
            byBlock[iss.anchor.blockId].push_back(&iss);
        }
    }

    int applied = 0;
    QString output = QString::fromStdString(result_->snapshot.textUtf8);
    struct Edit { int start; int end; QString replacement; };
    std::vector<Edit> edits;
    for (const auto& block : result_->blocks) {
        const auto itStart = result_->snapshot.textBlockStartsU16.find(block.id);
        if (itStart == result_->snapshot.textBlockStartsU16.end()) continue;
        const auto start = itStart->second;
        auto candidates = byBlock[block.id];
        std::stable_sort(candidates.begin(), candidates.end(), [](const Issue* a, const Issue* b) {
            return a->anchor.span.startCp < b->anchor.span.startCp;
        });
        uint32_t lastEnd = 0;
        for (const auto* issue : candidates) {
            if (issue->anchor.span.startCp < lastEnd) continue;
            lastEnd = issue->anchor.span.endCp;
            edits.push_back({start + cpToU16(block.textUtf8, issue->anchor.span.startCp),
                             start + cpToU16(block.textUtf8, issue->anchor.span.endCp),
                             QString::fromStdString(issue->suggestion)});
        }
    }
    std::sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.start > b.start; });
    for (const auto& edit : edits) {
        output.replace(edit.start, edit.end - edit.start, edit.replacement);
        ++applied;
    }
    if (appliedOut) *appliedOut = applied;
    return output;
}

bool ReviewExportJob::saveTxt(const QString& path, int* appliedOut, QString* errorOut) const {
    if (appliedOut) *appliedOut = 0;
    if (result_->kind != "txt") {
        if (errorOut) *errorOut = QString::fromUtf8("当前不是已完成校审的 TXT 文档");
        return false;
    }
    if (path.isEmpty() || QFileInfo::exists(path)) {
        if (errorOut) *errorOut = QString::fromUtf8("目标文件已存在或路径为空，拒绝覆盖：%1").arg(path);
        return false;
    }
    // 内存剪贴板草稿（file 为空）无磁盘源文件；磁盘文件则严格校验 SHA-256
    if (!result_->file.empty() && exporter::fileSha256Hex(result_->file) != result_->sourceSha256) {
        if (errorOut) *errorOut = QString::fromUtf8("源文档已变化，请重新校审后再导出");
        return false;
    }

    int applied = 0;
    const QString output = renderRevisedText(&applied);
    // 剪贴板草稿允许直接另存为干净 .txt（即使 0 处修改）；磁盘源文件副本仍要求至少 1 处更正
    if (applied == 0 && !result_->file.empty()) {
        if (errorOut) *errorOut = "请先接受至少一条可自动更正的建议";
        return false;
    }
    const auto& snapshot = result_->snapshot;
    auto* codec = QTextCodec::codecForName(snapshot.textEncoding.c_str());
    if (!codec) codec = QTextCodec::codecForName("UTF-8");
    QTextCodec::ConverterState state(QTextCodec::IgnoreHeader);
    QByteArray utf8 = codec->fromUnicode(output.constData(), output.size(), &state);
    if (snapshot.textHasBom) {
        const QByteArray bom = snapshot.textEncoding == "UTF-16LE" ? QByteArray::fromHex("fffe") :
                               snapshot.textEncoding == "UTF-16BE" ? QByteArray::fromHex("feff") : QByteArray::fromHex("efbbbf");
        utf8.prepend(bom);
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(utf8) != utf8.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    if (appliedOut) *appliedOut = applied;
    return true;
}


}
