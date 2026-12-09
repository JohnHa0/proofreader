#include "gui/batchAcceptDialog.h"
#include "gui/uiTheme.h"
#include "common/unicode.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace proofreader {

bool BatchAcceptDialog::isHighConfidenceIssue(const Issue& iss) {
    if (!iss.safeToOfferApply) return false;
    if (iss.fixKind == FixKind::ReviewOnly) return false;
    if (iss.sourceKind == "model") return false;
    if (iss.sourceId == "LANG.EXPRESSION" || iss.sourceId == "SPELL.ENGLISH") return false;
    return true;
}

BatchAcceptDialog::BatchAcceptDialog(const std::vector<Issue>& issues,
                                     const std::vector<TextBlock>& blocks,
                                     const std::vector<int>& candidateIssueIndices,
                                     const std::vector<Span>& occupiedSpans,
                                     const std::vector<std::string>& occupiedBlockIds,
                                     int reviewOnlyLeftCount,
                                     QWidget* parent)
    : QDialog(parent), reviewOnlyLeftCount_(reviewOnlyLeftCount) {
    setObjectName(QStringLiteral("batchAcceptDialog"));
    setWindowTitle(QString::fromUtf8("批量采纳建议 — 人在环路分级确认"));
    resize(880, 560);
    setStyleSheet(UiTheme::dialogStyleSheet());

    for (size_t i = 0; i < occupiedSpans.size() && i < occupiedBlockIds.size(); ++i) {
        baseOccupiedByBlock_[occupiedBlockIds[i]].push_back(occupiedSpans[i]);
    }

    std::map<std::string, size_t> blockMap;
    for (size_t i = 0; i < blocks.size(); ++i) blockMap[blocks[i].id] = i;

    rows_.reserve(candidateIssueIndices.size());
    for (int idx : candidateIssueIndices) {
        if (idx < 0 || idx >= static_cast<int>(issues.size())) continue;
        const Issue& iss = issues[idx];
        CandidateRow cr;
        cr.issueIndex = idx;
        cr.issueId = iss.id;
        cr.blockId = iss.anchor.blockId;
        cr.span = iss.anchor.span;
        cr.highConfidence = isHighConfidenceIssue(iss);
        if (cr.highConfidence) {
            ++tier1Count_;
            cr.tierText = QString::fromUtf8("高置信规则");
        } else {
            ++tier2Count_;
            if (iss.sourceKind == "model") {
                cr.tierText = QString::fromUtf8("轻量模型·需确认");
            } else if (iss.sourceId == "LANG.EXPRESSION") {
                cr.tierText = QString::fromUtf8("语境表达·需确认");
            } else {
                cr.tierText = QString::fromUtf8("建议人工复核");
            }
        }

        const QString orig = QString::fromStdString(iss.original);
        const QString sug = (iss.fixKind == FixKind::Delete || iss.suggestion.empty())
                                ? QString::fromUtf8("【删除】")
                                : QString::fromStdString(iss.suggestion);
        cr.changeText = QString::fromUtf8("“%1” → %2").arg(orig, sug);
        cr.sourceText = QString::fromStdString(iss.sourceId);

        const auto bit = blockMap.find(iss.anchor.blockId);
        if (bit != blockMap.end()) {
            const std::string& txt = blocks[bit->second].textUtf8;
            const uint32_t s = iss.anchor.span.startCp;
            const uint32_t e = iss.anchor.span.endCp;
            const uint32_t left = s > 14 ? s - 14 : 0;
            cr.contextText = QString::fromUtf8("…%1【%2】%3…")
                .arg(QString::fromStdString(unicode::sliceCp(txt, left, s)),
                     orig,
                     QString::fromStdString(unicode::sliceCp(txt, e, e + 14)))
                .simplified();
        }
        rows_.push_back(std::move(cr));
    }

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* banner = new QLabel(QString::fromUtf8(
        "<b>人在环路安全策略</b>：系统已为您默认勾选<b>高确定性规则项</b>（标点、空格、标准文号、法定单位、确定错字）；"
        "<b>轻量模型猜测与语境表达建议默认不勾选</b>，请结合右侧上下文核对后按需勾选。"));
    banner->setWordWrap(true);
    banner->setStyleSheet(QStringLiteral(
        "background: #EFF6FF; color: #1E3A8A; border: 1px solid #BFDBFE; "
        "border-radius: 6px; padding: 8px 12px; font-size: 12px;"));
    root->addWidget(banner);

    auto* quickRow = new QHBoxLayout;
    quickRow->setSpacing(8);
    auto* btnSafeOnly = new QPushButton(
        QString::fromUtf8("仅勾选高确定性规则（推荐 · %1 项）").arg(tier1Count_));
    btnSafeOnly->setObjectName(QStringLiteral("btnSelectSafeOnly"));
    auto* btnAll = new QPushButton(
        QString::fromUtf8("全选非重叠可改建议（共 %1 项）").arg(rows_.size()));
    btnAll->setObjectName(QStringLiteral("btnSelectAllCandidates"));
    auto* btnNone = new QPushButton(QString::fromUtf8("全不选"));
    btnNone->setObjectName(QStringLiteral("btnSelectNone"));
    quickRow->addWidget(btnSafeOnly);
    quickRow->addWidget(btnAll);
    quickRow->addWidget(btnNone);
    quickRow->addStretch(1);
    root->addLayout(quickRow);

    table_ = new QTableWidget(static_cast<int>(rows_.size()), 4, this);
    table_->setObjectName(QStringLiteral("batchAcceptTable"));
    table_->setHorizontalHeaderLabels({
        QString::fromUtf8("分级属性"),
        QString::fromUtf8("原文 → 更正结果"),
        QString::fromUtf8("规则 / 模型"),
        QString::fromUtf8("所在上下文核对")
    });
    table_->verticalHeader()->setVisible(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(0, 172);
    table_->setColumnWidth(1, 210);
    table_->setColumnWidth(2, 168);

    updatingChecks_ = true;
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        const auto& cr = rows_[r];
        auto* tierItem = new QTableWidgetItem(cr.tierText);
        tierItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        tierItem->setCheckState(Qt::Unchecked);
        if (cr.highConfidence) {
            tierItem->setForeground(QBrush(QColor(22, 101, 52)));
            tierItem->setBackground(QBrush(QColor(240, 253, 244)));
        } else {
            tierItem->setForeground(QBrush(QColor(180, 83, 9)));
            tierItem->setBackground(QBrush(QColor(255, 251, 235)));
        }

        auto* chgItem = new QTableWidgetItem(cr.changeText);
        chgItem->setToolTip(cr.changeText);
        auto* srcItem = new QTableWidgetItem(cr.sourceText);
        auto* ctxItem = new QTableWidgetItem(cr.contextText);
        ctxItem->setToolTip(cr.contextText);

        table_->setItem(r, 0, tierItem);
        table_->setItem(r, 1, chgItem);
        table_->setItem(r, 2, srcItem);
        table_->setItem(r, 3, ctxItem);
    }
    updatingChecks_ = false;
    root->addWidget(table_, 1);

    summaryLabel_ = new QLabel;
    summaryLabel_->setObjectName(QStringLiteral("batchAcceptSummary"));
    summaryLabel_->setWordWrap(true);
    summaryLabel_->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px; padding: 2px 0;"));
    root->addWidget(summaryLabel_);

    auto* box = new QHBoxLayout;
    box->setSpacing(10);
    box->addStretch(1);
    applyBtn_ = new QPushButton(QString::fromUtf8("确认采纳所选项"), this);
    applyBtn_->setObjectName(QStringLiteral("primaryBtn"));
    auto* cancelBtn = new QPushButton(QString::fromUtf8("取消（保持原稿不变）"), this);
    connect(applyBtn_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    box->addWidget(applyBtn_);
    box->addWidget(cancelBtn);
    root->addLayout(box);

    connect(btnSafeOnly, &QPushButton::clicked, this, &BatchAcceptDialog::selectHighConfidenceOnly);
    connect(btnAll, &QPushButton::clicked, this, &BatchAcceptDialog::selectAllNonOverlapping);
    connect(btnNone, &QPushButton::clicked, this, &BatchAcceptDialog::clearSelection);
    connect(table_, &QTableWidget::itemChanged, this, &BatchAcceptDialog::onItemChanged);

    selectHighConfidenceOnly();
}

bool BatchAcceptDialog::overlapsOccupiedOrChecked(int rowIdx) const {
    if (rowIdx < 0 || rowIdx >= static_cast<int>(rows_.size())) return true;
    const auto& target = rows_[rowIdx];

    const auto bit = baseOccupiedByBlock_.find(target.blockId);
    if (bit != baseOccupiedByBlock_.end()) {
        for (const auto& sp : bit->second) {
            if (target.span.startCp < sp.endCp && sp.startCp < target.span.endCp) return true;
        }
    }
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        if (r == rowIdx) continue;
        const auto* it = table_->item(r, 0);
        if (!it || it->checkState() != Qt::Checked) continue;
        if (rows_[r].blockId == target.blockId &&
            target.span.startCp < rows_[r].span.endCp &&
            rows_[r].span.startCp < target.span.endCp) {
            return true;
        }
    }
    return false;
}

