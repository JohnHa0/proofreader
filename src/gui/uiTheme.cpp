#include "gui/uiTheme.h"

#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>

namespace proofreader {

namespace {
QPixmap renderVectorPixmap(UiIcon kind, const QColor& color, int logicalSize, qreal dpr) {
    const int px = qMax(16, qRound(logicalSize * dpr));
    QPixmap pm(px, px);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    // 统一在 16x16 逻辑坐标系中绘制，自动适配任意尺寸与 HiDPI 倍率
    const qreal scale = logicalSize / 16.0;
    p.scale(scale, scale);

    QPen pen(color, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (kind) {
        case UiIcon::OpenDoc: {
            QPainterPath folder;
            folder.moveTo(2.0, 4.5);
            folder.lineTo(6.0, 4.5);
            folder.lineTo(7.4, 6.0);
            folder.lineTo(14.0, 6.0);
            folder.lineTo(14.0, 12.8);
            folder.lineTo(2.0, 12.8);
            folder.closeSubpath();
            p.drawPath(folder);
            break;
        }
        case UiIcon::QuickCheck: {
            QPainterPath shield;
            shield.moveTo(8.0, 1.8);
            shield.lineTo(13.2, 3.8);
            shield.lineTo(13.2, 8.2);
            shield.quadTo(13.2, 12.2, 8.0, 14.3);
            shield.quadTo(2.8, 12.2, 2.8, 8.2);
            shield.lineTo(2.8, 3.8);
            shield.closeSubpath();
            p.drawPath(shield);
            QPainterPath tick;
            tick.moveTo(5.6, 8.1);
            tick.lineTo(7.4, 9.9);
            tick.lineTo(10.6, 6.3);
            p.drawPath(tick);
            break;
        }
        case UiIcon::DeepModel: {
            // 四角星芒 + 微星（轻量 AI 协同标识）
            QPainterPath star;
            star.moveTo(7.5, 2.0);
            star.quadTo(7.7, 6.3, 12.0, 6.5);
            star.quadTo(7.7, 6.7, 7.5, 11.0);
            star.quadTo(7.3, 6.7, 3.0, 6.5);
            star.quadTo(7.3, 6.3, 7.5, 2.0);
            p.drawPath(star);
            p.drawLine(QPointF(12.3, 10.6), QPointF(12.3, 13.8));
            p.drawLine(QPointF(10.7, 12.2), QPointF(13.9, 12.2));
            break;
        }
        case UiIcon::Cancel: {
            p.drawEllipse(QRectF(2.5, 2.5, 11.0, 11.0));
            p.drawLine(QPointF(5.8, 5.8), QPointF(10.2, 10.2));
            p.drawLine(QPointF(10.2, 5.8), QPointF(5.8, 10.2));
            break;
        }
        case UiIcon::ExportDoc: {
            QPainterPath doc;
            doc.moveTo(3.2, 2.2);
            doc.lineTo(9.8, 2.2);
            doc.lineTo(12.8, 5.2);
            doc.lineTo(12.8, 13.8);
            doc.lineTo(3.2, 13.8);
            doc.closeSubpath();
            p.drawPath(doc);
            QPainterPath tick;
            tick.moveTo(5.6, 9.2);
            tick.lineTo(7.3, 10.9);
            tick.lineTo(10.5, 7.5);
            p.drawPath(tick);
            break;
        }
        case UiIcon::Report: {
            p.drawRoundedRect(QRectF(2.8, 2.2, 10.4, 11.6), 1.6, 1.6);
            p.drawLine(QPointF(5.5, 11.0), QPointF(5.5, 8.6));
            p.drawLine(QPointF(8.0, 11.0), QPointF(8.0, 6.2));
            p.drawLine(QPointF(10.5, 11.0), QPointF(10.5, 7.4));
            break;
        }
        case UiIcon::Batch: {
            p.drawRoundedRect(QRectF(2.4, 4.4, 8.8, 9.2), 1.4, 1.4);
            QPainterPath back;
            back.moveTo(5.2, 4.2);
            back.lineTo(5.2, 2.5);
            back.lineTo(13.4, 2.5);
            back.lineTo(13.4, 11.2);
            back.lineTo(11.4, 11.2);
            p.drawPath(back);
            break;
        }
        case UiIcon::Settings: {
            p.drawLine(QPointF(2.5, 4.5), QPointF(13.5, 4.5));
            p.drawLine(QPointF(2.5, 8.0), QPointF(13.5, 8.0));
            p.drawLine(QPointF(2.5, 11.5), QPointF(13.5, 11.5));
            p.setBrush(Qt::white);
            p.drawEllipse(QPointF(6.0, 4.5), 1.6, 1.6);
            p.drawEllipse(QPointF(10.5, 8.0), 1.6, 1.6);
            p.drawEllipse(QPointF(5.2, 11.5), 1.6, 1.6);
            break;
        }
        case UiIcon::Search: {
            p.drawEllipse(QPointF(7.0, 7.0), 4.1, 4.1);
            p.drawLine(QPointF(10.1, 10.1), QPointF(13.5, 13.5));
            break;
        }
        case UiIcon::SwapDiff: {
            p.drawLine(QPointF(2.5, 5.5), QPointF(13.0, 5.5));
            p.drawLine(QPointF(10.5, 3.3), QPointF(13.2, 5.5));
            p.drawLine(QPointF(10.5, 7.7), QPointF(13.2, 5.5));
            p.drawLine(QPointF(13.5, 10.5), QPointF(3.0, 10.5));
            p.drawLine(QPointF(5.5, 8.3), QPointF(2.8, 10.5));
            p.drawLine(QPointF(5.5, 12.7), QPointF(2.8, 10.5));
            break;
        }
        case UiIcon::PaperTone: {
            p.drawEllipse(QPointF(8.0, 8.0), 3.1, 3.1);
            p.drawLine(QPointF(8.0, 2.1), QPointF(8.0, 3.4));
            p.drawLine(QPointF(8.0, 12.6), QPointF(8.0, 13.9));
            p.drawLine(QPointF(2.1, 8.0), QPointF(3.4, 8.0));
            p.drawLine(QPointF(12.6, 8.0), QPointF(13.9, 8.0));
            break;
        }
        case UiIcon::ExternalOpen: {
            QPainterPath box;
            box.moveTo(7.2, 3.2);
            box.lineTo(3.2, 3.2);
            box.lineTo(3.2, 12.8);
            box.lineTo(12.8, 12.8);
            box.lineTo(12.8, 8.8);
            p.drawPath(box);
            p.drawLine(QPointF(7.8, 8.2), QPointF(13.2, 2.8));
            p.drawLine(QPointF(9.6, 2.8), QPointF(13.2, 2.8));
            p.drawLine(QPointF(13.2, 2.8), QPointF(13.2, 6.4));
            break;
        }
        case UiIcon::Undo: {
            QPainterPath arc;
            arc.moveTo(3.2, 6.5);
            arc.lineTo(7.5, 6.5);
            arc.quadTo(12.8, 6.5, 12.8, 10.2);
            arc.quadTo(12.8, 13.2, 8.2, 13.2);
            arc.lineTo(5.2, 13.2);
            p.drawPath(arc);
            p.drawLine(QPointF(3.2, 6.5), QPointF(5.8, 4.1));
            p.drawLine(QPointF(3.2, 6.5), QPointF(5.8, 8.9));
            break;
        }
        case UiIcon::CheckCircle: {
            p.drawEllipse(QRectF(2.3, 2.3, 11.4, 11.4));
            QPainterPath tick;
            tick.moveTo(5.4, 8.1);
            tick.lineTo(7.3, 10.0);
            tick.lineTo(10.8, 6.2);
            p.drawPath(tick);
            break;
        }
        case UiIcon::NextArrow: {
            p.drawLine(QPointF(8.0, 3.2), QPointF(8.0, 12.6));
            p.drawLine(QPointF(5.0, 9.8), QPointF(8.0, 12.8));
            p.drawLine(QPointF(11.0, 9.8), QPointF(8.0, 12.8));
            break;
        }
    }
    return pm;
}

QString sharedScrollAndControlQss() {
    return QStringLiteral(
        "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px 1px 2px 1px; }"
        "QScrollBar::handle:vertical { background: #CBD5E1; min-height: 28px; border-radius: 3px; }"
        "QScrollBar::handle:vertical:hover { background: #94A3B8; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
        "QScrollBar:horizontal { background: transparent; height: 8px; margin: 1px 2px 1px 2px; }"
        "QScrollBar::handle:horizontal { background: #CBD5E1; min-width: 28px; border-radius: 3px; }"
        "QScrollBar::handle:horizontal:hover { background: #94A3B8; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }"
        "QLineEdit, QComboBox { "
        "  background: #FFFFFF; border: 1px solid #D5DEE9; border-radius: 6px; "
        "  padding: 4px 8px; min-height: 22px; color: #1E293B; }"
        "QComboBox { padding-right: 24px; }"
        "QSpinBox, QDoubleSpinBox { "
        "  background: #FFFFFF; border: 1px solid #D5DEE9; border-radius: 6px; "
        "  padding: 3px 20px 3px 8px; min-height: 22px; color: #1E293B; }"
        "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color: #2563EB; }"
        "QComboBox::drop-down { border: none; width: 20px; }"
        "QPushButton { background: #FFFFFF; border: 1px solid #D1D9E4; border-radius: 6px; "
        "  padding: 5px 12px; min-height: 20px; color: #1E293B; font-weight: 500; }"
        "QPushButton:hover { background: #F8FAFC; border-color: #94A3B8; }"
        "QPushButton:pressed { background: #EEF2F6; }"
        "QPushButton:disabled { color: #94A3B8; background: #F8FAFC; border-color: #E2E8F0; }"
        "QPushButton#primaryBtn { background: #2563EB; color: #FFFFFF; border-color: #1D4ED8; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background: #1D4ED8; }"
        "QPushButton#primaryBtn:disabled { background: #BFDBFE; border-color: #BFDBFE; color: #FFFFFF; }"
        "QPushButton#successBtn { background: #059669; color: #FFFFFF; border-color: #047857; font-weight: 600; }"
        "QPushButton#successBtn:hover { background: #047857; }"
        "QPushButton#successBtn:disabled { background: #A7F3D0; border-color: #A7F3D0; color: #FFFFFF; }"
        "QPushButton#subtleBtn { background: #F8FAFC; color: #475569; border-color: #E2E8F0; }"
        "QPushButton#subtleBtn:hover { background: #F1F5F9; color: #1E293B; border-color: #CBD5E1; }"
        "QHeaderView::section { background: #F8FAFC; border: none; border-bottom: 1px solid #E2E8F0; "
        "  padding: 6px 8px; font-weight: 600; color: #475569; }");
}
}  // namespace

QIcon UiTheme::icon(UiIcon kind, const QColor& color, int sizePx) {
    QIcon ic;
    const QColor disabledColor(148, 163, 184);
    for (qreal dpr : {1.0, 2.0}) {
        ic.addPixmap(renderVectorPixmap(kind, color, sizePx, dpr), QIcon::Normal, QIcon::Off);
        ic.addPixmap(renderVectorPixmap(kind, disabledColor, sizePx, dpr), QIcon::Disabled, QIcon::Off);
    }
    return ic;
}

QString UiTheme::mainWindowStyleSheet() {
    return QStringLiteral(
        "QMainWindow { background: #F3F6FA; }"
        "QMenuBar { background: #FFFFFF; border-bottom: 1px solid #EAEFF5; padding: 2px 8px; color: #1E293B; }"
        "QMenuBar::item { padding: 4px 10px; border-radius: 5px; }"
        "QMenuBar::item:selected { background: #EFF6FF; color: #1D4ED8; }"
        "QMenu { background: #FFFFFF; border: 1px solid #D5DEE9; border-radius: 8px; padding: 5px; }"
        "QMenu::item { padding: 6px 24px 6px 12px; border-radius: 5px; color: #1E293B; }"
        "QMenu::item:selected { background: #EFF6FF; color: #1D4ED8; }"
        "QMenu::item:disabled { color: #94A3B8; }"
        "QToolBar { background: #FFFFFF; border-bottom: 1px solid #E2E8F0; spacing: 6px; padding: 6px 12px; }"
        "QToolBar::separator { background: #E2E8F0; width: 1px; margin: 4px 4px; }"
        "QToolButton { padding: 5px 10px; border-radius: 6px; color: #1E293B; font-weight: 500; border: 1px solid transparent; }"
        "QToolButton:hover { background: #F1F5F9; border-color: #E2E8F0; }"
        "QToolButton:disabled { color: #94A3B8; }"
        "QToolButton#toolbarPrimaryBtn { background: #2563EB; color: #FFFFFF; border: 1px solid #1D4ED8; font-weight: 600; padding: 5px 13px; }"
        "QToolButton#toolbarPrimaryBtn:hover { background: #1D4ED8; }"
        "QToolButton#toolbarPrimaryBtn:disabled { background: #DBEAFE; border-color: #DBEAFE; color: #93C5FD; }"
        "QToolButton#toolbarModelBtn { background: #EEF2FF; color: #3730A3; border: 1px solid #C7D2FE; font-weight: 600; padding: 5px 11px; }"
        "QToolButton#toolbarModelBtn:hover { background: #E0E7FF; border-color: #A5B4FC; }"
        "QToolButton#toolbarModelBtn:disabled { background: #F8FAFC; border-color: #E2E8F0; color: #94A3B8; }"
        "QWidget#studioPreviewBar { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 8px; }"
        "QWidget#inspectorDock { background: #FFFFFF; border: 1px solid #DCE4EE; border-radius: 9px; }"
        "QWidget#rightPanelCard { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 9px; }"
        "QTextEdit { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 8px; "
        "  padding: 12px 16px; selection-background-color: #BFDBFE; color: #1E293B; }"
        "QTextEdit#wordPreviewEdit { background: transparent; border: 1px solid #D5DEE9; "
        "  border-radius: 9px; padding: 0px; selection-background-color: #BFDBFE; color: #1E293B; }"
        "QTreeWidget { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 8px; "
        "  alternate-background-color: #FAFBFD; outline: none; }"
        "QTreeWidget::item { padding: 6px 4px; border-bottom: 1px solid #F1F5F9; }"
        "QTreeWidget::item:selected { background: #DBEAFE; color: #1E3A8A; }"
        "QPushButton[metricPill=\"true\"] { background: #F8FAFC; border: 1px solid #E2E8F0; "
        "  border-radius: 12px; padding: 3px 10px; font-size: 12px; font-weight: 500; color: #475569; }"
        "QPushButton[metricPill=\"true\"]:hover { background: #F1F5F9; border-color: #CBD5E1; }"
        "QPushButton[metricPill=\"true\"]:checked { background: #EFF6FF; border-color: #60A5FA; color: #1D4ED8; font-weight: 600; }"
        "QPushButton#pillToggleBtn { background: #F8FAFC; border: 1px solid #DCE4EE; border-radius: 6px; padding: 3px 9px; min-height: 18px; font-size: 12px; color: #334155; }"
        "QPushButton#pillToggleBtn:checked { background: #FEF3C7; border: 1px solid #F59E0B; color: #92400E; font-weight: 600; }"
        "QPushButton#pageNavBtn { background: #FFFFFF; border: 1px solid #D1D9E4; border-radius: 6px; padding: 2px 0px; min-height: 18px; font-size: 14px; font-weight: 600; color: #334155; }"
        "QPushButton#pageNavBtn:disabled { background: #F8FAFC; border-color: #E2E8F0; color: #CBD5E1; }"
        "QStatusBar { background: #FFFFFF; border-top: 1px solid #E2E8F0; color: #475569; font-size: 12px; }"
        "QStatusBar::item { border: none; }"
        "QProgressBar { border: 1px solid #CBD5E1; border-radius: 5px; text-align: center; background: #F1F5F9; height: 14px; font-size: 11px; }"
        "QProgressBar::chunk { background: #2563EB; border-radius: 4px; }")
        + sharedScrollAndControlQss();
}

QString UiTheme::dialogStyleSheet() {
    return QStringLiteral(
        "QDialog { background: #F5F7FB; }"
        "QTabWidget::pane { border: 1px solid #E2E8F0; border-radius: 8px; background: #FFFFFF; padding: 10px; }"
        "QTabBar::tab { background: #EEF2F7; border: 1px solid #E2E8F0; border-bottom: none; "
        "  padding: 7px 16px; margin-right: 4px; border-top-left-radius: 7px; border-top-right-radius: 7px; color: #475569; }"
        "QTabBar::tab:selected { background: #FFFFFF; color: #1D4ED8; font-weight: 600; }"
        "QGroupBox { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 8px; "
        "  margin-top: 10px; padding-top: 12px; font-weight: 600; color: #1E293B; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; }"
        "QTableWidget, QListWidget, QTextEdit { background: #FFFFFF; border: 1px solid #DCE4EE; border-radius: 7px; outline: none; }"
        "QTableWidget::item { padding: 4px 6px; }"
        "QTableWidget::item:selected, QListWidget::item:selected { background: #DBEAFE; color: #1E3A8A; }")
        + sharedScrollAndControlQss();
}

}  // namespace proofreader
