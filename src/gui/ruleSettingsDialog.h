#pragma once
// 规则包查看、导入更新与规则组/严重度管理面板（GUI）。
// 完全离线，读写用户目录 user-rules-pack.json 与 user-rules-override.json，不改动内置资源。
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
    explicit RuleSettingsDialog(const QString& overridePath,
                                const QString& userRulesPackPath = QString(),
                                QWidget* parent = nullptr);

    void applyPreset(const QString& preset);
    void setRuleOverride(const std::string& ruleId, bool enabled, const std::string& severity = "");
    std::map<std::string, rules::RuleOverride> currentOverrides() const;
    bool importRulePackFromFile(const QString& jsonPath, QString* errorOut = nullptr);
    bool resetToBuiltInPack();
    const rules::RulePack& activeRulePack() const { return basePack_; }
    bool saveToFile(QString* errorOut = nullptr) const;

private slots:
    void onImportRulePack();
    void onResetBuiltInPack();
    void onEnableAll();
    void onResetDefaults();
    void onSaveClicked();
    void onRowSelectionChanged();

private:
    void loadRulesAndOverrides();
    void populateTable();
    void updatePackSummary();

    QString overridePath_;
    QString userRulesPackPath_;
    bool usingCustomPack_ = false;
    rules::RulePack basePack_;
    std::map<std::string, rules::RuleOverride> overrides_;

    QLabel* packInfoLabel_ = nullptr;
    QPushButton* importPackBtn_ = nullptr;
    QPushButton* resetPackBtn_ = nullptr;
    QTableWidget* table_ = nullptr;
    QLabel* ruleMetaLabel_ = nullptr;
    QLabel* pathLabel_ = nullptr;
    QPushButton* enableAllBtn_ = nullptr;
    QPushButton* resetBtn_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

}  // namespace proofreader
