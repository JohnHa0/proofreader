#include "gui/batchReviewDialog.h"

#include "common/config.h"
#include "service/reviewService.h"
#include "document/documentReader.h"
#include "export/reportHtml.h"
#include "rules/detectors.h"
#include "rules/hunspellEngine.h"
#include "rules/ruleEngine.h"
#include "rules/ruleMetadata.h"
#include "rules/termDictionary.h"
#include "version.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QTableWidget>
#include <QThread>
#include <QVBoxLayout>

#include <sstream>
#include <memory>

namespace proofreader {

namespace {

class BatchWorker : public QObject {
    Q_OBJECT
public:
    BatchWorker(QStringList files, bool fullMode, QString userDictPath, QString userTermDictPath,
                QString userRulesOverridePath, QString docTypeOverride,
                std::atomic<bool>* cancelFlag, QString userRulesPackPath,
                QString userModelConfigPath)
        : files_(std::move(files)),
          fullMode_(fullMode),
          userDictPath_(std::move(userDictPath)),
          userTermDictPath_(std::move(userTermDictPath)),
          userRulesOverridePath_(std::move(userRulesOverridePath)),
          docTypeOverride_(std::move(docTypeOverride)),
          cancelFlag_(cancelFlag),
          userRulesPackPath_(std::move(userRulesPackPath)),
          userModelConfigPath_(std::move(userModelConfigPath)) {}

public slots:
    void run() {
        auto cache = std::make_shared<rules::BlockCheckCache>();
        auto modelSession = std::make_shared<ModelSession>();
        for (int i = 0; i < files_.size(); ++i) {
            if (cancelFlag_->load()) { emit finished(true); return; }
            emit itemStarted(i);
            BatchFileResult res;
            res.row = i;
            res.filePath = files_[i];
            QElapsedTimer timer;
            timer.start();
            // Run the same pipeline as single-document review on this worker thread,
            // sharing BlockCheckCache and retained ModelSession across the entire batch.
            ReviewWorker review(files_[i], fullMode_, userDictPath_, cancelFlag_, nullptr,
                                userTermDictPath_, docTypeOverride_, userRulesOverridePath_,
                                userRulesPackPath_, {}, userModelConfigPath_, cache, modelSession);
            connect(&review, &ReviewWorker::finished, &review, [&](ReviewResult result) {
                res.ok = result.ok;
                res.kind = result.kind;
                res.modelUsed = result.modelUsed;
                res.modelId = result.modelId;
                res.issues = std::move(result.issues);
                res.warnings = std::move(result.warnings);
            });
            connect(&review, &ReviewWorker::failed, &review, [&](const QString& error) {
                res.error = error.toStdString();
            });
            review.run();
            if (cancelFlag_->load()) { emit finished(true); return; }
            res.totalIssues = static_cast<int>(res.issues.size());
            for (const auto& issue : res.issues) {
                if (issue.severity == "error") ++res.errorCount;
                else if (issue.severity == "warning") ++res.warningCount;
                else ++res.suggestionCount;
            }
            res.elapsedMs = timer.elapsed();
            emit itemFinished(res);
        }
        emit finished(false);
    }

signals:
    void itemStarted(int row);
    void itemFinished(proofreader::BatchFileResult res);
    void finished(bool cancelled);

private:
    QStringList files_;
    bool fullMode_ = false;
    QString userDictPath_;
    QString userTermDictPath_;
    QString userRulesOverridePath_;
    QString docTypeOverride_;
    std::atomic<bool>* cancelFlag_ = nullptr;
    QString userRulesPackPath_;
    QString userModelConfigPath_;
};

}  // namespace

BatchReviewDialog::BatchReviewDialog(const QString& userDictPath,
                                     const QString& userTermDictPath,
                                     const QString& userRulesOverridePath,
                                     const QString& docTypeOverride,
                                     QWidget* parent,
                                     const QString& userRulesPackPath,
                                     const QString& userModelConfigPath)
    : QDialog(parent),
      userDictPath_(userDictPath),
      userTermDictPath_(userTermDictPath),
      userRulesOverridePath_(userRulesOverridePath),
      docTypeOverride_(docTypeOverride),
      userRulesPackPath_(userRulesPackPath),
      userModelConfigPath_(userModelConfigPath) {
    qRegisterMetaType<BatchFileResult>("proofreader::BatchFileResult");
    setWindowTitle(QString::fromUtf8("目录级批量校审队列"));
    resize(960, 580);
    setStyleSheet(QString::fromUtf8(
        "QDialog { background: #F7F9FC; }"
        "QTableWidget { background: #FFFFFF; border: 1px solid #CFD8E3; border-radius: 6px; }"
        "QHeaderView::section { background: #F1F5F9; border: none; border-bottom: 1px solid #DCE3EC; "
        "  padding: 6px; font-weight: 600; color: #334155; }"
        "QPushButton { background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 4px; "
        "  padding: 5px 12px; color: #1E293B; }"
        "QPushButton:hover { background: #F1F5F9; border-color: #94A3B8; }"
        "QPushButton:disabled { color: #94A3B8; background: #F8FAFC; }"
        "QPushButton#primaryBtn { background: #2563EB; color: #FFFFFF; border-color: #1D4ED8; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background: #1D4ED8; }"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto* topBar = new QHBoxLayout;
    addFolderBtn_ = new QPushButton(QString::fromUtf8("添加文件夹…"));
    addFilesBtn_ = new QPushButton(QString::fromUtf8("添加文件…"));
    clearBtn_ = new QPushButton(QString::fromUtf8("清空列表"));
    recursiveChk_ = new QCheckBox(QString::fromUtf8("包含子目录"));
    recursiveChk_->setChecked(true);
    useModelChk_ = new QCheckBox(QString::fromUtf8("启用轻量模型联合校审"));
    useModelChk_->setObjectName(QStringLiteral("batchUseModelChk"));
    useModelChk_->setChecked(false);
    useModelChk_->setToolTip(QString::fromUtf8(
        "勾选后对队列文档同步运行已配置的本地 ONNX 轻量纠错与上下文复核模型（全队列共享保留会话）"));
    startBtn_ = new QPushButton(QString::fromUtf8("开始批量校审"));
    startBtn_->setObjectName(QStringLiteral("primaryBtn"));
    cancelBtn_ = new QPushButton(QString::fromUtf8("取消"));
    cancelBtn_->setEnabled(false);
    exportBtn_ = new QPushButton(QString::fromUtf8("导出汇总报告…"));
    exportBtn_->setEnabled(false);

    topBar->addWidget(addFolderBtn_);
    topBar->addWidget(addFilesBtn_);
    topBar->addWidget(recursiveChk_);
    topBar->addWidget(useModelChk_);
    topBar->addWidget(clearBtn_);
    topBar->addStretch(1);
    topBar->addWidget(startBtn_);
    topBar->addWidget(cancelBtn_);
    topBar->addWidget(exportBtn_);
    layout->addLayout(topBar);

    table_ = new QTableWidget(0, 8);
    table_->setHorizontalHeaderLabels(QStringList()
        << QString::fromUtf8("文件名")
        << QString::fromUtf8("状态")
        << QString::fromUtf8("问题数")
        << QString::fromUtf8("错误")
        << QString::fromUtf8("警告")
        << QString::fromUtf8("建议")
        << QString::fromUtf8("耗时(ms)")
        << QString::fromUtf8("文件路径"));
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->setVisible(false);
    layout->addWidget(table_, 1);

    auto* bottom = new QHBoxLayout;
    progressBar_ = new QProgressBar;
    progressBar_->setMaximumWidth(220);
    progressBar_->setValue(0);
    summaryLabel_ = new QLabel(QString::fromUtf8("请添加待校审的 DOCX 或 TXT 文档（双击行可在主窗口中打开精审）"));
    summaryLabel_->setStyleSheet(QString::fromUtf8("color: #475569; font-size: 12px;"));
    bottom->addWidget(progressBar_);
    bottom->addWidget(summaryLabel_, 1);
    layout->addLayout(bottom);

    connect(addFolderBtn_, &QPushButton::clicked, this, &BatchReviewDialog::onAddFolder);
    connect(addFilesBtn_, &QPushButton::clicked, this, &BatchReviewDialog::onAddFiles);
    connect(clearBtn_, &QPushButton::clicked, this, &BatchReviewDialog::onClearList);
    connect(startBtn_, &QPushButton::clicked, this, &BatchReviewDialog::onStart);
    connect(cancelBtn_, &QPushButton::clicked, this, &BatchReviewDialog::onCancel);
    connect(exportBtn_, &QPushButton::clicked, this, &BatchReviewDialog::onExportSummary);
    connect(table_, &QTableWidget::cellDoubleClicked, this, &BatchReviewDialog::onRowDoubleClicked);
}

BatchReviewDialog::~BatchReviewDialog() {
    if (thread_) {
        cancelFlag_.store(true);
        thread_->quit();
        thread_->wait();
        delete thread_;
        thread_ = nullptr;
    }
}

void BatchReviewDialog::addFiles(const QStringList& paths) {
    if (running_) return;
    QSet<QString> existing(filePaths_.begin(), filePaths_.end());
    for (const QString& p : paths) {
        const QString abs = QFileInfo(p).absoluteFilePath();
        if (!QFileInfo(abs).isFile()) continue;
        if (!abs.endsWith(QStringLiteral(".docx"), Qt::CaseInsensitive) &&
            !abs.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive))
            continue;
        if (existing.contains(abs)) continue;
        existing.insert(abs);
        filePaths_.append(abs);
        const int r = table_->rowCount();
        table_->insertRow(r);
        table_->setItem(r, 0, new QTableWidgetItem(QFileInfo(abs).fileName()));
        table_->setItem(r, 1, new QTableWidgetItem(QString::fromUtf8("待校审")));
        table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("-")));
        table_->setItem(r, 3, new QTableWidgetItem(QStringLiteral("-")));
        table_->setItem(r, 4, new QTableWidgetItem(QStringLiteral("-")));
        table_->setItem(r, 5, new QTableWidgetItem(QStringLiteral("-")));
        table_->setItem(r, 6, new QTableWidgetItem(QStringLiteral("-")));
        table_->setItem(r, 7, new QTableWidgetItem(abs));
    }
    updateSummaryLabel();
}

