#include "gui/ruleSettingsDialog.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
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
    if (cat == "typo") return QString::fromUtf8("错字漏字与语病");
    if (cat == "grammar") return QString::fromUtf8("用词搭配与句式");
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

QString joinStrings(const std::vector<std::string>& items) {
    QStringList list;
    for (const auto& s : items) list << QString::fromStdString(s);
    return list.join(QString::fromUtf8(", "));
}
}  // namespace

RuleSettingsDialog::RuleSettingsDialog(const QString& overridePath,
                                       const QString& userRulesPackPath,
                                       QWidget* parent)
    : QDialog(parent), overridePath_(overridePath), userRulesPackPath_(userRulesPackPath) {
    setWindowTitle(QString::fromUtf8("规则包与规则管理中心"));
    resize(980, 580);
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

    // 顶部规则包查看与更新栏
    auto* packBar = new QHBoxLayout;
    packInfoLabel_ = new QLabel;
    packInfoLabel_->setStyleSheet(QString::fromUtf8(
        "background: #FFFFFF; border: 1px solid #DCE3EC; border-radius: 4px; "
        "padding: 6px 10px; color: #1E293B; font-weight: 600;"));
    importPackBtn_ = new QPushButton(QString::fromUtf8("导入/更新规则包 (.json)…"));
    resetPackBtn_ = new QPushButton(QString::fromUtf8("恢复内置规则包"));
    if (userRulesPackPath_.isEmpty()) {
        importPackBtn_->setEnabled(false);
        resetPackBtn_->setEnabled(false);
    }
    packBar->addWidget(packInfoLabel_, 1);
    packBar->addWidget(importPackBtn_);
    packBar->addWidget(resetPackBtn_);
    layout->addLayout(packBar);

    auto* presets = new QHBoxLayout;
    auto* presetCombo = new QComboBox;
    presetCombo->addItem("常规公文（沿用规则默认）", "balanced");
    presetCombo->addItem("错字、标点与格式", "text");
    presetCombo->addItem("全文一致性复核", "consistency");
    auto* applyPresetButton = new QPushButton("应用校审方案");
    applyPresetButton->setToolTip("只调整此面板的开关，保存后生效；可继续逐条微调");
    presets->addWidget(new QLabel("校审方案"));
    presets->addWidget(presetCombo, 1); presets->addWidget(applyPresetButton);
    layout->addLayout(presets);
    connect(applyPresetButton, &QPushButton::clicked, this, [this, presetCombo]() { applyPreset(presetCombo->currentData().toString()); });

    table_ = new QTableWidget(0, 7);
    table_->setHorizontalHeaderLabels(QStringList()
        << QString::fromUtf8("启用")
        << QString::fromUtf8("规则编号")
        << QString::fromUtf8("版本")
        << QString::fromUtf8("类别")
        << QString::fromUtf8("严重度级别")
        << QString::fromUtf8("可安全写回")
        << QString::fromUtf8("规则依据与说明"));
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->verticalHeader()->setVisible(false);
    layout->addWidget(table_, 1);

    ruleMetaLabel_ = new QLabel(QString::fromUtf8("点击上方任意规则行，可查看适用文种、检查范围与生效日期详情。"));
    ruleMetaLabel_->setWordWrap(true);
    ruleMetaLabel_->setStyleSheet(QString::fromUtf8(
        "background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 4px; "
        "padding: 6px 10px; color: #475569; font-size: 12px;"));
    layout->addWidget(ruleMetaLabel_);

    auto* bottom = new QHBoxLayout;
    enableAllBtn_ = new QPushButton(QString::fromUtf8("全部启用"));
    resetBtn_ = new QPushButton(QString::fromUtf8("恢复默认开关"));
    pathLabel_ = new QLabel(QString::fromUtf8("覆盖配置：") + overridePath_);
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

    connect(importPackBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onImportRulePack);
    connect(resetPackBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onResetBuiltInPack);
    connect(enableAllBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onEnableAll);
    connect(resetBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onResetDefaults);
    connect(saveBtn_, &QPushButton::clicked, this, &RuleSettingsDialog::onSaveClicked);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &RuleSettingsDialog::onRowSelectionChanged);

    loadRulesAndOverrides();
    populateTable();
}

