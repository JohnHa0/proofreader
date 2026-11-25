#include "gui/ruleSettingsDialog.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QVBoxLayout>

namespace proofreader {

namespace {
QString categoryLabel(const std::string& cat) {
    if (cat == "punctuation") return QString::fromUtf8("标点符号");
    if (cat == "word") return QString::fromUtf8("重复字词");
    if (cat == "format") return QString::fromUtf8("空白格式");
    if (cat == "date") return QString::fromUtf8("日期表达");
    if (cat == "structure") return QString::fromUtf8("标题与结构");
    if (cat == "terminology") return QString::fromUtf8("专名词典");
    if (cat == "spell") return QString::fromUtf8("英文拼写");
    if (cat == "consistency") return QString::fromUtf8("全文一致性");
    return QString::fromStdString(cat);
}

QString sevName(const std::string& sev) {
    if (sev == "error") return QString::fromUtf8("错误");
    if (sev == "warning") return QString::fromUtf8("警告");
    if (sev == "suggestion") return QString::fromUtf8("建议");
    return QString::fromStdString(sev);
}

QComboBox* makeSeverityCombo(const std::string& defaultSev, const std::string& overrideSev) {
    auto* cb = new QComboBox;
    cb->addItem(QString::fromUtf8("默认 (%1)").arg(sevName(defaultSev)), QString());
    cb->addItem(QString::fromUtf8("错误 (error)"), QStringLiteral("error"));
    cb->addItem(QString::fromUtf8("警告 (warning)"), QStringLiteral("warning"));
    cb->addItem(QString::fromUtf8("建议 (suggestion)"), QStringLiteral("suggestion"));
    if (!overrideSev.empty()) {
        const int idx = cb->findData(QString::fromStdString(overrideSev));
        if (idx >= 0) cb->setCurrentIndex(idx);
    }
    return cb;
}
}  // namespace

RuleSettingsDialog::RuleSettingsDialog(const QString& overridePath, QWidget* parent)
    : QDialog(parent), overridePath_(overridePath) {
    setWindowTitle(QString::fromUtf8("规则组与严重度设置"));
    resize(880, 520);
    setStyleSheet(QString::fromUtf8(
        "QDialog { background: #F7F9FC; }"
        "QTableWidget { background: #FFFFFF; border: 1px solid #CFD8E3; border-radius: 6px; }"
        "QHeaderView::section { background: #F1F5F9; border: none; border-bottom: 1px solid #DCE3EC; "
        "  padding: 6px; font-weight: 600; color: #334155; }"
        "QPushButton { background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 4px; "
        "  padding: 5px 12px; color: #1E293B; }"
        "QPushButton:hover { background: #F1F5F9; border-color: #94A3B8; }"
        "QPushButton#primaryBtn { background: #2563EB; color: #FFFFFF; border-color: #1D4ED8; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background: #1D4ED8; }"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto* tip = new QLabel(QString::fromUtf8(
        "可根据部门要求或审校场景，启停指定检查规则或调整提示严重度；"
        "设置保存至用户目录，将在下次校审时自动生效。"));
    tip->setWordWrap(true);
    tip->setStyleSheet(QString::fromUtf8("color: #475569; font-size: 12px;"));
    layout->addWidget(tip);

    table_ = new QTableWidget(0, 5);
    table_->setHorizontalHeaderLabels(QStringList()
        << QString::fromUtf8("启用")
        << QString::fromUtf8("规则编号")
        << QString::fromUtf8("类别")
        << QString::fromUtf8("严重度级别")
        << QString::fromUtf8("规则依据与说明"));
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->verticalHeader()->setVisible(false);
    layout->addWidget(table_, 1);

    auto* bottom = new QHBoxLayout;
    enableAllBtn_ = new QPushButton(QString::fromUtf8("全部启用"));
    resetBtn_ = new QPushButton(QString::fromUtf8("恢复默认"));
    pathLabel_ = new QLabel(QString::fromUtf8("配置路径：") + overridePath_);
    pathLabel_->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 11px;"));
    pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    saveBtn_ = new QPushButton(QString::fromUtf8("保存并生效"));
    saveBtn_->setObjectName(QStringLiteral("primaryBtn"));
    cancelBtn_ = new QPushButton(QString::fromUtf8("取消"));

    bottom->addWidget(enableAllBtn_);
    bottom->addWidget(resetBtn_);
    bottom->addWidget(pathLabel_, 1);
    bottom->addWidget(saveBtn_);
    bottom->addWidget(cancelBtn_);
    layout->addLayout(bottom);

    connect(enableAllBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onEnableAll);
    connect(resetBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onResetDefaults);
    connect(saveBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onSaveClicked);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);

    loadRulesAndOverrides();
    populateTable();
}

void RuleSettingsDialog::loadRulesAndOverrides() {
    std::vector<std::string> warns;
    const std::string json = rules::resolveRulesJson("", warns);
    basePack_ = rules::loadRulePack(json);
    overrides_.clear();
    if (!overridePath_.isEmpty() && QFileInfo::exists(overridePath_)) {
        QFile f(overridePath_);
        if (f.open(QIODevice::ReadOnly)) {
            overrides_ = rules::loadRuleOverrides(f.readAll().toStdString(), warns);
        }
    }
}

void RuleSettingsDialog::populateTable() {
    table_->setRowCount(0);
    for (const auto& r : basePack_.rules) {
        const int row = table_->rowCount();
        table_->insertRow(row);

        bool enabled = r.enabled;
        std::string ovSev;
        const auto it = overrides_.find(r.ruleId);
        if (it != overrides_.end()) {
            enabled = it->second.enabled;
            ovSev = it->second.severity;
        }

        auto* chkItem = new QTableWidgetItem;
        chkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        chkItem->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
        table_->setItem(row, 0, chkItem);

        auto* idItem = new QTableWidgetItem(QString::fromStdString(r.ruleId));
        idItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 1, idItem);

        auto* catItem = new QTableWidgetItem(categoryLabel(r.category));
        catItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 2, catItem);

        table_->setCellWidget(row, 3, makeSeverityCombo(r.severity, ovSev));

        auto* descItem = new QTableWidgetItem(QString::fromStdString(r.sourceTitle));
        descItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 4, descItem);
    }
}

