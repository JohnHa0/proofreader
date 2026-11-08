# 中文 CSC 模型候选路线评估（implement.md §P4）

> 状态：**T8 脚手架已就位，实测部分 BLOCKED**。
> 无真实数据集、无模型权重、无飞腾 D2000 真机 → 所有精度/延迟/内存数字
> 均为**空白 + BLOCKED**，绝不填写伪造值。本文件为**评估模板**：
> 数据与权重落地后，按此表补齐实测并留档复现命令。

## 0. 复现命令（数据/权重到位后执行）

```bash
# 环境（conda proofreader；完全离线，所有操作本地执行）
source ~/miniconda3/etc/profile.d/conda.sh && conda activate proofreader

# 1) 数据准备（doc-level 分组切分，禁止跨集泄漏）
python tools/model_export/split_documents.py \
  --input <samples>.jsonl --outdir splits --train 0.8 --valid 0.1 --test 0.1 --seed 42

# 2) 许可核对（每个数据集，见 tools/model_export/dataset_license_checklist.md）
#    核对通过后方可训练/评估。

# 3) 评估（B1/B2 训练 + 导出 onnx，见 tools/model_export/requirements-dev.txt）
#    注：requirements-dev.txt 不随发布分发。
```

## 1. 候选路线对比（§P4.1）

| 路线 | 描述 | 精度（F1/查准） | 延迟（D2000 3000 字） | 峰值内存 | 部署体积 | 结论 |
|------|------|-----------------|----------------------|----------|----------|------|
| **B0** | 规则 + 错字词典 + 混淆集（**无模型基线**） | 已有（见 TEST_REPORT 规则套件） | 极低（毫秒级） | 低 | 极小 | **当前发布默认**；无模型即回退到此 |
| **B1** | MacBERT4CSC 精度对照 | BLOCKED | BLOCKED | BLOCKED | 大（BERT 级） | 仅作精度上限对照，非部署候选 |
| **B2** | 4~6 层轻量 CSC（**优先部署候选**） | BLOCKED | BLOCKED（目标 ≤30s） | BLOCKED（目标 <1.5GB） | 中 | 待数据/权重落地后训练评估 |
| **B3** | 混淆集候选 + 轻量排序器（性能备选） | BLOCKED | 目标更低 | 低 | 小 | B2 不达标时的性能备选 |

> 说明：B1 用于确定精度上限；B2 为默认部署目标；B3 为性能兜底。
> B0 已随 v0.1 发布（规则模式），模型为**可选增强**，缺失时自动回退 B0。

## 2. 发布门禁（§P4.4，达标后方可随包分发模型）

| 门禁 | 阈值 | 实测 | 备注 |
|------|------|------|------|
| 查准 Precision | ≥90%（须报告样本量 + 置信区间） | BLOCKED | 无标注测试集 |
| 延迟（D2000 aarch64） | 3000 字 ≤30s（>60s 需重估） | BLOCKED | 无 D2000 真机 |
| 峰值内存 RSS | <1.5GB | BLOCKED | 无 D2000 真机 |
| 量化 | FP32 / INT8 同测试集对照 | BLOCKED | 无模型权重 |

## 3. 模型包（§P5.1，权重到位后生成）

目录布局：
```
models/<pack>/
  manifest.json    # id/version/runtime/format/opset/max_tokens/input_names/output_names/tokenizer_type/normalization/sha256
  model.onnx       # 模型权重（*.onnx 已被 .gitignore 排除，不入库）
  vocab.txt | tokenizer.json
  model_card.md    # 用途/数据/指标/限制
  LICENSE
  SHA256SUMS
```

校验（`src/inference/modelManifest.{h,cpp}` 已实现）：
- 必填字段齐全、opset/max_tokens 合法；
- runtime ∈ {onnx, onnxruntime}、format == onnx；
- 模型文件存在且 SHA256 与 manifest 一致；
- **ONNX Runtime 未编译（`-DPROOF_WITH_ONNX=OFF`）→ 一律不可用**，自动回退规则模式。

## 4. 诚实声明

- 本项目**不伪造**任何精度/延迟/内存数字；无数据/权重/真机处一律 BLOCKED。
- 模型只产**候选建议**（位置+候选+分数），**绝不整段改写**。
- 当前发布（PROOF_WITH_ONNX=OFF）不含任何模型权重；`OnnxCscBackend` 为骨架，
  `available()` 恒为 false 并给出可读原因，`suggest()` 恒为空。
