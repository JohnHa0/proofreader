#pragma once
// 自定义机构名与专名词典可视化管理对话框（GUI）。
// 完全离线，读写用户目录下的 user-terminology.json，不改动系统与内置词典。
#include "rules/termDictionary.h"

#include <QDialog>
#include <QString>
#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QWidget;

namespace proofreader {

class TermDictDialog : public QDialog {
    Q_OBJECT
public:
    explicit TermDictDialog(const QString& userTermDictPath, QWidget* parent = nullptr);

    const std::vector<rules::TermEntry>& entries() const { return entries_; }
    void setEntries(std::vector<rules::TermEntry> entries);
    bool saveToFile(QString* errorOut = nullptr);
    int importCsvFromFile(const QString& csvPath, QString* errorOut = nullptr);
    bool exportCsvToFile(const QString& csvPath, QString* errorOut = nullptr);

private slots:
    void onSearchChanged(const QString& text);
    void onEntrySelected(int row);
    void onAddEntry();
    void onRemoveEntry();
    void onAddVariant();
    void onRemoveVariant();
    void onImportCsv();
    void onExportCsv();
    void onSaveClicked();
    void onFieldEdited();

private:
    void loadFromFile();
    void refreshEntryList(int selectIndex = -1);
    void loadEditorForEntry(int index);
    bool flushEditorToEntry(int index);
    void updateEditorEnabled(bool enabled);

    QString dictPath_;
    std::vector<rules::TermEntry> entries_;
    int currentEntryIndex_ = -1;
    bool loadingEditor_ = false;

    QLineEdit* searchEdit_ = nullptr;
    QListWidget* entryList_ = nullptr;
    QPushButton* addEntryBtn_ = nullptr;
    QPushButton* removeEntryBtn_ = nullptr;

    QWidget* editorPane_ = nullptr;
    QLineEdit* canonicalEdit_ = nullptr;
    QLineEdit* notesEdit_ = nullptr;
    QLineEdit* protectedEdit_ = nullptr;
    QTableWidget* variantTable_ = nullptr;
    QPushButton* addVarBtn_ = nullptr;
    QPushButton* removeVarBtn_ = nullptr;

    QLabel* pathLabel_ = nullptr;
    QPushButton* saveBtn_ = nullptr;
    QPushButton* cancelBtn_ = nullptr;
};

}  // namespace proofreader