int BatchReviewDialog::addDirectory(const QString& dirPath, bool recursive) {
    if (dirPath.isEmpty() || !QDir(dirPath).exists()) return 0;
    QStringList found;
    QDirIterator it(dirPath, QStringList() << "*.docx" << "*.txt",
                    QDir::Files | QDir::Readable,
                    recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        found << it.next();
    }
    found.sort();
    const int before = filePaths_.size();
    addFiles(found);
    return filePaths_.size() - before;
}

void BatchReviewDialog::onAddFolder() {
    const QString dir = QFileDialog::getExistingDirectory(this, QString::fromUtf8("选择待校审文件夹"));
    if (dir.isEmpty()) return;
    const int added = addDirectory(dir, recursiveChk_->isChecked());
    if (added == 0) {
        QMessageBox::information(this, QString::fromUtf8("提示"), QString::fromUtf8("未在该目录发现新的 .docx 或 .txt 文档"));
    }
}

void BatchReviewDialog::onAddFiles() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, QString::fromUtf8("选择文档"), QString(),
        QString::fromUtf8("文档 (*.docx *.txt);;DOCX (*.docx);;文本 (*.txt)"));
    if (!files.isEmpty()) addFiles(files);
}

void BatchReviewDialog::onClearList() {
    if (running_) return;
    filePaths_.clear();
    results_.clear();
    table_->setRowCount(0);
    progressBar_->setValue(0);
    exportBtn_->setEnabled(false);
    updateSummaryLabel();
}

