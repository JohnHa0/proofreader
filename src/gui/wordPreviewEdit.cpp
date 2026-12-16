#include "gui/wordPreviewEdit.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFrame>
#include <QTextTable>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace proofreader {

namespace {
constexpr double kBaseSheetWidth = 748.0;
constexpr double kBaseBodyHeight = 936.0;   // 约 A4 210:297 版心高度（60 + 936 + 60 = 1056）
constexpr double kBaseHeaderZone = 58.0;
constexpr double kBaseFooterZone = 58.0;
constexpr double kBaseDeskGap = 30.0;
constexpr double kBaseOuterTop = 18.0;
constexpr double kBaseOuterBottom = 22.0;
constexpr double kBasePadX = 52.0;
}  // namespace

WordPreviewEdit::WordPreviewEdit(QWidget* parent) : QTextEdit(parent) {
    setObjectName(QStringLiteral("wordPreviewEdit"));
    setReadOnly(true);
    setFrameShape(QFrame::StyledPanel);
    setLineWrapMode(QTextEdit::WidgetWidth);
    document()->setUndoRedoEnabled(false);
    document()->setDocumentMargin(0.0);

    // 视口底色透明，由 paintEvent 底层绘制浅灰办公桌面与独立白纸卡片，不遮挡上层文字与 ExtraSelection
    viewport()->setAutoFillBackground(false);
    QPalette pal = viewport()->palette();
    pal.setColor(QPalette::Base, Qt::transparent);
    viewport()->setPalette(pal);
    setStyleSheet(QStringLiteral(
        "QTextEdit#wordPreviewEdit { background: transparent; border: 1px solid #CBD5E1; border-radius: 6px; }"));
}

void WordPreviewEdit::setPageChrome(const QString& headerText,
                                    const QString& footerText,
                                    bool welcomeMode) {
    headerText_ = headerText.trimmed();
    footerText_ = footerText.trimmed();
    welcomeMode_ = welcomeMode;
}

void WordPreviewEdit::setLayoutMarkers(std::vector<int> explicitPageBreakPositions,
                                       std::vector<int> redBottomRulePositions) {
    explicitBreakPos_ = std::move(explicitPageBreakPositions);
    redRulePos_ = std::move(redBottomRulePositions);
    baseMargins_.clear();

    QTextFrame* root = document()->rootFrame();
    if (!root) return;
    for (auto it = root->begin(); !it.atEnd(); ++it) {
        if (QTextFrame* childFrame = it.currentFrame()) {
            BaseMarginRecord rec;
            rec.kind = 1;
            rec.firstPos = childFrame->firstPosition();
            rec.baseTopMargin = childFrame->frameFormat().topMargin();
            rec.baseBottomMargin = childFrame->frameFormat().bottomMargin();
            baseMargins_.push_back(rec);
        } else {
            const QTextBlock blk = it.currentBlock();
            if (blk.isValid()) {
                BaseMarginRecord rec;
                rec.kind = 0;
                rec.blockNumber = blk.blockNumber();
                rec.firstPos = blk.position();
                rec.baseTopMargin = blk.blockFormat().topMargin();
                rec.baseBottomMargin = blk.blockFormat().bottomMargin();
                baseMargins_.push_back(rec);
            }
        }
    }
}

void WordPreviewEdit::applySheetGeometry(double trailingBottomMargin) {
    const double scale = zoomScale();
    const int vw = std::max(320, viewport()->width());
    const double desiredW = std::round(kBaseSheetWidth * scale);
    sheetWidth_ = std::clamp(desiredW, 300.0, std::max(300.0, static_cast<double>(vw - 24)));
    sheetX_ = std::max(12.0, std::floor((vw - sheetWidth_) * 0.5));
    padX_ = std::clamp(std::round(kBasePadX * scale), 20.0, std::floor(sheetWidth_ * 0.12));

    const double headerH = welcomeMode_ ? std::round(32.0 * scale) : std::round(kBaseHeaderZone * scale);
    const double outerTop = std::round(kBaseOuterTop * scale);
    const double rightSpace = std::max(12.0, vw - (sheetX_ + sheetWidth_));

    QTextFrame* root = document()->rootFrame();
    if (!root) return;
    QTextFrameFormat rf = root->frameFormat();
    rf.setLeftMargin(sheetX_ + padX_);
    rf.setRightMargin(rightSpace + padX_);
    rf.setTopMargin(outerTop + headerH);
    rf.setBottomMargin(std::max(std::round((kBaseOuterBottom + kBaseFooterZone) * scale), trailingBottomMargin));
    root->setFrameFormat(rf);
}