void BatchAcceptDialog::selectHighConfidenceOnly() {
    updatingChecks_ = true;
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        if (auto* it = table_->item(r, 0)) it->setCheckState(Qt::Unchecked);
    }
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        if (!rows_[r].highConfidence) continue;
        if (!overlapsOccupiedOrChecked(r)) {
            if (auto* it = table_->item(r, 0)) it->setCheckState(Qt::Checked);
        }
    }
    updatingChecks_ = false;
    updateSummary();
}

void BatchAcceptDialog::selectAllNonOverlapping() {
    updatingChecks_ = true;
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        if (auto* it = table_->item(r, 0)) it->setCheckState(Qt::Unchecked);
    }
    // 优先勾选高置信项，再勾选不重叠的模型/表达建议
    for (int pass = 0; pass < 2; ++pass) {
        const bool wantHigh = (pass == 0);
        for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
            if (rows_[r].highConfidence != wantHigh) continue;
            if (!overlapsOccupiedOrChecked(r)) {
                if (auto* it = table_->item(r, 0)) it->setCheckState(Qt::Checked);
            }
        }
    }
    updatingChecks_ = false;
    updateSummary();
}

void BatchAcceptDialog::clearSelection() {
    updatingChecks_ = true;
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        if (auto* it = table_->item(r, 0)) it->setCheckState(Qt::Unchecked);
    }
    updatingChecks_ = false;
    updateSummary();
}