void BatchReviewDialog::setFullModeEnabled(bool enabled) {
    if (useModelChk_) useModelChk_->setChecked(enabled);
}

bool BatchReviewDialog::isFullModeEnabled() const {
    return useModelChk_ && useModelChk_->isChecked();
}

void BatchReviewDialog::setRunningState(bool running) {
    running_ = running;
    addFolderBtn_->setEnabled(!running);
    addFilesBtn_->setEnabled(!running);
    clearBtn_->setEnabled(!running);
    recursiveChk_->setEnabled(!running);
    if (useModelChk_) useModelChk_->setEnabled(!running);
    startBtn_->setEnabled(!running && !filePaths_.isEmpty());
    cancelBtn_->setEnabled(running);
    exportBtn_->setEnabled(!running && !results_.empty());
}

void BatchReviewDialog::startBatch() {
    if (running_ || filePaths_.isEmpty()) return;
    cancelFlag_.store(false);
    results_.clear();
    progressBar_->setMaximum(filePaths_.size());
    progressBar_->setValue(0);
    for (int r = 0; r < table_->rowCount(); ++r) {
        table_->item(r, 1)->setText(QString::fromUtf8("排队中"));
        table_->item(r, 1)->setToolTip({});
        for (int col = 2; col < 7; ++col) table_->item(r, col)->setText("-");
    }
    setRunningState(true);

    thread_ = new QThread(this);
    auto* worker = new BatchWorker(filePaths_, isFullModeEnabled(), userDictPath_, userTermDictPath_,
                                   userRulesOverridePath_, docTypeOverride_, &cancelFlag_,
                                   userRulesPackPath_, userModelConfigPath_);
    worker->moveToThread(thread_);
    connect(thread_, &QThread::started, worker, &BatchWorker::run);
    connect(worker, &BatchWorker::itemStarted, this, &BatchReviewDialog::onItemStarted);
    connect(worker, &BatchWorker::itemFinished, this, &BatchReviewDialog::onItemFinished);
    auto cancelled = std::make_shared<bool>(false);
    auto* thread = thread_;
    connect(worker, &BatchWorker::finished, worker, [thread, cancelled](bool value) {
        *cancelled = value;
        thread->quit();
    });
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, thread, cancelled]() {
        thread->wait();
        thread_ = nullptr;
        thread->deleteLater();
        onBatchFinished(*cancelled); // GUI state only changes on the GUI thread.
    });
    thread_->start();
}