void WordPreviewEdit::rebuildPages() {
    if (inLayoutPass_) return;
    inLayoutPass_ = true;

    const int savedScrollY = verticalScrollBar() ? verticalScrollBar()->value() : 0;
    const int savedScrollX = horizontalScrollBar() ? horizontalScrollBar()->value() : 0;

    const double scale = zoomScale();
    const double outerTop = std::round(kBaseOuterTop * scale);
    const double outerBottom = std::round(kBaseOuterBottom * scale);
    const double headerH = welcomeMode_ ? std::round(32.0 * scale) : std::round(kBaseHeaderZone * scale);
    const double footerH = welcomeMode_ ? std::round(32.0 * scale) : std::round(kBaseFooterZone * scale);
    const double deskGap = std::round(kBaseDeskGap * scale);
    const double pageBodyH = welcomeMode_ ? std::round(560.0 * scale) : std::round(kBaseBodyHeight * scale);

    QTextFrame* root = document()->rootFrame();
    QAbstractTextDocumentLayout* lay = document()->documentLayout();
    if (!root || !lay) {
        inLayoutPass_ = false;
        return;
    }

    // 若尚未显式采集基础段前距（例如欢迎页），即时采集一次
    if (baseMargins_.empty()) {
        setLayoutMarkers(explicitBreakPos_, redRulePos_);
    }

    // 第 1 步：还原自然段前距并应用纸张水平版心，触发一次基准排版测量
    {
        QTextCursor resetCur(document());
        resetCur.beginEditBlock();
        int recIdx = 0;
        for (auto it = root->begin(); !it.atEnd() && recIdx < static_cast<int>(baseMargins_.size()); ++it, ++recIdx) {
            const double naturalTop = baseMargins_[recIdx].baseTopMargin;
            const double naturalBot = baseMargins_[recIdx].baseBottomMargin;
            if (QTextFrame* cf = it.currentFrame()) {
                if (std::abs(cf->frameFormat().topMargin() - naturalTop) > 0.25 ||
                    std::abs(cf->frameFormat().bottomMargin() - naturalBot) > 0.25) {
                    QTextFrameFormat ff = cf->frameFormat();
                    ff.setTopMargin(naturalTop);
                    ff.setBottomMargin(naturalBot);
                    cf->setFrameFormat(ff);
                }
            } else {
                const QTextBlock blk = it.currentBlock();
                if (blk.isValid() && std::abs(blk.blockFormat().topMargin() - naturalTop) > 0.25) {
                    QTextCursor bc(blk);
                    QTextBlockFormat bf = blk.blockFormat();
                    bf.setTopMargin(naturalTop);
                    bc.setBlockFormat(bf);
                }
            }
        }
        resetCur.endEditBlock();
    }
    applySheetGeometry(outerBottom + footerH);
    lay->documentSize();  // 强制同步计算块级坐标

    // 第 2 步：顺序扫描顶层块/表格，综合 DOCX 原生分页信号与 A4 版心高度切分多页
    QSet<int> explicitSet;
    for (int pos : explicitBreakPos_) explicitSet.insert(pos);

    struct PendingGap {
        int recIndex = -1;
        bool onBottomMargin = false;
        double newMargin = 0.0;
    };
    std::vector<PendingGap> gaps;
    pages_.clear();

    double curPageBodyTop = outerTop + headerH;
    double cumulativeShift = 0.0;
    double lastBottom = curPageBodyTop;
    bool prevWasFrame = false;
    int itemIdx = 0;

    for (auto it = root->begin(); !it.atEnd(); ++it, ++itemIdx) {
        QRectF r;
        int startPos = 0;
        int endPos = 0;
        double naturalTop = (itemIdx < static_cast<int>(baseMargins_.size()))
                                ? baseMargins_[itemIdx].baseTopMargin
                                : 0.0;

        bool curIsFrame = false;
        if (QTextFrame* cf = it.currentFrame()) {
            curIsFrame = true;
            r = lay->frameBoundingRect(cf);
            startPos = cf->firstPosition();
            endPos = cf->lastPosition();
        } else {
            const QTextBlock blk = it.currentBlock();
            if (!blk.isValid()) continue;
            r = lay->blockBoundingRect(blk);
            startPos = blk.position();
            endPos = startPos + blk.length();
        }

        double shiftedTop = r.top() + cumulativeShift;
        const double itemH = std::max(1.0, r.height());

        bool explicitBreakHere = false;
        if (!welcomeMode_ && itemIdx > 0) {
            for (int bp : explicitSet) {
                if (bp >= startPos && bp < std::max(startPos + 1, endPos)) {
                    explicitBreakHere = true;
                    break;
                }
            }
        }

        const double usedBefore = std::max(0.0, shiftedTop - curPageBodyTop);
        const bool heightOverflow = !welcomeMode_ && (itemIdx > 0) &&
                                    (usedBefore > 12.0) &&
                                    ((shiftedTop + itemH - curPageBodyTop) > pageBodyH);

        if (explicitBreakHere || heightOverflow) {
            const double pageEndBodyY = curPageBodyTop + std::max(pageBodyH, usedBefore);
            PageSheet ps;
            ps.bodyTop = curPageBodyTop;
            ps.bodyBottom = pageEndBodyY;
            ps.sheetRect = QRectF(sheetX_, curPageBodyTop - headerH,
                                  sheetWidth_, (pageEndBodyY - curPageBodyTop) + headerH + footerH);
            pages_.push_back(ps);

            const double nextPageBodyTop = pageEndBodyY + footerH + deskGap + headerH;
            const double extraGap = std::max(0.0, nextPageBodyTop - shiftedTop);
            if (extraGap > 0.5 && itemIdx < static_cast<int>(baseMargins_.size())) {
                if (prevWasFrame && itemIdx > 0) {
                    // Qt5 QTextDocumentLayout 对紧跟在 QTextTable 之后的块忽略其 topMargin，
                    // 仅累加前序 QTextTable 的 bottomMargin，故将跨页桥接间距施加于上一表格的 bottomMargin！
                    const double prevNatBot = baseMargins_[itemIdx - 1].baseBottomMargin;
                    gaps.push_back(PendingGap{itemIdx - 1, true, prevNatBot + extraGap});
                } else {
                    gaps.push_back(PendingGap{itemIdx, false, naturalTop + extraGap});
                }
                cumulativeShift += extraGap;
                shiftedTop += extraGap;
            }
            curPageBodyTop = nextPageBodyTop;
        }

        lastBottom = std::max(curPageBodyTop, shiftedTop + itemH);
        prevWasFrame = curIsFrame;
    }

    // 闭合最后一页为完整 A4 纸高（若单块超高则自动包容，绝不溢出到灰底）
    const double finalUsed = std::max(0.0, lastBottom - curPageBodyTop);
    const double finalEndBodyY = curPageBodyTop + std::max(pageBodyH, finalUsed);
    PageSheet finalPage;
    finalPage.bodyTop = curPageBodyTop;
    finalPage.bodyBottom = finalEndBodyY;
    finalPage.sheetRect = QRectF(sheetX_, curPageBodyTop - headerH,
                                 sheetWidth_, (finalEndBodyY - curPageBodyTop) + headerH + footerH);
    pages_.push_back(finalPage);

    // 第 3 步：应用跨页桥接间距并补足末页底部纸白
    if (!gaps.empty()) {
        QTextCursor gapCur(document());
        gapCur.beginEditBlock();
        int idx = 0;
        for (auto it = root->begin(); !it.atEnd(); ++it, ++idx) {
            for (const auto& g : gaps) {
                if (g.recIndex != idx) continue;
                if (QTextFrame* cf = it.currentFrame()) {
                    QTextFrameFormat ff = cf->frameFormat();
                    if (g.onBottomMargin) ff.setBottomMargin(g.newMargin);
                    else ff.setTopMargin(g.newMargin);
                    cf->setFrameFormat(ff);
                } else if (!g.onBottomMargin) {
                    const QTextBlock blk = it.currentBlock();
                    if (blk.isValid()) {
                        QTextCursor bc(blk);
                        QTextBlockFormat bf = blk.blockFormat();
                        bf.setTopMargin(g.newMargin);
                        bc.setBlockFormat(bf);
                    }
                }
            }
        }
        gapCur.endEditBlock();
    }

    const double trailingPad = std::max(0.0, finalEndBodyY - lastBottom) + footerH + outerBottom;
    applySheetGeometry(trailingPad);
    lay->documentSize();

    // 还原测量阶段被临时段距重置夹断的滚动条位置
    if (verticalScrollBar() && savedScrollY > 0) {
        verticalScrollBar()->setValue(std::min(savedScrollY, verticalScrollBar()->maximum()));
    }
    if (horizontalScrollBar() && savedScrollX > 0) {
        horizontalScrollBar()->setValue(std::min(savedScrollX, horizontalScrollBar()->maximum()));
    }

    inLayoutPass_ = false;
    updateCurrentPageFromViewport();
    viewport()->update();
}

