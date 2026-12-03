# 中文轻量纠错与上下文模型评估报告（0.8.0 实测更新）

> **当前状态（2026-12-03，v0.8.0）**：已完成原生 C++ ONNX Runtime CPU（1.32.0）接入、两款轻量中文拼写纠错模型（`albert-tiny-csc-int8`、`rbt3-csc-int8`）的两阶段蒸馏/适配与动态 INT8 量化导出、配套通用语言模型（`albert-tiny-context-int8`）上下文表达复核，以及基于客户端真实 C++ 分词/推理/解码链路的公共测试集实测。
> **诚实边界**：公共中文拼写测试集结果不等同于真实党政公文金标语料准确率；两款纠错权重均标记为 `experimental`（实验性增强，默认 `safeToOfferApply=false`，不进入“仅更正高置信项”自动批处理）；飞腾 D2000（aarch64）/ 银河麒麟真机推理延迟与内存仍为 **BLOCKED（待真机验收，绝不伪造估算值）**。

---

## 1. 复现命令（开发机离线评估与导出）

```bash
# 1) 构建开启 ONNX Runtime CPU 的客户端与 C++ 推理评测器
export PATH="$HOME/miniconda3/envs/proofreader/bin:$PATH"
export CMAKE_PREFIX_PATH="$HOME/miniconda3/envs/proofreader"
export PKG_CONFIG_PATH="$HOME/miniconda3/envs/proofreader/lib/pkgconfig"
cmake -S . -B build/onnx -DCMAKE_BUILD_TYPE=Release -DPROOF_WITH_ONNX=ON -DPROOF_BUILD_TESTS=ON
cmake --build build/onnx --parallel 8

# 2) 运行真实 C++ 分词 + ORT CPU + 混淆集解码评测（无规则混入）
./build/onnx/proofreader-model-eval \
  --pack models/albert-tiny-csc-int8 \
  --data build/model-data/final-evaluation.json

./build/onnx/proofreader-model-eval \
  --pack models/rbt3-csc-int8 \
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
| **B2-A（已集成默认）** | `albert-tiny-csc-int8` (`voidful/albert_chinese_tiny`) | **11.17 MiB** | **85.0%** (91/107) / **34.2%** (91/266) | **0.73 s** (727.4 ms) | **85.1 MiB** | BLOCKED | **已集成首选轻量包**（体积最小、查准较高，实验性增强） |
| **B2-B（已集成备选）** | `rbt3-csc-int8` (`hfl/rbt3` 3 层中文 RoBERTa) | **52.49 MiB** | **79.4%** (112/141) / **42.1%** (112/266) | **1.35 s** (1345.4 ms) | **121.0 MiB** | BLOCKED | **已集成高召回备选包**（召回更高，可在 GUI/CLI 一键切换） |
| **Context LM（已集成配套）** | `albert-tiny-context-int8`（通用掩码语言模型） | **11.17 MiB** | 供 R19 表达候选做对数似然比倾向评分 | 随表达候选按需触发并缓存 | 共享 <120 MiB | BLOCKED | **已集成配套包**（比较等长替换、变长及删除语境倾向） |
| **扩展槽位 A（预留）** | `onnx_electra` (`ELECTRA-Small` 疑似片段检测) | 目标 ~13 MB | 未接入运行时 | — | — | BLOCKED | **接口与配置预检已就绪**（待专项数据训练与挂载） |
| **扩展槽位 B（预留）** | `kenlm_ngram`（量化字符级 N-gram 语言模型） | 目标 8~25 MB | 未接入运行时 | — | — | BLOCKED | **接口与配置预检已就绪**（待 `libkenlm` 与公文语料构建） |
| **扩展槽位 C（预留）** | `gguf_llm`（`Qwen3-0.6B` 等局部语病复核） | 目标 ~360 MB | 未接入运行时 | — | — | BLOCKED | **接口与配置预检已就绪**（待 `llama.cpp` 受控局部 Diff 接入） |

- 固定测试集来源：`shibing624/CSC` 去重隔离测试子集共 **400 句**（200 句含错样本 + 200 句修订后干净样本，共 266 处预期字符修改；与训练集、验证集及早期诊断集的原文和答案完全无交集，见 [model-evaluation-0.8.0.json](model-evaluation-0.8.0.json)）。
- 干净句误报情况（200 句 / 6,295 干净字符，置信度门限 `0.85` + 音形混淆集开启）：`albert-tiny-csc-int8` 为 `8/200`（每万字 `12.71` 处），`rbt3-csc-int8` 为 `13/200`（每万字 `20.65` 处）。

---

## 3. 发布门禁对照（§P4.4）

| 门禁指标 | 目标阈值 | x86_64 实测值（0.8.0） | D2000 (aarch64) 实测 | 门禁判定与处置策略 |
|---|---|---|---|---|
| 字符纠错查准率 Precision | ≥ 90%（公文标注测试集） | 公共集 ALBERT `85.0%` / RBT3 `79.4%` | — | **标为 `experimental` 实验增强**；模型建议一律逐条人工确认，禁止混入自动高置信批改 |
| 3000 字推理延迟 | D2000 ≤ 30s | x86_64（2 线程）ALBERT `0.73s` / RBT3 `1.35s`；CLI 全链路冷启动 `0.92s` | **BLOCKED**（无真机） | x86_64 充裕达标；ARM64 待飞腾 D2000 真机实测 |
| 峰值内存 RSS | < 1.5 GB | x86_64 实测 `73 ~ 121 MiB` | **BLOCKED**（无真机） | x86_64 远低于上限；空闲线程已关闭自旋 |
| FP32 / INT8 导出一致性 | 同批样本图检查与输出核验 | ALBERT argmax 一致率 `99.17%`；RBT3 `95.33%` | — | 导出期自动校验通过（记录于 `provenance.json`） |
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