void RuleSettingsDialog::loadRulesAndOverrides() {
    std::vector<std::string> warns;
    std::string json;
    usingCustomPack_ = false;
    if (!userRulesPackPath_.isEmpty() && QFileInfo::exists(userRulesPackPath_)) {
        QFile pf(userRulesPackPath_);
        if (pf.open(QIODevice::ReadOnly)) {
            json = pf.readAll().toStdString();
            usingCustomPack_ = true;
        }
    }
    if (json.empty()) {
        json = rules::resolveRulesJson("", warns);
    }
    basePack_ = rules::loadRulePack(json);
    overrides_.clear();
    if (!overridePath_.isEmpty() && QFileInfo::exists(overridePath_)) {
        QFile f(overridePath_);
        if (f.open(QIODevice::ReadOnly)) {
            overrides_ = rules::loadRuleOverrides(f.readAll().toStdString(), warns);
        }
    }
}

void RuleSettingsDialog::updatePackSummary() {
    int enabledCnt = 0, safeCnt = 0;
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (table_->item(row, 0)->checkState() == Qt::Checked) ++enabledCnt;
        if (row < static_cast<int>(basePack_.rules.size()) && basePack_.rules[row].autofixSafe)
            ++safeCnt;
    }
    const QString srcText = usingCustomPack_
        ? QString::fromUtf8("外部导入规则包")
        : QString::fromUtf8("内置基线规则包");
    packInfoLabel_->setText(QString::fromUtf8("%1｜版本：%2｜共 %3 条规则（已启用 %4 条，可安全自动写回 %5 条）")
        .arg(srcText,
             QString::fromStdString(basePack_.packageVersion.empty() ? "unknown" : basePack_.packageVersion))
        .arg(basePack_.rules.size())
        .arg(enabledCnt)
        .arg(safeCnt));
    if (!userRulesPackPath_.isEmpty())
        resetPackBtn_->setEnabled(usingCustomPack_);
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

        auto* verItem = new QTableWidgetItem(QString::fromStdString(r.version));
        verItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 2, verItem);

        auto* catItem = new QTableWidgetItem(categoryLabel(r.category));
        catItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 3, catItem);

        table_->setCellWidget(row, 4, makeSeverityCombo(r.severity, ovSev));

        auto* safeItem = new QTableWidgetItem(r.autofixSafe ? QString::fromUtf8("是") : QString::fromUtf8("否"));
        safeItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 5, safeItem);

        auto* descItem = new QTableWidgetItem(QString::fromStdString(r.sourceTitle));
        descItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table_->setItem(row, 6, descItem);
    }
    updatePackSummary();
}

void RuleSettingsDialog::onRowSelectionChanged() {
    const int row = table_->currentRow();
    if (row < 0 || row >= static_cast<int>(basePack_.rules.size())) return;
    const auto& r = basePack_.rules[row];
    ruleMetaLabel_->setText(QString::fromUtf8(
        "规则：%1（v%2）｜ 检测器：%3 ｜ 适用文种：%4 ｜ 检查范围：%5 ｜ 生效日期：%6 ｜ 来源类型：%7")
        .arg(QString::fromStdString(r.ruleId),
             QString::fromStdString(r.version),
             QString::fromStdString(r.detector),
             joinStrings(r.documentTypes),
             joinStrings(r.scope),
             QString::fromStdString(r.effectiveFrom.empty() ? "未指定" : r.effectiveFrom),
             QString::fromStdString(r.sourceType)));
}

