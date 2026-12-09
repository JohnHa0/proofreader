# 中文轻量纠错与上下文模型评估报告（0.8.0+ 双阶段级联与保真量化实测更新）

> **当前状态（2026-12-08，双阶段级联升级）**：在原生 C++ ONNX Runtime CPU（1.32.0）基础上，完成了 **C++ 双阶段 `Direct-CSC + Context-MLM` 级联双向复核解码器**、**分级 3500 常用字同音/近音/形近混淆矩阵（`Core / Extended`）**、**相邻双字连词聚合解码**、**三种精度协同档位（`balanced` / `precision_guard` / `recall_explore`）**，并对 `rbt3-csc-int8` 执行了**逐通道 `QInt8` 保真量化 + 公文干净句负样本校准重导出**（FP32/INT8 argmax 一致率由 `95.33%` 提升至 **`96.74%`**）。
> **诚实边界**：公共中文拼写测试集结果不等同于真实党政公文金标语料准确率；两款纠错权重仍标记为 `experimental`（实验性增强，默认 `safeToOfferApply=false`，不进入“高置信采纳”自动批处理）；飞腾 D2000（aarch64）/ 银河麒麟真机推理延迟与内存仍为 **BLOCKED（待真机验收，绝不伪造估算值）**。

---

## 1. 复现命令（开发机离线评估与导出）

```bash
# 1) 构建开启 ONNX Runtime CPU 的客户端与 C++ 推理评测器
export PATH="$HOME/miniconda3/envs/proofreader/bin:$PATH"
export CMAKE_PREFIX_PATH="$HOME/miniconda3/envs/proofreader"
export PKG_CONFIG_PATH="$HOME/miniconda3/envs/proofreader/lib/pkgconfig"
cmake -S . -B build/onnx -DCMAKE_BUILD_TYPE=Release -DPROOF_WITH_ONNX=ON -DPROOF_BUILD_TESTS=ON
cmake --build build/onnx --parallel 8

# 2) 运行真实 C++ 分词 + ORT CPU + 双阶段 Context-MLM 级联复核评测（无规则混入）
./build/onnx/proofreader-model-eval \
  --pack models/albert-tiny-csc-int8 \
  --context-pack models/albert-tiny-context-int8 \
  --profile balanced \
  --data build/model-data/final-evaluation.json

./build/onnx/proofreader-model-eval \
  --pack models/rbt3-csc-int8 \
  --context-pack models/albert-tiny-context-int8 \
  --profile precision_guard \
  --data build/model-data/final-evaluation.json

# 3) CLI 自检与保留会话端到端基准测试
./build/onnx/proofreader-cli doctor --model-pack models/albert-tiny-csc-int8
./build/onnx/proofreader-cli bench tests/fixtures/simple.docx \
  --mode full --model-pack models/albert-tiny-csc-int8 --iterations 5
```

> 训练数据准备与蒸馏导出脚本见 `tools/model_export/prepare_public_csc.py` 与 `tools/model_export/build_lightweight_csc_pack.py`（详见 [MODEL_INTEGRATION.md](MODEL_INTEGRATION.md)）；训练工具与 Python 依赖不随客户端分发。

---

## 2. 候选路线与已集成/预留架构对比

| 路线 / 槽位 | 模型与实现形态 | 权重体积 | x86_64 实测查准 / 召回 | x86_64 3000 字热推理中位耗时 | 峰值 RSS (x86_64) | D2000 (aarch64) 实测 | 当前状态与定位 |
|---|---|---:|---|---|---|---|---|
| **B0（基线）** | R01–R19 共 19 类规则 + 专名词典 + Hunspell | 内嵌 | 55 条合成门禁 TP=29, FP=0, FN=0 | ~27 ms（纯规则） | ~21 MiB | BLOCKED | **默认常驻基线**；无模型时 100% 独立可用 |
| **B1（教师对照）** | `shibing624/macbert4csc-base-chinese` | ~400 MB (FP32) / ~103 MB (INT8) | 仅作离线蒸馏教师 | 不作为默认随包权重 | — | BLOCKED | 开发期蒸馏教师（仅在教师预测与标注一致处蒸馏） |
| **B2-A（已集成默认）** | `albert-tiny-csc-int8` + 双阶段 `Context-MLM` 级联 | **11.17 MiB** (+11.17 MiB 共享上下文包) | 均衡档 **87.1%** (108/124) / **40.6%** (108/266)<br/>高准档 **88.6%** (101/114) / **38.0%** (101/266) | 单句 `p50 = 10.0 ms` | **~96 MiB** | BLOCKED | **已集成首选超轻量包**（较初版召回相对提升 **+18.7%**，查准提升 **+2.1~3.6pt**） |
| **B2-B（已集成高召回）** | `rbt3-csc-int8` (v0.8.1 逐通道 `QInt8` + 干净公文校准) + 双阶段级联 | **52.69 MiB** (+11.17 MiB 共享上下文包) | 均衡档 **86.2%** (125/145) / **47.0%** (125/266)<br/>高准档 **88.5%** (123/139) / **46.2%** (123/266) | 单句 `p50 = 9.1 ms` | **~132 MiB** | BLOCKED | **已集成高精度高召回包**（较初版查准跃升 **+6.8~9.1pt**、干净句误报降 **38%**、速度提升 **36%**） |
| **Context LM（已集成配套）** | `albert-tiny-context-int8`（通用掩码语言模型） | **11.17 MiB** | 同时承担 **CSC 候选双向掩码复核** 与 **R19 表达对数似然比评分** | 仅在候选变更点按需触发并缓存 | 共享会话零重复驻留 | BLOCKED | **双用途核心配套包**（否决不通顺误报、挽救两字连词与高频同音错字） |
| **扩展槽位 A（预留）** | `onnx_electra` (`ELECTRA-Small` 疑似片段检测) | 目标 ~13 MB | 未接入运行时 | — | — | BLOCKED | **接口与配置预检已就绪**（待专项数据训练与挂载） |
| **扩展槽位 B（预留）** | `kenlm_ngram`（量化字符级 N-gram 语言模型） | 目标 8~25 MB | 未接入运行时 | — | — | BLOCKED | **接口与配置预检已就绪**（待 `libkenlm` 与公文语料构建） |
| **扩展槽位 C（预留）** | `gguf_llm`（`Qwen3-0.6B` 等局部语病复核） | 目标 ~360 MB | 未接入运行时 | — | — | BLOCKED | **接口与配置预检已就绪**（待 `llama.cpp` 受控局部 Diff 接入） |