void WordPreviewEdit::updateCurrentPageFromViewport() {
    const int total = pageCount();
    int found = 1;
    if (!pages_.empty() && verticalScrollBar()) {
        const double anchorY = verticalScrollBar()->value() + viewport()->height() * 0.32;
        for (int i = 0; i < static_cast<int>(pages_.size()); ++i) {
            if (anchorY <= pages_[i].sheetRect.bottom() + 18.0) {
                found = i + 1;
                break;
            }
            found = i + 1;
        }
    }
    currentPage_ = std::clamp(found, 1, total);
    emit pageStatsChanged(currentPage_, total);
}

void WordPreviewEdit::setZoomPercent(int percent) {
    const int clamped = std::clamp(percent, 80, 160);
    if (clamped == zoomPercent_) return;
    zoomPercent_ = clamped;
    emit zoomPercentChanged(zoomPercent_);
}

void WordPreviewEdit::setWarmPaperTone(bool warm) {
    if (warmPaperTone_ == warm) return;
    warmPaperTone_ = warm;
    viewport()->update();
}

void WordPreviewEdit::scrollToPage(int pageNumber) {
    if (pages_.empty() || !verticalScrollBar()) return;
    const int idx = std::clamp(pageNumber, 1, pageCount()) - 1;
    const int targetY = std::max(0, static_cast<int>(std::round(pages_[idx].sheetRect.top() - 10.0)));
    verticalScrollBar()->setValue(targetY);
    updateCurrentPageFromViewport();
}