void BatchReviewDialog::onStart() { startBatch(); }

void BatchReviewDialog::onCancel() {
    cancelFlag_.store(true);
    cancelBtn_->setEnabled(false);
    summaryLabel_->setText(QString::fromUtf8("正在取消批量校审…"));
}

void BatchReviewDialog::onItemStarted(int row) {
    if (row >= 0 && row < table_->rowCount()) {
        table_->item(row, 1)->setText(QString::fromUtf8("校审中…"));
    }
}

void BatchReviewDialog::onItemFinished(const BatchFileResult& res) {
    results_.push_back(res);
    if (res.row >= 0 && res.row < table_->rowCount()) {
        if (res.ok) {
            table_->item(res.row, 1)->setText(res.warnings.empty() ? "完成" : "完成（有提示）");
            QStringList warnings;
            for (const auto& warning : res.warnings) warnings << QString::fromStdString(warning);
            table_->item(res.row, 1)->setToolTip(warnings.join("\n"));
            table_->item(res.row, 2)->setText(QString::number(res.totalIssues));
            table_->item(res.row, 3)->setText(QString::number(res.errorCount));
            table_->item(res.row, 4)->setText(QString::number(res.warningCount));
            table_->item(res.row, 5)->setText(QString::number(res.suggestionCount));
            table_->item(res.row, 6)->setText(QString::number(res.elapsedMs));
        } else {
            table_->item(res.row, 1)->setText(QString::fromUtf8("失败"));
            table_->item(res.row, 1)->setToolTip(QString::fromStdString(res.error));
            table_->item(res.row, 6)->setText(QString::number(res.elapsedMs));
        }
    }
    progressBar_->setValue(static_cast<int>(results_.size()));
    updateSummaryLabel();
}

