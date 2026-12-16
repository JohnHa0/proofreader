#pragma once
#include <QDialog>

namespace proofreader {

// 内置离线使用手册与说明文档查看器（汇总操作指南、21 类规则、导出与 CLI、模型边界及版权说明）
class HelpManualDialog : public QDialog {
    Q_OBJECT
public:
    explicit HelpManualDialog(QWidget* parent = nullptr);
};

}  // namespace proofreader
