#pragma once
// “小而精美”统一微设计系统与纯代码高清矢量图标生成器（零外部图片依赖，原生支持 HiDPI 缩放）。
#include <QColor>
#include <QIcon>
#include <QString>

namespace proofreader {

enum class UiIcon {
    OpenDoc,
    QuickCheck,
    DeepModel,
    Cancel,
    ExportDoc,
    Report,
    Batch,
    Settings,
    Search,
    SwapDiff,
    PaperTone,
    ExternalOpen,
    Undo,
    CheckCircle,
    NextArrow
};

struct UiTheme {
    static QIcon icon(UiIcon kind, const QColor& color = QColor(51, 65, 85), int sizePx = 16);
    static QString mainWindowStyleSheet();
    static QString dialogStyleSheet();
};

}  // namespace proofreader