void BatchReviewDialog::onBatchFinished(bool cancelled) {
    setRunningState(false);
    if (cancelled) {
        for (int row = 0; row < table_->rowCount(); ++row)
            if (table_->item(row, 1)->text() == "排队中" || table_->item(row, 1)->text() == "校审中…")
                table_->item(row, 1)->setText("已取消");
        summaryLabel_->setText(QString::fromUtf8("已取消批量校审（已完成 %1 / %2 个文档）")
            .arg(results_.size()).arg(filePaths_.size()));
    } else {
        updateSummaryLabel();
    }
}

void BatchReviewDialog::updateSummaryLabel() {
    startBtn_->setEnabled(!running_ && !filePaths_.isEmpty());
    int totalIssues = 0, totalErr = 0, okCnt = 0;
    for (const auto& r : results_) {
        if (r.ok) {
            ++okCnt;
            totalIssues += r.totalIssues;
            totalErr += r.errorCount;
        }
    }
    if (results_.empty()) {
        summaryLabel_->setText(QString::fromUtf8("队列共 %1 个文档，点击“开始批量校审”执行（双击行可精审）")
            .arg(filePaths_.size()));
    } else {
        summaryLabel_->setText(QString::fromUtf8("已完成 %1/%2 个文档｜累计发现 %3 条问题（错误 %4 条）｜双击行可精审")
            .arg(okCnt).arg(filePaths_.size()).arg(totalIssues).arg(totalErr));
    }
}

int BatchReviewDialog::completedCount() const {
    int c = 0;
    for (const auto& r : results_) if (r.ok) ++c;
    return c;
}

void BatchReviewDialog::onRowDoubleClicked(int row, int) {
    if (!running_ && row >= 0 && row < filePaths_.size()) {
        emit openFileRequested(filePaths_[row]);
    }
}