void BatchAcceptDialog::onItemChanged(QTableWidgetItem* item) {
    if (updatingChecks_ || !item || item->column() != 0) return;
    const int r = item->row();
    if (item->checkState() == Qt::Checked && overlapsOccupiedOrChecked(r)) {
        updatingChecks_ = true;
        item->setCheckState(Qt::Unchecked);
        updatingChecks_ = false;
        summaryLabel_->setText(QString::fromUtf8(
            "提示：该条建议与同段落另一条已勾选建议位置重叠，请先取消重叠项后再勾选。"));
        return;
    }
    updateSummary();
}

int BatchAcceptDialog::checkedCount() const {
    int n = 0;
    for (int r = 0; r < table_->rowCount(); ++r) {
        if (const auto* it = table_->item(r, 0); it && it->checkState() == Qt::Checked) ++n;
    }
    return n;
}

std::vector<std::string> BatchAcceptDialog::selectedIssueIds() const {
    std::vector<std::string> ids;
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        if (const auto* it = table_->item(r, 0); it && it->checkState() == Qt::Checked) {
            ids.push_back(rows_[r].issueId);
        }
    }
    return ids;
}

void BatchAcceptDialog::updateSummary() {
    int selHigh = 0;
    int selReviewConfirm = 0;
    for (int r = 0; r < static_cast<int>(rows_.size()); ++r) {
        const auto* it = table_->item(r, 0);
        if (!it || it->checkState() != Qt::Checked) continue;
        if (rows_[r].highConfidence) ++selHigh;
        else ++selReviewConfirm;
    }
    const int totalSel = selHigh + selReviewConfirm;
    QString text = QString::fromUtf8("当前已勾选 %1 / %2 项可更正建议（高置信规则 %3 项，模型/语境建议 %4 项）")
                       .arg(totalSel)
                       .arg(rows_.size())
                       .arg(selHigh)
                       .arg(selReviewConfirm);
    if (reviewOnlyLeftCount_ > 0) {
        text += QString::fromUtf8("；另有 %1 处结构/要素核阅提示保留待人工核对，绝不自动写入正文。")
                    .arg(reviewOnlyLeftCount_);
    } else {
        text += QString::fromUtf8("；确认后支持随时单条撤销或全部撤销。");
    }
    summaryLabel_->setText(text);
    if (applyBtn_) {
        applyBtn_->setEnabled(totalSel > 0);
        applyBtn_->setText(totalSel > 0
                               ? QString::fromUtf8("确认采纳 %1 项建议").arg(totalSel)
                               : QString::fromUtf8("请至少勾选 1 项"));
    }
}

}  // namespace proofreader
