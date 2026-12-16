#include "gui/modelConfigDialog.h"
#include "gui/uiTheme.h"

#include "inference/cscBackend.h"
#include "inference/modelManifest.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTextEdit>
#include <QVBoxLayout>

namespace proofreader {

ModelConfigDialog::ModelConfigDialog(const QString& configPath, QWidget* parent)
    : QDialog(parent), configPath_(configPath) {
    setWindowTitle(QString::fromUtf8("离线校审模型与扩展引擎管理中心"));
    resize(900, 740);
    setStyleSheet(UiTheme::dialogStyleSheet());

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    auto* tip = new QLabel(QString::fromUtf8(
        "模型在本机运行，公文内容不会上传。选用本地模型包后，使用 Shift+F5 运行联合校审。"
        "实验模型的建议需要结合上下文逐条确认，纠错能力与实测结果见模型说明。"));
    tip->setWordWrap(true);
    tip->setStyleSheet(QString::fromUtf8("color: #475569; font-size: 12px;"));
    layout->addWidget(tip);

    tabs_ = new QTabWidget;

    // ==================== Tab 1：主推已集成 ONNX INT8 轻量中文纠错引擎 ====================
    auto* tabMainScroll = new QScrollArea;
    tabMainScroll->setWidgetResizable(true);
    tabMainScroll->setFrameShape(QFrame::NoFrame);
    auto* tabMain = new QWidget;
    auto* mainLay = new QVBoxLayout(tabMain);
    mainLay->setContentsMargins(6, 6, 6, 6);
    mainLay->setSpacing(8);

    auto* cfgBox = new QGroupBox(QString::fromUtf8("主引擎配置（ONNX INT8 轻量中文纠错模型）"));
    auto* cg = new QGridLayout(cfgBox);
    cg->setContentsMargins(12, 14, 12, 12);
    cg->setVerticalSpacing(8);
    cg->setHorizontalSpacing(8);

#ifdef PROOF_HAVE_ONNX
    const QString ortText = QString::fromUtf8("ONNX Runtime CPU 引擎已启用");
    const QString ortStyle = QString::fromUtf8("color: #15803D; font-weight: 600;");
#else
    const QString ortText = QString::fromUtf8("此版本未包含模型引擎，请使用模型版安装包。规则校审仍可用。");
    const QString ortStyle = QString::fromUtf8("color: #B45309; font-weight: 600;");
#endif
    runtimeStatusLabel_ = new QLabel(ortText);
    runtimeStatusLabel_->setStyleSheet(ortStyle);
    runtimeStatusLabel_->setWordWrap(true);

    enableChk_ = new QCheckBox(QString::fromUtf8("启用深度模型校审增强（Shift+F5；若未配置或校验失败自动平滑回退 21 类规则模式）"));
    enableChk_->setChecked(true);

    activeBackendCombo_ = new QComboBox;
    activeBackendCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    activeBackendCombo_->setMinimumContentsLength(24);
    activeBackendCombo_->setObjectName("activeModelBackend");
    activeBackendCombo_->addItem(QString::fromUtf8("ONNX INT8 轻量纠错编码器（已实装：rbt3 / albert-tiny / macbert4csc）"),
                                 QStringLiteral("onnx_csc"));
    activeBackendCombo_->addItem(QString::fromUtf8("ELECTRA-Small 疑似错漏字判别器（扩展槽位 A）"),
                                 QStringLiteral("onnx_electra"));
    activeBackendCombo_->addItem(QString::fromUtf8("KenLM 量化统计语言模型（扩展槽位 B）"),
                                 QStringLiteral("kenlm_ngram"));
    activeBackendCombo_->addItem(QString::fromUtf8("GGUF 微型指令公文语病模型（扩展槽位 C）"),
                                 QStringLiteral("gguf_llm"));
    auto* backendItems = qobject_cast<QStandardItemModel*>(activeBackendCombo_->model());
    for (int i = 1; i < activeBackendCombo_->count(); ++i) backendItems->item(i)->setEnabled(false);

    presetCombo_ = new QComboBox;
    presetCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    presetCombo_->setMinimumContentsLength(24);
    applyPresetBtn_ = new QPushButton(QString::fromUtf8("选用模型"));

    dirEdit_ = new QLineEdit;
    dirEdit_->setPlaceholderText(QString::fromUtf8("包含 manifest.json、model.onnx 与 vocab.txt 的本地目录…"));
    browseBtn_ = new QPushButton(QString::fromUtf8("浏览目录…"));
    clearBtn_ = new QPushButton(QString::fromUtf8("卸载/清空"));
    verifyBtn_ = new QPushButton(QString::fromUtf8("立即校验加载"));

    threadsSpin_ = new QSpinBox;
    threadsSpin_->setRange(1, 16);
    threadsSpin_->setValue(2);
    threadsSpin_->setMinimumWidth(84);
    threadsSpin_->setMinimumHeight(30);
    threadsSpin_->setToolTip(QString::fromUtf8("ONNX Runtime CPU intra_op_num_threads，办公机推荐 2~4"));

    confidenceSpin_ = new QDoubleSpinBox;
    confidenceSpin_->setRange(0.50, 0.99);
    confidenceSpin_->setSingleStep(0.02);
    confidenceSpin_->setDecimals(2);
    confidenceSpin_->setValue(0.85);
    confidenceSpin_->setMinimumWidth(98);
    confidenceSpin_->setMinimumHeight(30);
    confidenceSpin_->setToolTip(QString::fromUtf8("候选字的全词表 Softmax 概率门限；数值不等同于纠错准确率，需要按模型与业务语料校准。"));

    confusionChk_ = new QCheckBox(QString::fromUtf8("仅建议内置及模型包混淆集中的候选（另有专名保护）"));
    confusionChk_->setChecked(true);

    strategyCombo_ = new QComboBox;
    strategyCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    strategyCombo_->setMinimumContentsLength(14);
    strategyCombo_->addItem(QString::fromUtf8("自动匹配模型包（推荐）"), QStringLiteral("auto"));
    strategyCombo_->addItem(QString::fromUtf8("单遍纠错（CSC 模型）"), QStringLiteral("direct_csc"));
    strategyCombo_->addItem(QString::fromUtf8("掩码复核（预训练 MLM）"), QStringLiteral("mlm_mask_verify"));

    accuracyProfileCombo_ = new QComboBox;
    accuracyProfileCombo_->setObjectName(QStringLiteral("accuracyProfileCombo"));
    accuracyProfileCombo_->addItem(QString::fromUtf8("均衡协同（CSC + 上下文双向复核，推荐）"), QStringLiteral("balanced"));
    accuracyProfileCombo_->addItem(QString::fromUtf8("公文高准守门（严控干净句误报）"), QStringLiteral("precision_guard"));
    accuracyProfileCombo_->addItem(QString::fromUtf8("深度探索模式（放宽近音召回）"), QStringLiteral("recall_explore"));
    accuracyProfileCombo_->setToolTip(QString::fromUtf8(
        "控制轻量纠错模型与配套上下文语言模型的双阶段复核门限：\n"
        "• 均衡协同：兼顾同音/双字词检出与无偏语言模型误报否决\n"
        "• 公文高准守门：提高边缘混淆对与虚词门限，最大限度压低误报\n"
        "• 深度探索模式：适度放宽核心同音字候选供人工逐条甄别"));

    cg->addWidget(new QLabel(QString::fromUtf8("编译引擎")), 0, 0);
    cg->addWidget(runtimeStatusLabel_, 0, 1, 1, 3);
    cg->addWidget(enableChk_, 1, 0, 1, 4);
    cg->addWidget(new QLabel(QString::fromUtf8("激活后端")), 2, 0);
    cg->addWidget(activeBackendCombo_, 2, 1, 1, 3);
    cg->addWidget(new QLabel(QString::fromUtf8("发现本地包")), 3, 0);
    cg->addWidget(presetCombo_, 3, 1, 1, 2);
    cg->addWidget(applyPresetBtn_, 3, 3);
    cg->addWidget(new QLabel(QString::fromUtf8("模型包目录")), 4, 0);
    cg->addWidget(dirEdit_, 4, 1);
    cg->addWidget(browseBtn_, 4, 2);
    cg->addWidget(clearBtn_, 4, 3);

    auto* paramRow = new QWidget;
    paramRow->setMinimumHeight(34);
    auto* pl = new QHBoxLayout(paramRow);
    pl->setContentsMargins(0, 2, 0, 2);
    pl->setSpacing(10);
    pl->addWidget(new QLabel(QString::fromUtf8("CPU 线程:")));
    pl->addWidget(threadsSpin_);
    pl->addWidget(new QLabel(QString::fromUtf8("最低置信度:")));
    pl->addWidget(confidenceSpin_);
    pl->addStretch(1);
    pl->addWidget(verifyBtn_);
    cg->addWidget(new QLabel(QString::fromUtf8("推理参数")), 5, 0);
    cg->addWidget(paramRow, 5, 1, 1, 3);
    cg->addWidget(new QLabel(QString::fromUtf8("推理策略")), 6, 0);
    cg->addWidget(strategyCombo_, 6, 1, 1, 3);
    cg->addWidget(new QLabel(QString::fromUtf8("严谨度档位")), 7, 0);
    cg->addWidget(accuracyProfileCombo_, 7, 1, 1, 3);
    cg->addWidget(confusionChk_, 8, 1, 1, 3);
    suspectOnlyChk_ = new QCheckBox("仅复核规则疑点及相邻段落（更快，可能漏检）");
    cg->addWidget(suspectOnlyChk_, 9, 1, 1, 3);
    contextReviewChk_ = new QCheckBox("启用双阶段上下文语言模型双向复核（同时增强字词防误报与用词句式评分）");
    contextReviewChk_->setChecked(true);
    cg->addWidget(contextReviewChk_, 10, 1, 1, 3);
    contextDirEdit_ = new QLineEdit;
    contextDirEdit_->setPlaceholderText("自动使用配套上下文模型（albert-tiny-context-int8）；也可指定其他语言模型包");
    auto* contextBrowse = new QPushButton("浏览目录…");
    cg->addWidget(new QLabel("上下文模型"), 11, 0);
    cg->addWidget(contextDirEdit_, 11, 1, 1, 2);
    cg->addWidget(contextBrowse, 11, 3);
    connect(contextBrowse, &QPushButton::clicked, this, [this]() {
        const auto path = QFileDialog::getExistingDirectory(this, "选择上下文语言模型", contextDirEdit_->text());
        if (!path.isEmpty()) { contextDirEdit_->setText(path); runValidation(); }
    });
    connect(contextReviewChk_, &QCheckBox::toggled, this, [this]() { runValidation(); });
    mainLay->addWidget(cfgBox);

    auto* valBox = new QGroupBox(QString::fromUtf8("模型清单解析与会话加载校验（manifest.json · SHA-256 · Ort::Session）"));
    auto* vl = new QVBoxLayout(valBox);
    validationBadge_ = new QLabel;
    validationBadge_->setObjectName("modelValidationBadge");
    validationBadge_->setWordWrap(true);
    manifestDetailEdit_ = new QTextEdit;
    manifestDetailEdit_->setReadOnly(true);
    manifestDetailEdit_->setMinimumHeight(140);
    vl->addWidget(validationBadge_);
    vl->addWidget(manifestDetailEdit_, 1);
    mainLay->addWidget(valBox, 1);

    tabMainScroll->setWidget(tabMain);
    tabs_->addTab(tabMainScroll, QString::fromUtf8("主纠错引擎（已集成 ONNX INT8）"));

    // ==================== Tab 2：预留扩展引擎插件槽位管理 ====================
    auto* tabExt = new QWidget;
    auto* extLay = new QVBoxLayout(tabExt);
    extLay->setContentsMargins(6, 6, 6, 6);
    extLay->setSpacing(10);

    auto* extIntro = new QLabel(QString::fromUtf8(
        "以下 3 类进阶模型扩展槽位已开放离线目录登记、运行参数管理与 manifest.json + SHA-256 完整性预校验（持久化至 proofreader-model-config-v2）：\n"
        "• 槽位 A（onnx_electra）：ELECTRA-Small 疑似错漏片段检测器（预期格式 onnx）；\n"
        "• 槽位 B（kenlm_ngram）：KenLM 量化字符级 N-gram 统计语言模型（预期格式 klm / bin）；\n"
        "• 槽位 C（gguf_llm）：GGUF 微型指令局部语病复核模型（预期格式 gguf）。\n"
        "说明：在对应原生推理运行时链接前，主引擎仍固定使用 Tab 1 的 ONNX 纠错与上下文模型，绝不伪造扩展推理结果。"));
    extIntro->setWordWrap(true);
    extIntro->setStyleSheet(QString::fromUtf8("color: #334155; font-size: 12px; background: #F8FAFC; "
                                              "border: 1px solid #E2E8F0; border-radius: 6px; padding: 8px;"));
    extLay->addWidget(extIntro);

    const auto defCfg = ModelRuntimeConfig::defaults();
    for (const auto& slot : defCfg.extensionSlots) {
        auto* box = new QGroupBox(QString::fromStdString(slot.displayName));
        auto* g = new QGridLayout(box);
        g->setSpacing(6);

        ExtSlotWidgets sw;
        sw.slotId = slot.slotId;
        sw.displayName = slot.displayName;
        sw.enabledChk = new QCheckBox(QString::fromUtf8("预登记启用该扩展槽位（ID: %1，待运行时挂载后激活）")
                                          .arg(QString::fromStdString(slot.slotId)));
        sw.enabledChk->setObjectName(QString::fromStdString("extEnable_" + slot.slotId));
        sw.enabledChk->setChecked(slot.enabled);
        sw.dirEdit = new QLineEdit;
        sw.dirEdit->setObjectName(QString::fromStdString("extDir_" + slot.slotId));
        sw.dirEdit->setPlaceholderText(QString::fromUtf8("可预先指定包含 manifest.json 的本地扩展模型包目录…"));
        auto* bBtn = new QPushButton(QString::fromUtf8("浏览…"));
        auto* cBtn = new QPushButton(QString::fromUtf8("清空"));
        sw.paramEdit = new QLineEdit(QString::fromStdString(slot.extraParam));
        sw.paramEdit->setObjectName(QString::fromStdString("extParam_" + slot.slotId));
        sw.statusLbl = new QLabel;
        sw.statusLbl->setObjectName(QString::fromStdString("extStatus_" + slot.slotId));
        sw.statusLbl->setWordWrap(true);
        sw.statusLbl->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 12px;"));

        g->addWidget(sw.enabledChk, 0, 0, 1, 4);
        g->addWidget(new QLabel(QString::fromUtf8("模型路径:")), 1, 0);
        g->addWidget(sw.dirEdit, 1, 1);
        g->addWidget(bBtn, 1, 2);
        g->addWidget(cBtn, 1, 3);
        g->addWidget(new QLabel(QString::fromUtf8("运行参数:")), 2, 0);
        g->addWidget(sw.paramEdit, 2, 1, 1, 3);
        g->addWidget(new QLabel(QString::fromUtf8("预检状态:")), 3, 0);
        g->addWidget(sw.statusLbl, 3, 1, 1, 3);

        QLineEdit* targetEdit = sw.dirEdit;
        connect(bBtn, &QPushButton::clicked, this, [this, targetEdit]() {
            const QString d = QFileDialog::getExistingDirectory(
                this, QString::fromUtf8("选择扩展模型目录"), targetEdit->text());
            if (!d.isEmpty()) {
                targetEdit->setText(d);
                refreshExtensionStatuses();
            }
        });
        connect(cBtn, &QPushButton::clicked, this, [this, targetEdit]() {
            targetEdit->clear();
            refreshExtensionStatuses();
        });
        connect(sw.enabledChk, &QCheckBox::toggled, this, [this](bool) { refreshExtensionStatuses(); });
        connect(sw.dirEdit, &QLineEdit::textChanged, this, [this](const QString&) { refreshExtensionStatuses(); });

        extWidgets_.push_back(sw);
        extLay->addWidget(box);
    }
    extLay->addStretch(1);
    tabs_->addTab(tabExt, QString::fromUtf8("扩展模型预留槽位（3 类接口）"));

    layout->addWidget(tabs_, 1);

    // 底部按钮栏
    auto* bottom = new QHBoxLayout;
    pathLabel_ = new QLabel(QString::fromUtf8("配置文件：") + configPath_);
    pathLabel_->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 11px;"));
    pathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    saveBtn_ = new QPushButton(QString::fromUtf8("保存模型配置"));
    saveBtn_->setObjectName(QStringLiteral("primaryBtn"));
    cancelBtn_ = new QPushButton(QString::fromUtf8("取消"));
    bottom->addWidget(pathLabel_, 1);
    bottom->addWidget(saveBtn_);
    bottom->addWidget(cancelBtn_);
    layout->addLayout(bottom);

    connect(browseBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onBrowseDir);
    connect(clearBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onClearDir);
    connect(applyPresetBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onApplyPresetClicked);
    connect(verifyBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onVerifyClicked);
    connect(saveBtn_, &QPushButton::clicked, this, &ModelConfigDialog::onSaveClicked);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
    connect(enableChk_, &QCheckBox::toggled, this, [this](bool) { runValidation(); });
    connect(activeBackendCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { runValidation(); });

    populateDiscoveredPresets();
    loadFromFile();
    refreshExtensionStatuses();
    runValidation();
}

void ModelConfigDialog::populateDiscoveredPresets() {
    presetCombo_->clear();
    const auto packs = discoverLocalModelPacks();
    if (packs.empty()) {
        presetCombo_->addItem(QString::fromUtf8("（暂未在 models/ 下发现本地模型包）"), QString());
        applyPresetBtn_->setEnabled(false);
        return;
    }
    for (const auto& p : packs) {
        presetCombo_->addItem(QString::fromStdString(p.label + " — " + p.path),
                              QString::fromStdString(p.path));
    }
    applyPresetBtn_->setEnabled(true);
}

void ModelConfigDialog::loadFromFile() {
    const ModelRuntimeConfig cfg = resolveActiveModelConfig(configPath_.toStdString());
    enableChk_->setChecked(cfg.enabled);
    const int bIdx = activeBackendCombo_->findData(QString::fromStdString(backendKindToId(cfg.activeBackend)));
    if (bIdx >= 0) activeBackendCombo_->setCurrentIndex(bIdx);
    dirEdit_->setText(QString::fromStdString(cfg.modelPackDir));
    threadsSpin_->setValue(cfg.threads);
    confidenceSpin_->setValue(cfg.minConfidence);
    confusionChk_->setChecked(cfg.requireConfusionSet);
    suspectOnlyChk_->setChecked(cfg.suspectOnly);
    contextReviewChk_->setChecked(cfg.contextReviewEnabled);
    contextDirEdit_->setText(QString::fromStdString(cfg.contextPackDir));
    const int sIdx = strategyCombo_->findData(QString::fromStdString(cfg.inferenceStrategy));
    if (sIdx >= 0) strategyCombo_->setCurrentIndex(sIdx);
    if (accuracyProfileCombo_) {
        const int pIdx = accuracyProfileCombo_->findData(QString::fromStdString(cfg.accuracyProfile));
        if (pIdx >= 0) accuracyProfileCombo_->setCurrentIndex(pIdx);
    }

    for (auto& sw : extWidgets_) {
        for (const auto& s : cfg.extensionSlots) {
            if (s.slotId == sw.slotId) {
                sw.enabledChk->setChecked(s.enabled);
                sw.dirEdit->setText(QString::fromStdString(s.packDir));
                sw.paramEdit->setText(QString::fromStdString(s.extraParam));
                break;
            }
        }
    }
}

ModelRuntimeConfig ModelConfigDialog::runtimeConfig() const {
    ModelRuntimeConfig cfg = ModelRuntimeConfig::defaults();
    cfg.enabled = enableChk_->isChecked();
    cfg.activeBackend = backendKindFromId(activeBackendCombo_->currentData().toString().toStdString());
    cfg.modelPackDir = dirEdit_->text().trimmed().toStdString();
    cfg.threads = threadsSpin_->value();
    cfg.minConfidence = confidenceSpin_->value();
    cfg.requireConfusionSet = confusionChk_->isChecked();
    cfg.suspectOnly = suspectOnlyChk_->isChecked();
    cfg.contextReviewEnabled = contextReviewChk_->isChecked();
    cfg.contextPackDir = contextDirEdit_->text().trimmed().toStdString();
    cfg.inferenceStrategy = strategyCombo_->currentData().toString().toStdString();
    if (accuracyProfileCombo_) {
        cfg.accuracyProfile = accuracyProfileCombo_->currentData().toString().toStdString();
    }
    cfg.extensionSlots.clear();
    for (const auto& sw : extWidgets_) {
        cfg.extensionSlots.push_back({
            sw.slotId,
            sw.displayName,
            sw.enabledChk->isChecked(),
            sw.dirEdit->text().trimmed().toStdString(),
            sw.paramEdit->text().trimmed().toStdString()
        });
    }
    return cfg;
}

void ModelConfigDialog::setModelPackDir(const QString& dir, bool enabled) {
    dirEdit_->setText(dir);
    enableChk_->setChecked(enabled);
    activeBackendCombo_->setCurrentIndex(0);
    runValidation();
}

void ModelConfigDialog::setExtensionSlotConfig(const QString& slotId, const QString& packDir,
                                               const QString& extraParam, bool enabled) {
    const std::string sid = slotId.toStdString();
    for (auto& sw : extWidgets_) {
        if (sw.slotId == sid) {
            sw.dirEdit->setText(packDir);
            if (!extraParam.isNull()) sw.paramEdit->setText(extraParam);
            sw.enabledChk->setChecked(enabled);
            break;
        }
    }
    refreshExtensionStatuses();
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

void ModelConfigDialog::onApplyPresetClicked() {
    const QString path = presetCombo_->currentData().toString();
    if (path.isEmpty()) return;
    dirEdit_->setText(path);
    enableChk_->setChecked(true);
    activeBackendCombo_->setCurrentIndex(0);
    runValidation();
}

void ModelConfigDialog::onVerifyClicked() {
    populateDiscoveredPresets();
    refreshExtensionStatuses();
    runValidation();
}

void ModelConfigDialog::refreshExtensionStatuses() {
    for (auto& sw : extWidgets_) {
        const auto st = inspectExtensionSlotPack(sw.slotId, sw.dirEdit->text().trimmed().toStdString());
        sw.statusLbl->setText(QString::fromStdString(st.summary));
        if (!st.configured) {
            sw.statusLbl->setStyleSheet(QString::fromUtf8("color: #64748B; font-size: 12px;"));
        } else if (st.manifestValid) {
            sw.statusLbl->setStyleSheet(QString::fromUtf8("color: #0369A1; font-size: 12px; font-weight: 600;"));
        } else {
            sw.statusLbl->setStyleSheet(QString::fromUtf8("color: #B45309; font-size: 12px; font-weight: 600;"));
        }
    }
}

void ModelConfigDialog::runValidation() {
    const auto generation = ++validationGeneration_;
    verifyBtn_->setEnabled(true);
    const ModelRuntimeConfig cfg = runtimeConfig();
    if (!cfg.enabled || (cfg.activeBackend == ModelBackendKind::OnnxCscEncoder && cfg.modelPackDir.empty())) {
        validationBadge_->setText(QString::fromUtf8("状态：未配置或已停用模型（当前使用 19 类本地增强规则模式）"));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #475569; font-weight: 600;"));
        manifestDetailEdit_->setPlainText(QString::fromUtf8(
            "推荐轻量级离线模型包布局（models/rbt3-csc-int8 或 models/albert-tiny-csc-int8）：\n"
            "  models/rbt3-csc-int8/\n"
            "  ├── manifest.json       (含模型 ID、opset、normalization 与 SHA-256)\n"
            "  ├── model.onnx          (实际导出的 ONNX 权重)\n"
            "  ├── vocab.txt           (BERT/RoBERTa WordPiece 中文词表)\n"
            "  ├── confusion_set.txt   (可选：附加自定义同音形近字表)\n"
            "  ├── model_card.md\n"
            "  └── SHA256SUMS\n\n"
            "提示：即使不加载模型，内置 19 类公文规则、专名词典与英文拼写检查也始终 100% 离线可用。"));
        return;
    }

    if (cfg.activeBackend != ModelBackendKind::OnnxCscEncoder) {
        auto backend = makeConfiguredModelBackend(cfg);
        validationBadge_->setText(QString::fromUtf8("当前选中扩展槽位 [%1]：%2")
            .arg(QString::fromStdString(backend->backendName()),
                 QString::fromStdString(backend->unavailableReason())));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #B45309; font-weight: 600;"));
        manifestDetailEdit_->setPlainText(QString::fromUtf8(
            "扩展槽位 [%1] 接口已预留就绪；在对应运行时插件挂载前，校审将自动安全回退至 19 类本地规则引擎。\n"
            "如需立即使用深度中文纠错模型，请将“激活后端”切回“ONNX INT8 轻量纠错编码器”。")
            .arg(QString::fromStdString(backend->backendName())));
        return;
    }

    const QString dir = QString::fromStdString(cfg.modelPackDir);
    const QString mPath = QDir(dir).filePath(QStringLiteral("manifest.json"));
    if (!QFileInfo::exists(mPath)) {
        validationBadge_->setText(QString::fromUtf8("校验失败：目录中缺少 manifest.json"));
        validationBadge_->setStyleSheet(QString::fromUtf8("color: #DC2626; font-weight: 600;"));
        manifestDetailEdit_->setPlainText(QString::fromUtf8("期望路径：%1\n原因：%2")
            .arg(mPath, QString::fromUtf8("请选择完整模型包目录")));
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

    const QFileInfo modelFi(QDir(dir).filePath(QString::fromStdString(manifest.modelFile)));
    const double sizeMb = modelFi.exists() ? (modelFi.size() / (1024.0 * 1024.0)) : 0.0;

    QStringList lines;
    lines << QString::fromUtf8("模型 ID     : %1").arg(QString::fromStdString(manifest.id));
    lines << QString::fromUtf8("模型版本    : %1").arg(QString::fromStdString(manifest.version));
    lines << QString::fromUtf8("模型来源    : %1").arg(QString::fromStdString(manifest.sourceModel));
    const auto contextPath = resolveContextModelPack(cfg);
    lines << QString("表达上下文  : %1").arg(contextPath.empty() ? "未配置（表达规则仍可使用）" : QString::fromStdString(contextPath));
    if (manifest.releaseStatus == "experimental")
        lines << QString::fromUtf8("发布状态    : 实验性增强；跨语料表现仍有差异，请结合上下文逐条确认建议");
    lines << QString::fromUtf8("协同校审    : 主模型处理字词；配套模型复核表达；规则检查结构与数值一致性");
    lines << QString::fromUtf8("权重体积    : %1 MiB (%2)")
                 .arg(QString::number(sizeMb, 'f', 2), QString::fromStdString(manifest.modelFile));
    lines << QString::fromUtf8("Runtime/格式: %1 / %2 (opset %3)")
                 .arg(QString::fromStdString(manifest.runtime),
                      QString::fromStdString(manifest.format))
                 .arg(manifest.opset);
    lines << QString::fromUtf8("最大窗口长度: %1 tokens").arg(manifest.maxTokens);
    lines << QString::fromUtf8("分词与策略  : %1 · %2")
                 .arg(QString::fromStdString(manifest.tokenizerType),
                      QString::fromStdString(manifest.normalization));
    lines << QString::fromUtf8("SHA-256 校验: %1").arg(QString::fromStdString(manifest.sha256));
    lines << QString::fromUtf8("防误报保护  : %1（最低置信度 %2）")
                 .arg(cfg.requireConfusionSet ? QString::fromUtf8("公文同音/形近混淆集已开启")
                                              : QString::fromUtf8("已关闭混淆集限制"),
                      QString::number(cfg.minConfidence, 'f', 2));

    validationBadge_->setText(QString::fromUtf8("正在后台校验权重并加载推理会话…"));
    validationBadge_->setStyleSheet(QString::fromUtf8("color: #2563EB; font-weight: 600;"));
    manifestDetailEdit_->setPlainText(lines.join("\n"));
    verifyBtn_->setEnabled(false);
    struct ProbeOutcome {
        bool cscOk = false;
        std::string cscReason;
        bool hasContext = false;
        bool contextOk = false;
        std::string contextDetail;
    };
    auto* watcher = new QFutureWatcher<ProbeOutcome>(this);
    connect(watcher, &QFutureWatcher<ProbeOutcome>::finished, this,
            [this, watcher, generation, lines, manifest]() mutable {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (generation != validationGeneration_) return;
        verifyBtn_->setEnabled(true);
        if (result.hasContext) {
            lines << QString::fromUtf8("上下文校验  : %1")
                         .arg(QString::fromStdString(result.contextDetail));
        }
        if (result.cscOk) {
            validationBadge_->setText(
                QString::fromUtf8("校验并加载成功：%1 已就绪%2，可使用“深度模型校审 (Shift+F5)”")
                    .arg(QString::fromStdString(manifest.id),
                         (result.hasContext && !result.contextOk)
                             ? QString::fromUtf8("（注：配套上下文模型未就绪，表达规则仍可用）")
                             : QString()));
            validationBadge_->setStyleSheet(QString::fromUtf8("color: #15803D; font-weight: 600;"));
        } else {
            validationBadge_->setText(QString::fromUtf8("不可用（将安全回退规则模式）：%1")
                .arg(QString::fromStdString(result.cscReason)));
            validationBadge_->setStyleSheet(QString::fromUtf8("color: #B45309; font-weight: 600;"));
            lines << QString();
            lines << QString::fromUtf8("不可用原因：%1").arg(QString::fromStdString(result.cscReason));
        }
        manifestDetailEdit_->setPlainText(lines.join("\n"));
    });
    watcher->setFuture(QtConcurrent::run([cfg, contextPath]() {
        ProbeOutcome out;
        auto backend = makeConfiguredModelBackend(cfg);
        out.cscOk = backend->available();
        out.cscReason = backend->unavailableReason();
        if (!contextPath.empty()) {
            out.hasContext = true;
            auto ctxBackend = makeCscBackend(contextPath, OnnxRuntimeOptions{cfg.threads});
            out.contextOk = ctxBackend->available();
            out.contextDetail = out.contextOk
                ? ("已就绪 (" + ctxBackend->modelId() + " v" + ctxBackend->modelVersion() + ")")
                : ("不可用：" + ctxBackend->unavailableReason());
        }
        return out;
    }));
}

bool ModelConfigDialog::saveToFile(QString* errorOut) const {
    std::string err;
    if (!runtimeConfig().saveToFile(configPath_.toStdString(), &err)) {
        if (errorOut) *errorOut = QString::fromStdString(err);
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
