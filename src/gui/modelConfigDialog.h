#pragma once
// 离线中文纠错（CSC）模型包安装与配置界面（GUI）。
// 完全离线，不联网下载任何权重；支持导入本地模型包目录、校验 manifest.json 与 SHA256。
#include <QDialog>
#include <QString>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTextEdit;

namespace proofreader {

class ModelConfigDialog : public QDialog {
    Q_OBJECT
public:
    explicit ModelConfigDialog(const QString& configPath, QWidget* parent = nullptr);

    void setModelPackDir(const QString& dir, bool enabled = true);
    QString modelPackDir() const;
    bool isModelEnabled() const;
    bool saveToFile(QString* errorOut = nullptr) const;

private slots:
    void onBrowseDir();
    void onClearDir();
    void onVerifyClicked();
    void onSaveClicked();

private:
    void loadFromFile();
    void runValidation();

    QString configPath_;
    QCheckBox* enableChk_ = nullptr;
    QLineEdit* dirEdit_ = nullptr;
    QSpinBox* threadsSpin_ = nullptr;
    QLabel* runtimeStatusLabel_ = nullptr;
    QLabel* validationBadge_ = nullptr;
    QTextEdit* manifestDetailEdit_ = nullptr;
    QLabel* pathLabel_ = nullptr;
    QPushButton* browseBtn_ = nullptr;
    QPushButton* clearBtn_ = nullptr;
    QPushButton* verifyBtn_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

}  // namespace proofreader
