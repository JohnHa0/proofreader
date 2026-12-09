#pragma once
// 轻量级类 Word 多页 A4 纸张预览控件：
//  - 纯 Qt5 QTextEdit + QAbstractTextDocumentLayout + QPainter 实现，零外部重型依赖；
//  - 保持单一连续 QTextDocument UTF-16 坐标系，问题高亮、点击反查、表格网格完全零偏移；
//  - 支持 DOCX 原生分页信号（显式分页符/分节符/Word 渲染分页点）+ A4 版高自适应自动分页；
//  - 独立绘制多张纯白 A4 纸张卡片、桌面灰缝阴影、每页页眉/页脚/公文页码（— 1 —）与红头横线；
//  - 支持 80% ~ 160% 视图缩放（含 Ctrl+滚轮）与实时“第 X / N 页”滚动感知和跳转。

#include <QRectF>
#include <QString>
#include <QTextEdit>
#include <vector>

namespace proofreader {

class WordPreviewEdit : public QTextEdit {
    Q_OBJECT
public:
    explicit WordPreviewEdit(QWidget* parent = nullptr);

    // 设置页眉/页脚展示文本与是否处于欢迎导览页模式
    void setPageChrome(const QString& headerText,
                       const QString& footerText,
                       bool welcomeMode = false);

    // 注册顶层排版锚点：显式换页点（文档字符偏移）与公文版头红线段落（文档字符偏移）
    void setLayoutMarkers(std::vector<int> explicitPageBreakPositions,
                          std::vector<int> redBottomRulePositions);

    // 内容写入完成后重算多页 A4 版面并刷新页码状态
    void rebuildPages();

    int pageCount() const { return std::max(1, static_cast<int>(pages_.size())); }
    int currentPage() const { return currentPage_; }
    int zoomPercent() const { return zoomPercent_; }
    bool isWarmPaperTone() const { return warmPaperTone_; }

    void setZoomPercent(int percent);
    void setWarmPaperTone(bool warm);
    void scrollToPage(int pageNumber);

signals:
    void pageStatsChanged(int currentPage, int totalPages);
    void zoomPercentChanged(int zoomPercent);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct PageSheet {
        QRectF sheetRect;   // 纸张外框（文档坐标，Y 轴与 viewport 内容对齐）
        double bodyTop = 0.0;
        double bodyBottom = 0.0;
    };

    struct BaseMarginRecord {
        int kind = 0;       // 0 = QTextBlock, 1 = QTextFrame/QTextTable
        int blockNumber = -1;
        int firstPos = 0;
        double baseTopMargin = 0.0;
        double baseBottomMargin = 0.0;
    };

    double zoomScale() const { return zoomPercent_ / 100.0; }
    void applySheetGeometry(double trailingBottomMargin);
    void updateCurrentPageFromViewport();

    QString headerText_;
    QString footerText_;
    bool welcomeMode_ = true;
    bool warmPaperTone_ = false;
    int zoomPercent_ = 100;
    int currentPage_ = 1;
    bool inLayoutPass_ = false;

    double sheetX_ = 16.0;
    double sheetWidth_ = 750.0;
    double padX_ = 52.0;

    std::vector<int> explicitBreakPos_;
    std::vector<int> redRulePos_;
    std::vector<BaseMarginRecord> baseMargins_;
    std::vector<PageSheet> pages_;
};

}  // namespace proofreader
