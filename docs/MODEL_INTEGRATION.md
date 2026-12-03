# 0.8.0 轻量模型接入与使用

## 使用模型校审

模型版安装包包含本地 ONNX Runtime CPU 引擎。校审时不联网，不需要 Python、CUDA 或显卡。

1. 打开“模型配置”，在“发现本地包”中选择 RBT3 或 ALBERT Tiny，点击“选用”。也可浏览已经解压的独立模型包目录。
2. 使用“自动匹配模型包”策略，后台校验权重和词表后保存配置。
3. 打开 TXT / DOCX，按 Shift+F5 执行规则与模型联合校审。F5 仍只运行规则。
4. 模型建议显示原字、候选和上下文，逐条审阅；模型建议不进入“接受安全建议”的自动处理范围。

本次默认优先 ALBERT Tiny，体积更小、实测精确率较高；RBT3 提供较高召回的备选。两个包均标为实验性增强。基础预训练包标为“预训练·掩码复核”，不会仅因出现在 models/ 中就自动成为默认纠错器。经过 CSC 训练的包使用单遍纠错。具体质量、体积和耗时见 [升级验收](UPGRADE_0.8.0.md)。

专名词典的规范名、现用名、简称、保护词及用户词典词条会过滤重叠的模型及表达修改建议；历史名称仍由术语规则提示。词典更新后立即重新应用保护，缓存只保存未过滤的模型输出。

综合校审由字词纠错、通用语言模型与 19 类规则协同完成。R19 的 29 个模板覆盖动宾搭配、关联词关系、句式杂糅、语义重复、主语结构和夹入字符，支持带修饰语的泛化匹配。上下文模型比较词语替换、长度变化和删除候选，提供倾向说明；它不以某个硬门限否决规则发现。表达建议可以直接接受、修改或保留，原文位置与解释始终可见。

未知漏字、多字、复杂事实和长距离语义关系仍可能漏检。数量加总需要独立数量关系引擎，数值一致性检查不等于通用算术核验。页眉、页脚、脚注仍按现有模型范围处理。模型概率与上下文分数不等同于实际准确率。

## 上下文表达复核

模型版另附约 11.17 MiB 的 `albert-tiny-context-int8` 通用语言模型。纠错包的 `context_pack` 字段指向同级配套目录；可在模型配置中启停或改选上下文模型，也可用模型配置 JSON 的 `context_pack_path` 指定兼容的本地 WordPiece / ONNX 语言模型。模型独立加载并保留会话，仅对表达候选评分。停用该选项仍保留表达规则。

等长替换比较掩码词语的相对概率；长度变化和删除比较相同边界字的条件概率。该分数只表示语言模型倾向，不是语法或文意真假的结论。规则负责定位候选，模型负责补充语境信息，用户负责选择最终表述。

模板资源位于 `resources/dictionaries/expression_patterns.json`，可由维护者扩展并重新构建，不需要为每个搭配添加 C++ 分支。规则管理中可以单独停用 `LANG.EXPRESSION`。

## CLI

```bash
build/onnx/proofreader-cli doctor --model-pack /absolute/path/to/pack
build/onnx/proofreader-cli check sample.txt --mode full --model-pack /absolute/path/to/pack --output report.json
build/onnx/proofreader-cli check sample.txt --mode full --model-config /absolute/path/to/model-config.json
```

显式 `--model-pack` 优先于模型配置，并选择 ONNX 后端；未指定时继续支持 `PROOF_MODEL_PACK_DIR` 与本地发现。显式模型配置中停用模型时维持停用。CLI 的 `--model-config` 可直接使用 GUI 保存的模型配置文件。`--config` 是原有应用规则配置，二者用途不同。

模型缺失、哈希或词表不匹配会报告原因。运行时出现张量类型、尺寸或推理错误时，会明确标注模型校审未完成，不会把空建议当作已成功检查。

## 构建模型版

```bash
cmake --preset onnx-release -DCMAKE_PREFIX_PATH=/path/to/qt-and-runtime-prefix
cmake --build --preset onnx-release -j 8
QT_QPA_PLATFORM=offscreen ctest --test-dir build/onnx --output-on-failure
```

本次开发环境的 ORT 头文件位于 `include/onnxruntime`，必要时传入 `-DONNXRUNTIME_INCLUDE_DIR=/path/to/include/onnxruntime` 与 `-DONNXRUNTIME_LIBRARY=/path/to/libonnxruntime.so`。以 doctor 的实际输出确认运行时启用情况。