bool BatchReviewDialog::exportSummaryReport(const QString& outPath, QString* errorOut) const {
    if (results_.empty()) {
        if (errorOut) *errorOut = QString::fromUtf8("暂无可导出的批量校审结果");
        return false;
    }
    for (const auto& source : filePaths_) {
        if (QFileInfo(outPath).canonicalFilePath() == QFileInfo(source).canonicalFilePath()) {
            if (errorOut) *errorOut = "报告不能覆盖队列中的源文档";
            return false;
        }
    }
    QByteArray payload;
    if (outPath.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        QJsonObject root;
        root.insert(QStringLiteral("schema"), QStringLiteral("proofreader-batch-v1"));
        root.insert(QStringLiteral("software_version"), QStringLiteral(PROOFREADER_VERSION));
        root.insert(QStringLiteral("requested_mode"),
                    isFullModeEnabled() ? QStringLiteral("rules+model") : QStringLiteral("rules"));
        root.insert(QStringLiteral("generated_at"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        QJsonArray arr;
        for (const auto& r : results_) {
            QJsonObject o;
            o.insert(QStringLiteral("file"), r.filePath);
            o.insert(QStringLiteral("ok"), r.ok);
            if (!r.ok) o.insert(QStringLiteral("error"), QString::fromStdString(r.error));
            o.insert(QStringLiteral("model_used"), r.modelUsed);
            if (!r.modelId.empty()) o.insert(QStringLiteral("model_id"), QString::fromStdString(r.modelId));
            o.insert(QStringLiteral("total_issues"), r.totalIssues);
            o.insert(QStringLiteral("errors"), r.errorCount);
            o.insert(QStringLiteral("warnings"), r.warningCount);
            o.insert(QStringLiteral("suggestions"), r.suggestionCount);
            o.insert(QStringLiteral("elapsed_ms"), static_cast<qint64>(r.elapsedMs));
            QJsonArray notices;
            for (const auto& warning : r.warnings) notices.append(QString::fromStdString(warning));
            o.insert("check_notices", notices);
            arr.append(o);
        }
        root.insert(QStringLiteral("files"), arr);
        payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    } else {
        std::string h;
        h += "<!DOCTYPE html>\n<html lang=\"zh-CN\">\n<head>\n<meta charset=\"utf-8\">\n";
        h += "<title>proofreader 批量校审汇总报告</title>\n<style>\n";
        h += "body{font-family:'Noto Sans CJK SC',sans-serif;margin:2rem auto;max-width:72rem;color:#222;}\n";
        h += "table{border-collapse:collapse;width:100%;margin:1rem 0;}\n";
        h += "th,td{border:1px solid #ccc;padding:.45rem .6rem;text-align:left;}\n";
        h += "th{background:#f2f2f2;} .err{color:#b00020;font-weight:600;}\n";
        h += "</style>\n</head>\n<body>\n<h1>proofreader 批量校审汇总报告</h1>\n";
        h += "<p>文档数：" + std::to_string(results_.size()) + "｜生成时间："
             + exporter::escapeHtml(QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString()) + "</p>\n";
        h += "<table><thead><tr><th>#</th><th>文件名</th><th>状态</th><th>问题数</th><th>错误</th><th>警告</th><th>建议</th><th>耗时(ms)</th></tr></thead><tbody>\n";
        int idx = 1;
        for (const auto& r : results_) {
            h += "<tr><td>" + std::to_string(idx++) + "</td>";
            h += "<td>" + exporter::escapeHtml(QFileInfo(r.filePath).fileName().toStdString()) + "</td>";
            h += "<td>" + exporter::escapeHtml(r.ok ? "完成" : ("失败: " + r.error)) + "</td>";
            h += "<td>" + std::to_string(r.totalIssues) + "</td>";
            h += "<td class=\"err\">" + std::to_string(r.errorCount) + "</td>";
            h += "<td>" + std::to_string(r.warningCount) + "</td>";
            h += "<td>" + std::to_string(r.suggestionCount) + "</td>";
            h += "<td>" + std::to_string(r.elapsedMs) + "</td></tr>\n";
        }
        h += "</tbody></table>\n<p>本报告完全离线生成，未改动任何源文档。</p>\n</body>\n</html>\n";
        payload = QByteArray::fromStdString(h);
    }

    QSaveFile f(outPath);
    if (!f.open(QIODevice::WriteOnly) || f.write(payload) != payload.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
}

void BatchReviewDialog::onExportSummary() {
    QString filter = QString::fromUtf8("HTML 汇总报告 (*.html)");
    QString path = QFileDialog::getSaveFileName(this, QString::fromUtf8("导出批量汇总报告"),
        QDir::homePath() + "/batch-proofreader-report.html",
        QString::fromUtf8("HTML 汇总报告 (*.html);;JSON 汇总报告 (*.json)"), &filter);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty())
        path += filter.startsWith("JSON") ? QStringLiteral(".json") : QStringLiteral(".html");
    QString err;
    if (!exportSummaryReport(path, &err)) {
        QMessageBox::warning(this, QString::fromUtf8("导出失败"), err);
    } else {
        QMessageBox::information(this, QString::fromUtf8("导出成功"), QString::fromUtf8("汇总报告已导出至：\n") + path);
    }
}

}  // namespace proofreader

#include "batchReviewDialog.moc"
