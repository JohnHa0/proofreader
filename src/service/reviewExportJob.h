#pragma once
#include "service/reviewService.h"
#include "export/docxCopyWriter.h"
#include <unordered_map>
namespace proofreader {
// Immutable export snapshot, independent of QWidget and the current document.
struct ReviewExportJob {
    std::shared_ptr<const ReviewResult> result_;
    std::vector<Issue> issues_;
    std::unordered_map<std::string, ReviewDecision::Action> decisionMap_;
    exporter::ReportMeta metadata;
    bool saveReport(const QString& path, QString& error) const;
    exporter::WriteResult saveDocx(const QString& path,
                                   exporter::DocxExportMode mode = exporter::DocxExportMode::CleanCopy) const;
    bool saveTxt(const QString& path, int* appliedOut = nullptr, QString* errorOut = nullptr) const;
    QString renderRevisedText(int* appliedOut = nullptr) const;
};
}