发布时可传入 `-DPROOF_MODEL_PACK_DIR="/absolute/pack1;/absolute/pack2"`，把选定权重装入 `share/proofreader/models/`（模型版同时包含两个纠错包及配套上下文包）。启用 ONNX 时默认随包携带匹配的 Linux ORT 动态库与许可；Qt 继续复用兼容的系统/指定运行库。纯规则版仍可使用 `-DPROOF_WITH_ONNX=OFF` 独立构建。

## 模型准备、训练与导出

以下命令只在开发机执行。联网下载公开权重和数据发生在开发工具中，客户端仍离线。开发依赖见 `tools/model_export/requirements-dev.txt`。不要在用户运行环境安装训练依赖。

```bash
python tools/model_export/prepare_public_csc.py --output build/model-data

# 直接导出基础模型：不冒充成熟纠错模型，默认使用掩码复核
python tools/model_export/build_lightweight_csc_pack.py --preset rbt3
python tools/model_export/build_lightweight_csc_pack.py --preset albert-tiny
python tools/model_export/build_lightweight_csc_pack.py --preset albert-tiny --outdir models/albert-tiny-context-int8

# 正式 CSC 训练与教师蒸馏；步数和训练参数需通过独立评测选择
python tools/model_export/build_lightweight_csc_pack.py \
  --preset rbt3 --train-file build/model-data/train.json \
  --validation-file build/model-data/validation.json \
  --teacher shibing624/macbert4csc-base-chinese \
  --finetune-steps 6000 --keep-weight 0.05 --distill-weight 0.1 \
  --device cuda --save-checkpoint build/checkpoints/rbt3 \
  --outdir models/rbt3-csc-distilled-int8
```

ALBERT Tiny 的准确上游为 `voidful/albert_chinese_tiny`。离线时用 `--checkpoint /local/checkpoint --local-files-only`；已完成纠错训练的自有检查点可加 `--csc-checkpoint`。直接导出 MacBERT4CSC 使用 `--preset macbert4csc`，它可作较大的对照模型。

本次随附小模型经过 6000 步通用训练，再用 `learner-adapt.json` 进行 400 步书写错误适配。可将第一阶段保存的检查点传入 `--checkpoint` 继续训练；实际两阶段参数、上游和数据哈希见 `model-packs-0.8.0.json`。准备工具同时生成 `learner-dev.json` 和与训练、开发、早期诊断均不重叠的 `final-evaluation.json`。

工具支持 source/target 或 original_text/correct_text 格式的 JSON 数组、JSONL。拒绝无法按等长字符对齐的数据；不再默认用几十条内置句子训练。训练混入正确句子学习保持原文；教师与学生读取相同错误输入，仅在教师预测与标注一致的位置蒸馏。词表 ID 不一致会明确报错。训练集和验证集需分开，准备工具还核对最终测试子集的原文与答案没有出现在训练集。

仅从训练数据中出现至少三次的错字→正字对生成有向 `confusion_set.txt`，不使用验证或测试答案扩充候选。内置音形候选与该表联合约束建议。完整词表保留，避免裁剪导致专名变为未知字。

导出执行 ONNX 图检查、多种长度的 FP32/INT8 输出检查，并记录 argmax 一致率。该指标是导出检查，不等同于纠错准确率。`provenance.json` 记录源版本、训练数据哈希、教师、参数及依赖；模型包带权重/词表哈希、模型说明及可取得的上游许可，不由导出工具虚构统一授权。

## 真实 C++ 推理评测

```bash
build/onnx/proofreader-model-eval \
  --pack models/rbt3-csc-distilled-int8 \
  --data build/model-data/final-evaluation.json > model-evaluation.json
```

这会使用客户端的 C++ 分词、ONNX 推理与混淆集解码，统计字符级纠正精确率/召回率、正确句误报、会话加载时间、逐句 p50/p95 和进程峰值 RSS。语料身份、软件版本、模型及混淆集哈希一并记录。该工具不混入规则结果，也不把导出一致率当作纠错评测。

发布验收还需要运行 GUI/CLI 联合校审验证专名保护、原文定位、建议审阅及导出。公共中文拼写集不能替代真实公文金标语料；x86_64 的结果不能代替 D2000 实测。

## 上游资料

- [HFL RBT3 模型](https://huggingface.co/hfl/rbt3)
- [ALBERT Tiny 模型与分词说明](https://huggingface.co/voidful/albert_chinese_tiny)
- [MacBERT4CSC 教师模型](https://huggingface.co/shibing624/macbert4csc-base-chinese)
- [公共 CSC 数据集](https://huggingface.co/datasets/shibing624/CSC)
- [ONNX Runtime 量化说明](https://onnxruntime.ai/docs/performance/model-optimizations/quantization.html)