void RuleSettingsDialog::setRuleOverride(const std::string& ruleId, bool enabled,
                                         const std::string& severity) {
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (table_->item(row, 1)->text().toStdString() == ruleId) {
            table_->item(row, 0)->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
            if (auto* cb = qobject_cast<QComboBox*>(table_->cellWidget(row, 3))) {
                const int idx = cb->findData(QString::fromStdString(severity));
                cb->setCurrentIndex(idx >= 0 ? idx : 0);
            }
            break;
        }
    }
}

std::map<std::string, rules::RuleOverride> RuleSettingsDialog::currentOverrides() const {
    std::map<std::string, rules::RuleOverride> out;
    for (int row = 0; row < table_->rowCount(); ++row) {
        const std::string ruleId = table_->item(row, 1)->text().toStdString();
        const bool enabled = (table_->item(row, 0)->checkState() == Qt::Checked);
        QString sev;
        if (auto* cb = qobject_cast<QComboBox*>(table_->cellWidget(row, 3)))
            sev = cb->currentData().toString();
        // 仅记录与默认不同的规则，保持配置简洁
        const bool defEnabled = (row < static_cast<int>(basePack_.rules.size()))
                                    ? basePack_.rules[row].enabled
                                    : true;
        if (enabled != defEnabled || !sev.isEmpty()) {
            rules::RuleOverride ov;
            ov.enabled = enabled;
            ov.severity = sev.toStdString();
            out[ruleId] = std::move(ov);
        }
    }
    return out;
}

void RuleSettingsDialog::onEnableAll() {
    for (int row = 0; row < table_->rowCount(); ++row)
        table_->item(row, 0)->setCheckState(Qt::Checked);
}

void RuleSettingsDialog::onResetDefaults() {
    overrides_.clear();
    populateTable();
}

bool RuleSettingsDialog::saveToFile(QString* errorOut) const {
    if (overridePath_.isEmpty()) {
        if (errorOut) *errorOut = QString::fromUtf8("规则配置路径为空");
        return false;
    }
    const QDir dir = QFileInfo(overridePath_).absoluteDir();
    if (!dir.mkpath(".")) {
        if (errorOut) *errorOut = QString::fromUtf8("无法创建目录：%1").arg(dir.absolutePath());
        return false;
    }
    const std::string json = rules::ruleOverridesToJson(currentOverrides());
    QSaveFile f(overridePath_);
    if (!f.open(QIODevice::WriteOnly) ||
        f.write(json.data(), static_cast<qint64>(json.size())) != static_cast<qint64>(json.size()) ||
        !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
}

void RuleSettingsDialog::onSaveClicked() {
    QString err;
    if (!saveToFile(&err)) {
        QMessageBox::warning(this, QString::fromUtf8("保存失败"), err);
        return;
    }
    accept();
}

}  // namespace proofreader
