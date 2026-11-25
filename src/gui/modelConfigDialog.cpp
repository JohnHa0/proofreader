#include "gui/modelConfigDialog.h"

#include "inference/cscBackend.h"
#include "inference/modelManifest.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QTextEdit>
#include <QVBoxLayout>

namespace proofreader {

ModelConfigDialog::ModelConfigDialog(const QString& configPath, QWidget* parent)
    : QDialog(parent), configPath_(configPath) {
    setWindowTitle(QString::fromUtf8("离线校审模型（CSC）安装与配置"));
    resize(780, 520);
    setStyleSheet(QString::fromUtf8(
        "QDialog { background: #F7F9FC; }"
        "QGroupBox { background: #FFFFFF; border: 1px solid #DCE3EC; border-radius: 6px; "
        "  margin-top: 10px; padding-top: 10px; font-weight: 600; color: #1F2937; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }"
        "QLineEdit, QSpinBox, QTextEdit { background: #FFFFFF; border: 1px solid #CFD8E3; "
        "  border-radius: 4px; padding: 4px 8px; }"
        "QPushButton { background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 4px; "
        "  padding: 5px 12px; color: #1E293B; }"
        "QPushButton:hover { background: #F1F5F9; border-color: #94A3B8; }"
        "QPushButton#primaryBtn { background: #2563EB; color: #FFFFFF; border-color: #1D4ED8; font-weight: 600; }"
        "QPushButton#primaryBtn:hover { background: #1D4ED8; }"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto* tip = new QLabel(QString::fromUtf8(
        "本软件严格遵循全离线运行原则，不联网下载模型。请指定本地离线中文纠错（CSC）模型包目录"
        "（需包含 manifest.json、model.onnx 与词表文件），保存后如校验通过将自动激活“全面校审”功能。"));
    tip->setWordWrap(true);
    tip->setStyleSheet(QString::fromUtf8("color: #475569; font-size: 12px;"));
    layout->addWidget(tip);

    // 引擎与路径配置组
    auto* cfgBox = new QGroupBox(QString::fromUtf8("模型包位置与运行配置"));
    auto* cg = new QGridLayout(cfgBox);
    cg->setSpacing(8);

#ifdef PROOF_HAVE_ONNX
    const QString ortText = QString::fromUtf8("已编译 ONNX Runtime CPU 引擎（PROOF_WITH_ONNX=ON）");
    const QString ortStyle = QString::fromUtf8("color: #15803D; font-weight: 600;");
#else
    const QString ortText = QString::fromUtf8("当前构建未启用 ONNX Runtime（PROOF_WITH_ONNX=OFF，仅校验清单并安全回退规则模式）");
    const QString ortStyle = QString::fromUtf8("color: #B45309; font-weight: 600;");
#endif
    runtimeStatusLabel_ = new QLabel(ortText);
    runtimeStatusLabel_->setStyleSheet(ortStyle);
    runtimeStatusLabel_->setWordWrap(true);

    enableChk_ = new QCheckBox(QString::fromUtf8("启用全面校审模型增强（若校验失败将自动回退规则模式）"));
    enableChk_->setChecked(true);

    dirEdit_ = new QLineEdit;
    dirEdit_->setPlaceholderText(QString::fromUtf8("选择包含 manifest.json 的本地模型包目录…"));
    browseBtn_ = new QPushButton(QString::fromUtf8("浏览目录…"));
    clearBtn_ = new QPushButton(QString::fromUtf8("卸载/清空"));
    verifyBtn_ = new QPushButton(QString::fromUtf8("重新校验"));

    threadsSpin_ = new QSpinBox;
    threadsSpin_->setRange(1, 16);
    threadsSpin_->setValue(2);
    threadsSpin_->setToolTip(QString::fromUtf8("ONNX Runtime CPU intra_op_num_threads 推荐 2~4"));

    cg->addWidget(new QLabel(QString::fromUtf8("推理引擎")), 0, 0);
    cg->addWidget(runtimeStatusLabel_, 0, 1, 1, 3);
    cg->addWidget(enableChk_, 1, 0, 1, 4);
    cg->addWidget(new QLabel(QString::fromUtf8("模型包目录")), 2, 0);
    cg->addWidget(dirEdit_, 2, 1);
    cg->addWidget(browseBtn_, 2, 2);
    cg->addWidget(clearBtn_, 2, 3);
    cg->addWidget(new QLabel(QString::fromUtf8("CPU 线程数")), 3, 0);
    cg->addWidget(threadsSpin_, 3, 1);
    cg->addWidget(verifyBtn_, 3, 2, 1, 2);
    layout->addWidget(cfgBox);

    // 清单与完整性校验面板
    auto* valBox = new QGroupBox(QString::fromUtf8("清单解析与完整性校验（manifest.json & SHA-256）"));
    auto* vl = new QVBoxLayout(valBox);
    validationBadge_ = new QLabel;
    validationBadge_->setWordWrap(true);
    manifestDetailEdit_ = new QTextEdit;
    manifestDetailEdit_->setReadOnly(true);
    vl->addWidget(validationBadge_);
    vl->addWidget(manifestDetailEdit_, 1);
    layout->addWidget(valBox, 1);

    // 底部按钮
    auto* bottom = new QHBoxLayout;
    pathLabel_ = new QLabel(QString::fromUtf8("配置文件：") + configPath_);
    pathLabel_->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 11px;"));
    pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    saveBtn_ = new QPushButton(QString::fromUtf8("保存配置"));
    saveBtn_->setObjectName(QStringLiteral("primaryBtn"));
    cancelBtn_ = new QPushButton(QString::fromUtf8("取消"));
    bottom->addWidget(pathLabel_, 1);
    bottom->addWidget(saveBtn_);
    bottom->addWidget(cancelBtn_);
    layout->addLayout(bottom);

    connect(browseBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onBrowseDir);
    connect(clearBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onClearDir);
    connect(verifyBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onVerifyClicked);
    connect(saveBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onSaveClicked);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(enableChk_, &QCheckBox::toggled, this, [this](bool) { runValidation(); });

    loadFromFile();
    runValidation();
}

void ModelConfigDialog::loadFromFile() {
    if (configPath_.isEmpty() || !QFileInfo::exists(configPath_)) {
        const QByteArray envPack = qgetenv("PROOF_MODEL_PACK_DIR");
        if (!envPack.isEmpty()) dirEdit_->setText(QString::fromUtf8(envPack));
        return;
    }
    QFile f(configPath_);
    if (!f.open(QIODevice::ReadOnly)) return;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return;
    const QJsonObject o = doc.object();
    enableChk_->setChecked(o.value(QStringLiteral("enabled")).toBool(true));
    dirEdit_->setText(o.value(QStringLiteral("model_pack_path")).toString());
    threadsSpin_->setValue(o.value(QStringLiteral("threads")).toInt(2));
}

void ModelConfigDialog::setModelPackDir(const QString& dir, bool enabled) {
    dirEdit_->setText(dir);
    enableChk_->setChecked(enabled);
    runValidation();
}

QString ModelConfigDialog::modelPackDir() const {
    return dirEdit_->text().trimmed();
}

bool ModelConfigDialog::isModelEnabled() const {
    return enableChk_->isChecked();
}

void ModelConfigDialog::onBrowseDir() {
    const QString d = QFileDialog::getExistingDirectory(
        this, QString::fromUtf8("选择离线模型包目录"), dirEdit_->text());
    if (d.isEmpty()) return;
    dirEdit_->setText(d);
    runValidation();
}

void ModelConfigDialog::onClearDir() {
    dirEdit_->clear();
    runValidation();
}

void ModelConfigDialog::onVerifyClicked() {
    runValidation();
}

void ModelConfigDialog::runValidation() {
    const QString dir = dirEdit_->text().trimmed();
    if (!enableChk_->isChecked() || dir.isEmpty()) {
        validationBadge_->setText(QString::fromUtf8("状态：未配置或已停用模型（当前将使用规则模式）"));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #475569; font-weight: 600;"));
        manifestDetailEdit_->setPlainText(QString::fromUtf8(
            "模型包标准目录布局示例：\n"
            "  model-packs/csc-small-0.1/\n"
            "  ├── manifest.json\n"
            "  ├── model.onnx\n"
            "  ├── vocab.txt / tokenizer.json\n"
            "  ├── model_card.md\n"
            "  ├── LICENSE\n"
            "  └── SHA256SUMS\n\n"
            "提示：无模型权重时，全部 12 条公文规则、专名词典与英文拼写检查仍完整可用。"));
        return;
    }

    auto backend = makeCscBackend(dir.toStdString());
    const QString mPath = QDir(dir).filePath(QStringLiteral("manifest.json"));
    QStringList lines;
    if (!QFileInfo::exists(mPath)) {
        validationBadge_->setText(QString::fromUtf8("校验失败：目录中缺少 manifest.json"));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #DC2626; font-weight: 600;"));
        manifestDetailEdit_->setPlainText(QString::fromUtf8("期望路径：%1\n原因：%2")
            .arg(mPath, QString::fromStdString(backend->unavailableReason())));
        return;
    }
    QFile mf(mPath);
    if (!mf.open(QIODevice::ReadOnly)) {
        validationBadge_->setText(QString::fromUtf8("校验失败：无法读取 manifest.json"));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #DC2626; font-weight: 600;"));
        return;
    }
    ModelManifest manifest;
    std::string parseErr;
    if (!loadModelManifest(mf.readAll().toStdString(), manifest, parseErr)) {
        validationBadge_->setText(QString::fromUtf8("清单解析失败：%1").arg(QString::fromStdString(parseErr)));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #DC2626; font-weight: 600;"));
        manifestDetailEdit_->setPlainText(QString::fromStdString(parseErr));
        return;
    }

    lines << QString::fromUtf8("模型 ID     : %1").arg(QString::fromStdString(manifest.id));
    lines << QString::fromUtf8("模型版本    : %1").arg(QString::fromStdString(manifest.version));
    lines << QString::fromUtf8("Runtime/格式: %1 / %2 (opset %3)")
                 .arg(QString::fromStdString(manifest.runtime),
                      QString::fromStdString(manifest.format))
                 .arg(manifest.opset);
    lines << QString::fromUtf8("最大 Token  : %1").arg(manifest.maxTokens);
    lines << QString::fromUtf8("Tokenizer   : %1").arg(QString::fromStdString(manifest.tokenizerType));
    lines << QString::fromUtf8("期望模型文件: %1").arg(QString::fromStdString(manifest.modelFile));
    lines << QString::fromUtf8("期望 SHA256 : %1").arg(QString::fromStdString(manifest.sha256));
    lines << QString::fromUtf8("后端实例    : %1").arg(QString::fromStdString(backend->backendName()));

    if (backend->available()) {
        validationBadge_->setText(QString::fromUtf8("校验通过：模型包已就绪，可用于全面校审"));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #15803D; font-weight: 600;"));
    } else {
        validationBadge_->setText(QString::fromUtf8("不可用（将安全回退规则模式）：%1")
            .arg(QString::fromStdString(backend->unavailableReason())));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #B45309; font-weight: 600;"));
        lines << QString();
        lines << QString::fromUtf8("不可用原因：%1").arg(QString::fromStdString(backend->unavailableReason()));
    }
    manifestDetailEdit_->setPlainText(lines.join("\n"));
}

bool ModelConfigDialog::saveToFile(QString* errorOut) const {
    if (configPath_.isEmpty()) {
        if (errorOut) *errorOut = QString::fromUtf8("模型配置文件路径为空");
        return false;
    }
    const QDir dir = QFileInfo(configPath_).absoluteDir();
    if (!dir.mkpath(".")) {
        if (errorOut) *errorOut = QString::fromUtf8("无法创建目录：%1").arg(dir.absolutePath());
        return false;
    }
    QJsonObject o;
    o.insert(QStringLiteral("schema"), QStringLiteral("proofreader-model-config-v1"));
    o.insert(QStringLiteral("enabled"), enableChk_->isChecked());
    o.insert(QStringLiteral("model_pack_path"), dirEdit_->text().trimmed());
    o.insert(QStringLiteral("threads"), threadsSpin_->value());
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Indented);
    QSaveFile f(configPath_);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
}

void ModelConfigDialog::onSaveClicked() {
    QString err;
    if (!saveToFile(&err)) {
        QMessageBox::warning(this, QString::fromUtf8("保存失败"), err);
        return;
    }
    accept();
}

}  // namespace proofreader