- 固定测试集来源：`shibing624/CSC` 去重隔离测试子集共 **400 句**（200 句含错样本 + 200 句修订后干净样本，共 266 处预期字符修改；与训练集、验证集及早期诊断集的原文和答案完全无交集，见 [model-evaluation-0.8.0.json](model-evaluation-0.8.0.json)）。
- 升级前后冻结测试集对比（200 句 / 6,295 干净字符）：
  - `albert-tiny-csc-int8`：由初版 `P=85.0% / R=34.2% / F1=48.8% / cleanFP=8` 提升至 **`P=87.1% / R=40.6% / F1=55.4% / cleanFP=8`（均衡档）** 与 **`P=88.6% / R=38.0% / cleanFP=7`（公文高准守门档）**；
  - `rbt3-csc-int8`：由初版 `P=79.4% / R=42.1% / F1=55.0% / cleanFP=13` 跃升至 **`P=86.2% / R=47.0% / F1=60.8% / cleanFP=10`（均衡档）** 与 **`P=88.5% / R=46.2% / F1=60.7% / cleanFP=8`（公文高准守门档，每万字误报降至 `12.71` 处）**。

---

## 3. 发布门禁对照（§P4.4）

| 门禁指标 | 目标阈值 | x86_64 实测值（升级后） | D2000 (aarch64) 实测 | 门禁判定与处置策略 |
|---|---|---|---|---|
| 字符纠错查准率 Precision | ≥ 90%（公文标注测试集） | 公共集 ALBERT `87.1%~88.6%` / RBT3 `86.2%~88.5%` | — | **大幅逼近 90% 门禁，仍诚实标为 `experimental`**；模型建议维持人在环路确认，不混入高置信自动批改 |
| 3000 字推理延迟 | D2000 ≤ 30s | x86_64（2 线程）单句 `p50 = 9.1 ~ 10.0 ms`；3000 字热推理 `< 1.0s` | **BLOCKED**（无真机） | x86_64 充裕达标；ARM64 待飞腾 D2000 真机实测 |
| 峰值内存 RSS | < 1.5 GB | x86_64 实测 `85 ~ 133 MiB`（主模型+上下文双会话常驻） | **BLOCKED**（无真机） | x86_64 远低于上限；空闲线程已关闭自旋 |
| FP32 / INT8 导出一致性 | 同批样本图检查与输出核验 | ALBERT argmax 一致率 `99.17%`；RBT3 逐通道 `QInt8` 达 **`96.74%`**（较原 `95.33%` 显著提升） | — | 导出期自动校验通过（记录于 `provenance.json`） |
| 专名与词表防篡改 | 哈希校验 + 专名保护 | 权重与 `vocab.txt` 双 SHA-256 校验；专名词典与用户白名单自动豁免模型建议 | — | **PASS** |

---

## 4. 模型包与扩展槽位规范（§P5.1）

标准主引擎模型包目录（`models/<pack>/`）：
- `manifest.json`：含 `id`、`version`、`runtime`、`format`、`opset`、`max_tokens`、`input_names`、`output_names`、`tokenizer_type`、`normalization`（`direct_csc` 或 `mlm_mask_verify`）、`sha256`、`vocab_sha256`、`release_status`、`context_pack`；
- `model.onnx`：ONNX 动态量化 `QUInt8` 权重（流式校验原始二进制 SHA-256）；
- `vocab.txt`：完整 BERT/RoBERTa WordPiece 词表；
- `confusion_set.txt`（可选）：仅由训练集高频有向错正字对导出，与内置公文音形混淆簇联合防误报；
- `provenance.json`、`model_card.md`、`SHA256SUMS`。

预留扩展槽位（`onnx_electra` / `kenlm_ngram` / `gguf_llm`）同样支持在“模型配置 → 扩展模型预留槽位”或 `user-model-config.json` 中预先配置目录与参数，并由 `inspectExtensionSlotPack()` 对其 `manifest.json` 及权重文件执行离线格式与 SHA-256 完整性预检。
