#include "gui/termDictDialog.h"
#include "gui/uiTheme.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

namespace proofreader {

namespace {
QString statusToText(const std::string& st) {
    if (st == "historical") return QString::fromUtf8("历史旧称");
    if (st == "forbidden") return QString::fromUtf8("禁用/慎用");
    if (st == "current") return QString::fromUtf8("现行名称");
    return QString::fromUtf8("简称/别名");
}

QComboBox* makeStatusCombo(const std::string& status) {
    auto* cb = new QComboBox;
    cb->addItem(QString::fromUtf8("简称/别名 (abbreviation)"), QStringLiteral("abbreviation"));
    cb->addItem(QString::fromUtf8("历史旧称 (historical)"), QStringLiteral("historical"));
    cb->addItem(QString::fromUtf8("禁用/慎用词 (forbidden)"), QStringLiteral("forbidden"));
    cb->addItem(QString::fromUtf8("现行名称 (current)"), QStringLiteral("current"));
    int idx = cb->findData(QString::fromStdString(status));
    if (idx < 0) idx = 0;
    cb->setCurrentIndex(idx);
    return cb;
}
}  // namespace

TermDictDialog::TermDictDialog(const QString& userTermDictPath, QWidget* parent)
    : QDialog(parent), dictPath_(userTermDictPath) {
    setWindowTitle(QString::fromUtf8("自定义机构名与专名词典"));
    resize(860, 560);
    setStyleSheet(UiTheme::dialogStyleSheet());

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(14, 14, 14, 14);
    mainLayout->setSpacing(10);

    auto* tipLabel = new QLabel(QString::fromUtf8(
        "在此维护自定义规范机构全称、简称/历史旧称、禁用慎用表述及保护词（规范全称自动启用近音/形近模糊防错）；"
        "支持 Excel / CSV 批量导入导出，保存后与内置词典自动合并。"));
    tipLabel->setWordWrap(true);
    tipLabel->setStyleSheet(QString::fromUtf8("color: #475569; font-size: 12px;"));
    mainLayout->addWidget(tipLabel);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // 左侧：词条列表
    auto* leftBox = new QGroupBox(QString::fromUtf8("词条列表"));
    auto* leftLay = new QVBoxLayout(leftBox);
    searchEdit_ = new QLineEdit;
    searchEdit_->setPlaceholderText(QString::fromUtf8("搜索机构全称或简称…"));
    searchEdit_->setClearButtonEnabled(true);
    leftLay->addWidget(searchEdit_);

    entryList_ = new QListWidget;
    leftLay->addWidget(entryList_, 1);

    auto* leftBtns = new QHBoxLayout;
    addEntryBtn_ = new QPushButton(QString::fromUtf8("+ 新增词条"));
    removeEntryBtn_ = new QPushButton(QString::fromUtf8("删除词条"));
    leftBtns->addWidget(addEntryBtn_);
    leftBtns->addWidget(removeEntryBtn_);
    leftLay->addLayout(leftBtns);
    splitter->addWidget(leftBox);

    // 右侧：词条编辑器
    editorPane_ = new QGroupBox(QString::fromUtf8("词条详情与映射规则"));
    auto* rightLay = new QVBoxLayout(editorPane_);
    auto* formGrid = new QGridLayout;
    formGrid->setSpacing(8);

    canonicalEdit_ = new QLineEdit;
    canonicalEdit_->setPlaceholderText(QString::fromUtf8("必填，如：某市数据管理局"));
    notesEdit_ = new QLineEdit;
    notesEdit_->setPlaceholderText(QString::fromUtf8("选填，如：2024 年机构改革更名"));
    protectedEdit_ = new QLineEdit;
    protectedEdit_->setPlaceholderText(QString::fromUtf8("逗号分隔，如：市数据主管部门, 数据局（命中时不提示修改）"));

    formGrid->addWidget(new QLabel(QString::fromUtf8("规范全称 *")), 0, 0);
    formGrid->addWidget(canonicalEdit_, 0, 1);
    formGrid->addWidget(new QLabel(QString::fromUtf8("备注说明")), 1, 0);
    formGrid->addWidget(notesEdit_, 1, 1);
    formGrid->addWidget(new QLabel(QString::fromUtf8("保护词")), 2, 0);
    formGrid->addWidget(protectedEdit_, 2, 1);
    rightLay->addLayout(formGrid);

    auto* varHeader = new QHBoxLayout;
    auto* varTitle = new QLabel(QString::fromUtf8("简称 / 历史旧称映射（命中后建议改为上方规范全称）"));
    varTitle->setStyleSheet(QString::fromUtf8("font-weight: 600; color: #334155; margin-top: 4px;"));
    varHeader->addWidget(varTitle);
    varHeader->addStretch(1);
    addVarBtn_ = new QPushButton(QString::fromUtf8("+ 添加映射"));
    removeVarBtn_ = new QPushButton(QString::fromUtf8("移除行"));
    varHeader->addWidget(addVarBtn_);
    varHeader->addWidget(removeVarBtn_);
    rightLay->addLayout(varHeader);

    variantTable_ = new QTableWidget(0, 4);
    variantTable_->setHorizontalHeaderLabels(QStringList()
        << QString::fromUtf8("变体名称")
        << QString::fromUtf8("类型")
        << QString::fromUtf8("生效期 (YYYY-MM)")
        << QString::fromUtf8("失效期 (YYYY-MM)"));
    variantTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    variantTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    variantTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    variantTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    variantTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    variantTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    rightLay->addWidget(variantTable_, 1);

    splitter->addWidget(editorPane_);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    mainLayout->addWidget(splitter, 1);

    // 底部栏
    auto* bottomLay = new QHBoxLayout;
    auto* importCsvBtn = new QPushButton(QString::fromUtf8("导入 CSV…"));
    importCsvBtn->setObjectName(QStringLiteral("subtleBtn"));
    importCsvBtn->setToolTip(QString::fromUtf8("从 CSV / TSV 表格批量合并词条（列格式：规范全称,变体或禁用词,类型,备注）"));
    auto* exportCsvBtn = new QPushButton(QString::fromUtf8("导出 CSV…"));
    exportCsvBtn->setObjectName(QStringLiteral("subtleBtn"));
    exportCsvBtn->setToolTip(QString::fromUtf8("将当前自定义词库导出为 UTF-8 CSV 表格文件"));
    bottomLay->addWidget(importCsvBtn);
    bottomLay->addWidget(exportCsvBtn);

    pathLabel_ = new QLabel(QString::fromUtf8("存储位置：") + dictPath_);
    pathLabel_->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 11px;"));
    pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bottomLay->addWidget(pathLabel_, 1);

    saveBtn_ = new QPushButton(QString::fromUtf8("保存并生效"));
    saveBtn_->setObjectName(QStringLiteral("primaryBtn"));
    cancelBtn_ = new QPushButton(QString::fromUtf8("取消"));
    bottomLay->addWidget(saveBtn_);
    bottomLay->addWidget(cancelBtn_);
    mainLayout->addLayout(bottomLay);

    connect(importCsvBtn, &QPushButton::clicked, this, &TermDictDialog::onImportCsv);
    connect(exportCsvBtn, &QPushButton::clicked, this, &TermDictDialog::onExportCsv);

    connect(searchEdit_, &QLineEdit::textChanged, this, &TermDictDialog::onSearchChanged);
    connect(entryList_, &QListWidget::currentRowChanged, this, &TermDictDialog::onEntrySelected);
    connect(addEntryBtn_, &QPushButton::clicked, this, &TermDictDialog::onAddEntry);
    connect(removeEntryBtn_, &QPushButton::clicked, this, &TermDictDialog::onRemoveEntry);
    connect(addVarBtn_, &QPushButton::clicked, this, &TermDictDialog::onAddVariant);
    connect(removeVarBtn_, &QPushButton::clicked, this, &TermDictDialog::onRemoveVariant);
    connect(saveBtn_, &QPushButton::clicked, this, &TermDictDialog::onSaveClicked);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(canonicalEdit_, &QLineEdit::textEdited, this, &TermDictDialog::onFieldEdited);
    connect(notesEdit_, &QLineEdit::textEdited, this, &TermDictDialog::onFieldEdited);
    connect(protectedEdit_, &QLineEdit::textEdited, this, &TermDictDialog::onFieldEdited);

    loadFromFile();
    refreshEntryList(entries_.empty() ? -1 : 0);
}

void TermDictDialog::loadFromFile() {
    entries_.clear();
    if (dictPath_.isEmpty() || !QFileInfo::exists(dictPath_))
        return;
    QFile f(dictPath_);
    if (!f.open(QIODevice::ReadOnly))
        return;
    const auto dict = rules::TermDictionary::load(f.readAll().toStdString());
    entries_ = dict.entries();
}

void TermDictDialog::setEntries(std::vector<rules::TermEntry> entries) {
    currentEntryIndex_ = -1;
    entries_ = std::move(entries);
    refreshEntryList(entries_.empty() ? -1 : 0);
}

void TermDictDialog::refreshEntryList(int selectIndex) {
    QSignalBlocker blocker(entryList_);
    entryList_->clear();
    const QString query = searchEdit_->text().trimmed();
    int listRowToSelect = -1;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        const auto& e = entries_[i];
        const QString canon = QString::fromStdString(e.canonical);
        bool match = query.isEmpty() || canon.contains(query, Qt::CaseInsensitive);
        if (!match) {
            for (const auto& v : e.variants) {
                if (QString::fromStdString(v.name).contains(query, Qt::CaseInsensitive)) {
                    match = true;
                    break;
                }
            }
        }
        if (!match) continue;
        int mapCount = 0;
        for (const auto& v : e.variants)
            if (v.status != "protected") ++mapCount;
        auto* item = new QListWidgetItem(
            QString::fromUtf8("%1  (%2 条映射)").arg(canon.isEmpty() ? QString::fromUtf8("未命名词条") : canon).arg(mapCount));
        item->setData(Qt::UserRole, i);
        entryList_->addItem(item);
        if (i == selectIndex) listRowToSelect = entryList_->count() - 1;
    }
    if (listRowToSelect >= 0) {
        entryList_->setCurrentRow(listRowToSelect);
        loadEditorForEntry(selectIndex);
    } else if (entryList_->count() > 0) {
        entryList_->setCurrentRow(0);
        loadEditorForEntry(entryList_->item(0)->data(Qt::UserRole).toInt());
    } else {
        currentEntryIndex_ = -1;
        loadEditorForEntry(-1);
    }
}

