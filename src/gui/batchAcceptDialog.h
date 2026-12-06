#pragma once
// 人在环路（Human-in-the-Loop）批量采纳预览与分级确认对话框：
//  - 默认仅勾选高确定性规则（重复标点、多余空格、标准文号、法定计量单位、确定错字等）；
//  - 实验性轻量模型建议（sourceKind == "model"）与语境表达/英文拼写猜测默认不勾选，须人工确认；
//  - 自动检测同段重叠区间并互斥防呆；人工核阅项（ReviewOnly）单独统计说明，绝不自动改写正文。

#include "proofreader/api/types.h"

#include <QDialog>
#include <string>
#include <unordered_map>
#include <vector>

class QLabel;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace proofreader {

class BatchAcceptDialog : public QDialog {
    Q_OBJECT
public:
    struct CandidateRow {
        int issueIndex = -1;
        std::string issueId;
        std::string blockId;
        Span span;
        bool highConfidence = false;
        QString tierText;
        QString sourceText;
        QString changeText;
        QString contextText;
    };

    BatchAcceptDialog(const std::vector<Issue>& issues,
                      const std::vector<TextBlock>& blocks,
                      const std::vector<int>& candidateIssueIndices,
                      const std::vector<Span>& occupiedSpans,
                      const std::vector<std::string>& occupiedBlockIds,
                      int reviewOnlyLeftCount,
                      QWidget* parent = nullptr);

    std::vector<std::string> selectedIssueIds() const;
    int checkedCount() const;
    int tier1Count() const { return tier1Count_; }
    int tier2Count() const { return tier2Count_; }

    void selectHighConfidenceOnly();
    void selectAllNonOverlapping();
    void clearSelection();

    static bool isHighConfidenceIssue(const Issue& iss);

private slots:
    void onItemChanged(QTableWidgetItem* item);

private:
    bool overlapsOccupiedOrChecked(int rowIdx) const;
    void updateSummary();

    std::vector<CandidateRow> rows_;
    std::unordered_map<std::string, std::vector<Span>> baseOccupiedByBlock_;
    int reviewOnlyLeftCount_ = 0;
    int tier1Count_ = 0;
    int tier2Count_ = 0;
    bool updatingChecks_ = false;

    QTableWidget* table_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
    QPushButton* applyBtn_ = nullptr;
};

}  // namespace proofreader
