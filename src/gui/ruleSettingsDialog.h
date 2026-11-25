#pragma once
// 规则组与严重度开关面板（GUI）。
// 完全离线，读写用户目录 user-rules-override.json，不改动内置规则包。
#include "rules/ruleMetadata.h"

#include <QDialog>
#include <QString>
#include <map>
#include <vector>

class QLabel;
class QPushButton;
class QTableWidget;

namespace proofreader {

class RuleSettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit RuleSettingsDialog(const QString& overridePath, QWidget* parent = nullptr);

    void setRuleOverride(const std::string& ruleId, bool enabled, const std::string& severity = "");
    std::map<std::string, rules::RuleOverride> currentOverrides() const;
    bool saveToFile(QString* errorOut = nullptr) const;

private slots:
    void onEnableAll();
    void onResetDefaults();
    void onSaveClicked();

private:
    void loadRulesAndOverrides();
    void populateTable();

    QString overridePath_;
    rules::RulePack basePack_;
    std::map<std::string, rules::RuleOverride> overrides_;

    QTableWidget* table_ = nullptr;
    QLabel* pathLabel_ = nullptr;
    QPushButton* enableAllBtn_ = nullptr;
    QPushButton* resetBtn_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

}  // namespace proofreader