void TermDictDialog::updateEditorEnabled(bool enabled) {
    canonicalEdit_->setEnabled(enabled);
    notesEdit_->setEnabled(enabled);
    protectedEdit_->setEnabled(enabled);
    variantTable_->setEnabled(enabled);
    addVarBtn_->setEnabled(enabled);
    removeVarBtn_->setEnabled(enabled);
    removeEntryBtn_->setEnabled(enabled);
}

void TermDictDialog::loadEditorForEntry(int index) {
    loadingEditor_ = true;
    currentEntryIndex_ = index;
    if (index < 0 || index >= static_cast<int>(entries_.size())) {
        canonicalEdit_->clear();
        notesEdit_->clear();
        protectedEdit_->clear();
        variantTable_->setRowCount(0);
        updateEditorEnabled(false);
        loadingEditor_ = false;
        return;
    }
    updateEditorEnabled(true);
    const auto& e = entries_[index];
    canonicalEdit_->setText(QString::fromStdString(e.canonical));
    notesEdit_->setText(QString::fromStdString(e.notes));

    QStringList protList;
    variantTable_->setRowCount(0);
    for (const auto& v : e.variants) {
        if (v.status == "protected") {
            protList << QString::fromStdString(v.name);
        } else {
            const int r = variantTable_->rowCount();
            variantTable_->insertRow(r);
            variantTable_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(v.name)));
            variantTable_->setCellWidget(r, 1, makeStatusCombo(v.status));
            variantTable_->setItem(r, 2, new QTableWidgetItem(QString::fromStdString(v.validFrom)));
            variantTable_->setItem(r, 3, new QTableWidgetItem(QString::fromStdString(v.validTo)));
        }
    }
    protectedEdit_->setText(protList.join(QString::fromUtf8("，")));
    loadingEditor_ = false;
}