bool RuleSettingsDialog::importRulePackFromFile(const QString& jsonPath, QString* errorOut) {
    if (userRulesPackPath_.isEmpty()) {
        if (errorOut) *errorOut = QString::fromUtf8("未指定用户规则包存储路径");
        return false;
    }
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QString::fromUtf8("无法打开规则包文件：%1").arg(f.errorString());
        return false;
    }
    const QByteArray bytes = f.readAll();
    const auto parsed = rules::loadRulePack(bytes.toStdString());
    if (parsed.rules.empty()) {
        if (errorOut) *errorOut = QString::fromUtf8("规则包无任何有效规则（请检查 JSON 格式及必填字段）");
        return false;
    }
    const QDir dir = QFileInfo(userRulesPackPath_).absoluteDir();
    if (!dir.mkpath(".")) {
        if (errorOut) *errorOut = QString::fromUtf8("无法创建目录：%1").arg(dir.absolutePath());
        return false;
    }
    QSaveFile out(userRulesPackPath_);
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
        if (errorOut) *errorOut = out.errorString();
        return false;
    }
    basePack_ = parsed;
    usingCustomPack_ = true;
    populateTable();
    return true;
}

bool RuleSettingsDialog::resetToBuiltInPack() {
    if (!userRulesPackPath_.isEmpty() && QFileInfo::exists(userRulesPackPath_)) {
        QFile::remove(userRulesPackPath_);
    }
    loadRulesAndOverrides();
    populateTable();
    return true;
}

void RuleSettingsDialog::onImportRulePack() {
    const QString path = QFileDialog::getOpenFileName(
        this, QString::fromUtf8("导入/更新规则包"), QString(),
        QString::fromUtf8("规则包 JSON (*.json);;所有文件 (*)"));
    if (path.isEmpty()) return;
    QString err;
    if (!importRulePackFromFile(path, &err)) {
        QMessageBox::warning(this, QString::fromUtf8("导入失败"), err);
        return;
    }
    QString msg = QString::fromUtf8("规则包已更新（版本 %1，共 %2 条有效规则）。")
        .arg(QString::fromStdString(basePack_.packageVersion))
        .arg(basePack_.rules.size());
    if (!basePack_.warnings.empty()) {
        msg += QString::fromUtf8("\n注意：有 %1 条无效规则已被安全跳过。").arg(basePack_.warnings.size());
    }
    QMessageBox::information(this, QString::fromUtf8("导入成功"), msg);
}

void RuleSettingsDialog::onResetBuiltInPack() {
    resetToBuiltInPack();
    QMessageBox::information(this, QString::fromUtf8("已恢复"), QString::fromUtf8("已恢复使用软件内置基线规则包。"));
}

void RuleSettingsDialog::applyPreset(const QString& preset) {
    if (preset == "balanced") { onResetDefaults(); return; }
    for (const auto& rule : basePack_.rules) {
        const bool context = rule.category == "consistency" || rule.category == "date" || rule.category == "terminology" || rule.ruleId == "HEAD.NUMBERING";
        const bool enabled = preset == "consistency" ? context : (rule.category != "structure" && !context);
        setRuleOverride(rule.ruleId, enabled);
    }
}

void RuleSettingsDialog::setRuleOverride(const std::string& ruleId, bool enabled,
                                         const std::string& severity) {
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (table_->item(row, 1)->text().toStdString() == ruleId) {
            table_->item(row, 0)->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
            if (auto* cb = qobject_cast<QComboBox*>(table_->cellWidget(row, 4))) {
                const int idx = cb->findData(QString::fromStdString(severity));
                cb->setCurrentIndex(idx >= 0 ? idx : 0);
            }
            break;
        }
    }
    updatePackSummary();
}

std::map<std::string, rules::RuleOverride> RuleSettingsDialog::currentOverrides() const {
    std::map<std::string, rules::RuleOverride> out;
    for (int row = 0; row < table_->rowCount(); ++row) {
        const std::string ruleId = table_->item(row, 1)->text().toStdString();
        const bool enabled = (table_->item(row, 0)->checkState() == Qt::Checked);
        QString sev;
        if (auto* cb = qobject_cast<QComboBox*>(table_->cellWidget(row, 4)))
            sev = cb->currentData().toString();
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
    updatePackSummary();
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