void WordPreviewEdit::resizeEvent(QResizeEvent* event) {
    QTextEdit::resizeEvent(event);
    rebuildPages();
}

void WordPreviewEdit::scrollContentsBy(int dx, int dy) {
    QTextEdit::scrollContentsBy(dx, dy);
    updateCurrentPageFromViewport();
    viewport()->update();
}

void WordPreviewEdit::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta != 0) {
            const int step = (delta > 0) ? 10 : -10;
            setZoomPercent(zoomPercent_ + step);
            event->accept();
            return;
        }
    }
    QTextEdit::wheelEvent(event);
}

void WordPreviewEdit::paintEvent(QPaintEvent* event) {
    {
        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing, true);

        // 1. 绘制类 Word 浅灰办公桌面背景（宣纸护眼模式下略带暖灰协调质感）
        p.fillRect(event->rect(), warmPaperTone_ ? QColor(225, 220, 210) : QColor(226, 231, 239));

        const double scrollX = horizontalScrollBar() ? horizontalScrollBar()->value() : 0.0;
        const double scrollY = verticalScrollBar() ? verticalScrollBar()->value() : 0.0;
        const double scale = zoomScale();
        const double headerH = welcomeMode_ ? std::round(32.0 * scale) : std::round(kBaseHeaderZone * scale);
        const double footerH = welcomeMode_ ? std::round(32.0 * scale) : std::round(kBaseFooterZone * scale);

        QFont chromeFont = font();
        chromeFont.setPointSizeF(std::max(8.5, 9.5 * scale));
        p.setFont(chromeFont);

        const int totalPages = pageCount();

        // 2. 逐页绘制独立白纸卡片、立体阴影、页眉、页脚与公文规范页码
        for (int i = 0; i < static_cast<int>(pages_.size()); ++i) {
            const QRectF sr = pages_[i].sheetRect.translated(-scrollX, -scrollY);
            if (sr.bottom() < event->rect().top() - 16.0 ||
                sr.top() > event->rect().bottom() + 16.0) {
                continue;
            }

            // 纸张柔和立体投影
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(15, 23, 42, 18));
            p.drawRoundedRect(sr.translated(0.0, 3.0).adjusted(-1.0, -1.0, 2.0, 2.0), 2.0, 2.0);
            p.setBrush(QColor(15, 23, 42, 10));
            p.drawRoundedRect(sr.translated(0.0, 1.5).adjusted(-2.0, -1.0, 3.0, 3.0), 3.0, 3.0);

            // A4 纸面（纯白公文纸 #FFFFFF 或 温润护眼宣纸 #F6F0E1）与细灰纸边
            p.setBrush(warmPaperTone_ ? QColor(246, 240, 225) : QColor(255, 255, 255));
            p.setPen(QPen(warmPaperTone_ ? QColor(212, 202, 180) : QColor(203, 213, 225), 1.0));
            p.drawRect(sr);

            if (welcomeMode_) continue;

            const double contentLeft = sr.left() + padX_;
            const double contentRight = sr.right() - padX_;
            const double contentW = std::max(60.0, contentRight - contentLeft);

            // 页眉区域（含可选文档页眉文字 + 页眉浅分隔线）
            const QRectF headerRect(contentLeft, sr.top() + std::round(14.0 * scale),
                                    contentW, std::max(18.0, headerH - std::round(22.0 * scale)));
            if (!headerText_.isEmpty()) {
                p.setPen(QColor(100, 116, 139));
                const QString elided = p.fontMetrics().elidedText(
                    headerText_, Qt::ElideRight, static_cast<int>(contentW * 0.82));
                p.drawText(headerRect, Qt::AlignLeft | Qt::AlignBottom, elided);
                p.setPen(QPen(QColor(226, 232, 240), 1.0));
                p.drawLine(QPointF(contentLeft, headerRect.bottom() + 4.0),
                           QPointF(contentRight, headerRect.bottom() + 4.0));
            } else if (totalPages > 1) {
                // 无自定义页眉的多页文档：在右上角显示极浅页序角标，辅助原生翻页定位
                p.setPen(QColor(148, 163, 184));
                p.drawText(headerRect, Qt::AlignRight | Qt::AlignBottom,
                           QString::fromUtf8("第 %1 / %2 页").arg(i + 1).arg(totalPages));
            }

            // 页脚区域（支持原文档页脚，或按 GB/T 9704 奇右偶左绘制“— k —”公文页码）
            const QRectF footerRect(contentLeft, sr.bottom() - footerH + std::round(8.0 * scale),
                                    contentW, std::max(18.0, footerH - std::round(22.0 * scale)));
            p.setPen(QPen(QColor(241, 245, 249), 1.0));
            p.drawLine(QPointF(contentLeft, footerRect.top() - 2.0),
                       QPointF(contentRight, footerRect.top() - 2.0));

            p.setPen(QColor(100, 116, 139));
            const QString pageNumStr = QString::fromUtf8("— %1 —").arg(i + 1);
            if (!footerText_.isEmpty()) {
                const QString elidedF = p.fontMetrics().elidedText(
                    footerText_, Qt::ElideRight, static_cast<int>(contentW * 0.72));
                p.drawText(footerRect, Qt::AlignLeft | Qt::AlignTop, elidedF);
                p.drawText(footerRect, Qt::AlignRight | Qt::AlignTop, pageNumStr);
            } else {
                const Qt::Alignment numAlign =
                    (totalPages == 1) ? Qt::AlignHCenter
                                      : (((i + 1) % 2 == 1) ? Qt::AlignRight : Qt::AlignLeft);
                p.drawText(footerRect, numAlign | Qt::AlignTop, pageNumStr);
            }
        }

        // 3. 绘制公文版头红色分隔横线（w:pBdr/w:bottom 红色双线风格）
        if (!welcomeMode_ && !redRulePos_.empty()) {
            if (QAbstractTextDocumentLayout* lay = document()->documentLayout()) {
                for (int pos : redRulePos_) {
                    const QTextBlock blk = document()->findBlock(pos);
                    if (!blk.isValid()) continue;
                    const QRectF br = lay->blockBoundingRect(blk).translated(-scrollX, -scrollY);
                    const double y = br.bottom() + 3.0;
                    const double x1 = sheetX_ - scrollX + padX_;
                    const double x2 = sheetX_ - scrollX + sheetWidth_ - padX_;
                    p.setPen(QPen(QColor(220, 38, 38), std::max(1.5, 1.8 * scale)));
                    p.drawLine(QPointF(x1, y), QPointF(x2, y));
                    p.setPen(QPen(QColor(220, 38, 38), 0.8));
                    p.drawLine(QPointF(x1, y + 3.0), QPointF(x2, y + 3.0));
                }
            }
        }
    }

    // 4. 调用原生 QTextEdit 绘制正文段落、QTextTable 网格、选区与问题高亮波浪线
    QTextEdit::paintEvent(event);
}

}  // namespace proofreader