bool TermDictDialog::flushEditorToEntry(int index) {
    if (loadingEditor_ || index < 0 || index >= static_cast<int>(entries_.size()))
        return true;
    auto& e = entries_[index];
    e.canonical = canonicalEdit_->text().trimmed().toStdString();
    e.notes = notesEdit_->text().trimmed().toStdString();
    if (e.id.empty())
        e.id = "user." + std::to_string(index + 1);

    e.variants.clear();
    for (int r = 0; r < variantTable_->rowCount(); ++r) {
        auto* nameItem = variantTable_->item(r, 0);
        const QString vname = nameItem ? nameItem->text().trimmed() : QString();
        if (vname.isEmpty()) continue;
        auto* cb = qobject_cast<QComboBox*>(variantTable_->cellWidget(r, 1));
        const QString status = cb ? cb->currentData().toString() : QStringLiteral("abbreviation");
        auto* fromItem = variantTable_->item(r, 2);
        auto* toItem = variantTable_->item(r, 3);
        rules::TermVariant v;
        v.name = vname.toStdString();
        v.status = status.toStdString();
        v.validFrom = fromItem ? fromItem->text().trimmed().toStdString() : "";
        v.validTo = toItem ? toItem->text().trimmed().toStdString() : "";
        e.variants.push_back(std::move(v));
    }

    QString protRaw = protectedEdit_->text();
    protRaw.replace(QString::fromUtf8("，"), QStringLiteral(","));
    protRaw.replace(QString::fromUtf8("、"), QStringLiteral(","));
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    const auto splitParts = protRaw.split(',', Qt::SkipEmptyParts);
#else
    const auto splitParts = protRaw.split(',', QString::SkipEmptyParts);
#endif
    for (const QString& p : splitParts) {
        const QString trimmed = p.trimmed();
        if (!trimmed.isEmpty()) {
            rules::TermVariant pv;
            pv.name = trimmed.toStdString();
            pv.status = "protected";
            e.variants.push_back(std::move(pv));
        }
    }
    return true;
}

