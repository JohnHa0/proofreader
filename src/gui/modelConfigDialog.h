#pragma once
// 离线中文纠错（CSC）模型与多槽位扩展引擎管理中心（v0.6.0）。
// 完全离线，不联网下载任何权重；
//   - Tab 1：本地 RBT3 / ALBERT Tiny / MacBERT4CSC 模型包，体积按实际文件显示，
//     支持自动发现本地模型包、一键切换、置信度阈值、音形混淆集守卫及实时 Ort::Session 加载校验；
//   - Tab 2（扩展预留管理）：ELECTRA-Small 疑似判错、KenLM 统计语言模型、GGUF 微型语病模型槽位管理。
#include "inference/modelConfig.h"

#include <QDialog>
#include <QString>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTextEdit;

namespace proofreader {

class ModelConfigDialog : public QDialog {
    Q_OBJECT
public:
    explicit ModelConfigDialog(const QString& configPath, QWidget* parent = nullptr);

    void setModelPackDir(const QString& dir, bool enabled = true);
    void setExtensionSlotConfig(const QString& slotId, const QString& packDir,
                                const QString& extraParam = QString(), bool enabled = false);
    QString modelPackDir() const;
    bool isModelEnabled() const;
    ModelRuntimeConfig runtimeConfig() const;
    bool saveToFile(QString* errorOut = nullptr) const;

private slots:
    void onBrowseDir();
    void onClearDir();
    void onApplyPresetClicked();
    void onVerifyClicked();
    void onSaveClicked();

private:
    struct ExtSlotWidgets {
        std::string slotId;
        std::string displayName;
        QCheckBox* enabledChk = nullptr;
        QLineEdit* dirEdit = nullptr;
        QLineEdit* paramEdit = nullptr;
        QLabel* statusLbl = nullptr;
    };

    void loadFromFile();
    void populateDiscoveredPresets();
    void refreshExtensionStatuses();
    void runValidation();

    QString configPath_;
    unsigned validationGeneration_ = 0;
    QTabWidget* tabs_ = nullptr;

    // 主引擎控件
    QCheckBox* enableChk_ = nullptr;
    QComboBox* activeBackendCombo_ = nullptr;
    QComboBox* presetCombo_ = nullptr;
    QPushButton* applyPresetBtn_ = nullptr;
    QLineEdit* dirEdit_ = nullptr;
    QSpinBox* threadsSpin_ = nullptr;
    QDoubleSpinBox* confidenceSpin_ = nullptr;
    QCheckBox* confusionChk_ = nullptr;
    QComboBox* strategyCombo_ = nullptr;
    QComboBox* accuracyProfileCombo_ = nullptr;
    QCheckBox* suspectOnlyChk_ = nullptr;
    QCheckBox* contextReviewChk_ = nullptr;
    QLineEdit* contextDirEdit_ = nullptr;
    QLabel* runtimeStatusLabel_ = nullptr;
    QLabel* validationBadge_ = nullptr;
    QTextEdit* manifestDetailEdit_ = nullptr;
    QLabel* pathLabel_ = nullptr;
    QPushButton* browseBtn_ = nullptr;
    QPushButton* clearBtn_ = nullptr;
    QPushButton* verifyBtn_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;

    // 预留扩展槽位控件
    std::vector<ExtSlotWidgets> extWidgets_;
};

}  // namespace proofreader