void TermDictDialog::onSearchChanged(const QString&) {
    flushEditorToEntry(currentEntryIndex_);
    refreshEntryList(currentEntryIndex_);
}

void TermDictDialog::onEntrySelected(int row) {
    flushEditorToEntry(currentEntryIndex_);
    if (row < 0 || row >= entryList_->count()) {
        loadEditorForEntry(-1);
        return;
    }
    const int idx = entryList_->item(row)->data(Qt::UserRole).toInt();
    loadEditorForEntry(idx);
}

void TermDictDialog::onFieldEdited() {
    if (loadingEditor_ || currentEntryIndex_ < 0) return;
    flushEditorToEntry(currentEntryIndex_);
    if (auto* item = entryList_->currentItem()) {
        const QString canon = canonicalEdit_->text().trimmed();
        int mapCount = 0;
        for (const auto& v : entries_[currentEntryIndex_].variants)
            if (v.status != "protected") ++mapCount;
        item->setText(QString::fromUtf8("%1  (%2 条映射)")
            .arg(canon.isEmpty() ? QString::fromUtf8("未命名词条") : canon)
            .arg(mapCount));
    }
}

void TermDictDialog::onAddEntry() {
    flushEditorToEntry(currentEntryIndex_);
    rules::TermEntry e;
    e.id = "user." + std::to_string(entries_.size() + 1);
    e.canonical = "新机构规范名称";
    rules::TermVariant v;
    v.name = "新机构简称";
    v.status = "abbreviation";
    e.variants.push_back(v);
    entries_.push_back(std::move(e));
    searchEdit_->clear();
    refreshEntryList(static_cast<int>(entries_.size()) - 1);
    canonicalEdit_->setFocus();
    canonicalEdit_->selectAll();
}

void TermDictDialog::onRemoveEntry() {
    if (currentEntryIndex_ < 0 || currentEntryIndex_ >= static_cast<int>(entries_.size()))
        return;
    const int idx = currentEntryIndex_;
    currentEntryIndex_ = -1;
    entries_.erase(entries_.begin() + idx);
    refreshEntryList(idx < static_cast<int>(entries_.size()) ? idx : static_cast<int>(entries_.size()) - 1);
}

void TermDictDialog::onAddVariant() {
    if (currentEntryIndex_ < 0) return;
    const int r = variantTable_->rowCount();
    variantTable_->insertRow(r);
    variantTable_->setItem(r, 0, new QTableWidgetItem(QString()));
    variantTable_->setCellWidget(r, 1, makeStatusCombo("abbreviation"));
    variantTable_->setItem(r, 2, new QTableWidgetItem(QString()));
    variantTable_->setItem(r, 3, new QTableWidgetItem(QString()));
    variantTable_->setCurrentCell(r, 0);
    variantTable_->editItem(variantTable_->item(r, 0));
}

void TermDictDialog::onRemoveVariant() {
    const int r = variantTable_->currentRow();
    if (r >= 0) variantTable_->removeRow(r);
}

int TermDictDialog::importCsvFromFile(const QString& csvPath, QString* errorOut) {
    flushEditorToEntry(currentEntryIndex_);
    QFile f(csvPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QString::fromUtf8("无法读取 CSV 文件：%1").arg(f.errorString());
        return -1;
    }
    const auto imported = rules::TermDictionary::parseCsv(f.readAll().toStdString());
    if (imported.empty()) {
        if (errorOut) *errorOut = QString::fromUtf8("CSV 文件中未解析到有效词条（格式：规范全称,变体或禁用词,类型,备注）");
        return 0;
    }
    auto merged = rules::TermDictionary::load(rules::TermDictionary::toJson(entries_));
    const auto inc = rules::TermDictionary::load(rules::TermDictionary::toJson(imported));
    merged.merge(inc);
    entries_ = merged.entries();
    refreshEntryList(entries_.empty() ? -1 : static_cast<int>(entries_.size()) - 1);
    return static_cast<int>(imported.size());
}

bool TermDictDialog::exportCsvToFile(const QString& csvPath, QString* errorOut) {
    flushEditorToEntry(currentEntryIndex_);
    const std::string csv = rules::TermDictionary::toCsv(entries_);
    QSaveFile f(csvPath);
    if (!f.open(QIODevice::WriteOnly) ||
        f.write(csv.data(), static_cast<qint64>(csv.size())) != static_cast<qint64>(csv.size()) ||
        !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
}

void TermDictDialog::onImportCsv() {
    const QString p = QFileDialog::getOpenFileName(
        this, QString::fromUtf8("导入专名与禁用词 CSV / TSV"), QString(),
        QString::fromUtf8("表格文件 (*.csv *.tsv *.txt);;所有文件 (*)"));
    if (p.isEmpty()) return;
    QString err;
    const int n = importCsvFromFile(p, &err);
    if (n <= 0) {
        QMessageBox::warning(this, QString::fromUtf8("导入提示"), err);
        return;
    }
    QMessageBox::information(this, QString::fromUtf8("导入成功"),
        QString::fromUtf8("已合并导入 %1 条规范词组，点击“保存并生效”即可写入本地词典。").arg(n));
}

void TermDictDialog::onExportCsv() {
    const QString p = QFileDialog::getSaveFileName(
        this, QString::fromUtf8("导出专名与禁用词 CSV"), QStringLiteral("custom-terminology.csv"),
        QString::fromUtf8("CSV 文件 (*.csv)"));
    if (p.isEmpty()) return;
    QString err;
    if (!exportCsvToFile(p, &err)) {
        QMessageBox::warning(this, QString::fromUtf8("导出失败"), err);
    }
}

bool TermDictDialog::saveToFile(QString* errorOut) {
    flushEditorToEntry(currentEntryIndex_);
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        if (entries_[i].canonical.empty()) {
            if (errorOut) *errorOut = QString::fromUtf8("第 %1 条词条的“规范全称”不能为空").arg(i + 1);
            return false;
        }
        entries_[i].id = "user." + std::to_string(i + 1);
    }
    const QDir dir = QFileInfo(dictPath_).absoluteDir();
    if (!dir.mkpath(".")) {
        if (errorOut) *errorOut = QString::fromUtf8("无法创建词典目录：%1").arg(dir.absolutePath());
        return false;
    }
    const std::string json = rules::TermDictionary::toJson(entries_, "user-terminology", "1.0.0");
    QSaveFile f(dictPath_);
    if (!f.open(QIODevice::WriteOnly) ||
        f.write(json.data(), static_cast<qint64>(json.size())) != static_cast<qint64>(json.size()) ||
        !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
}

void TermDictDialog::onSaveClicked() {
    QString err;
    if (!saveToFile(&err)) {
        QMessageBox::warning(this, QString::fromUtf8("保存失败"), err);
        return;
    }
    accept();
}

}  // namespace proofreader
