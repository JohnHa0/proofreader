# 0.7.0 复测

三轮合成 TXT：3000 / 12000 / 50000 字单段进程级中位数为 39.05 / 39.38 / 54.40 ms，末轮 RSS 约18 MB。1000段32000字 CLI 内 p50 36.04 ms；1000数值事实、999处冲突的 CLI 内 p50 39.07 ms。前一组包含启动/报告，后两组排除启动/报告，不混用口径。

原始记录 [performance-0.7.0.json](performance-0.7.0.json)，复现仍用 `scripts/audit_bench.py`。没有真实模型或 ARM 指标。单段不主张比0.6.1更快，多段受益于固定正则复用。以下为历史记录。

---

# 0.6.1 复测（2026-12-01）

18 类规则、x86_64 Release，`scripts/audit_bench.py`：3000/12000/50000 字干净合成 TXT 三轮进程级中位数 29.35/31.38/48.33 ms；末轮 RSS 约 18–19 MB。1000 段/32000 字 CLI 内 p50 407.40 ms（排除启动和报告渲染，口径不同）。无真实权重，不含模型性能或准确率声明。原始数据见 [performance-2026-12-01.json](performance-2026-12-01.json)。

以下为历史记录：

---

# 0.2.0 性能复核（2026-11-16）

同机 x86_64 / Release / Qt 5.15.15，基线为提交 `12ed4c7`（已修复功能，尚未优化热路径）。原始汇总见 [performance-2026-11-16.json](performance-2026-11-16.json)。

| 合成 TXT 样本 | 优化前 | 优化后 | 口径 |
|---|---:|---:|---|
| 3000 字单段 | 117.14 ms | 27.00 ms | 3 次进程级中位数 |
| 12000 字单段 | 1427.77 ms | 33.63 ms | 同上 |
| 50000 字单段 | 23640.15 ms | 40.99 ms | 同上 |
| 1000 段 / 32000 字 | 115025.85 ms | 336.99 ms | 前 1 次，后 3 次 p50；CLI 内计时 |

单段三组末轮峰值 RSS 约 19–20 MB。数据均为干净合成文本（0 个问题），用于检查扩展趋势，不能代表真实公文质量、所有 DOCX 或极端错误密度的性能。多段样本消除了按块重复全文扫描；数值事实两两比较、超大问题列表仍可能成为更大规模输入的瓶颈。

复现：`python3 scripts/audit_bench.py --cli build/release/proofreader-cli --output /tmp/bench.json`。
内置 `proofreader-cli bench FILE --iterations 5` 输出 min/p50/p95，计入解析、词典初始化、规则，排除进程启动及报告渲染。
`/usr/bin/time` 统计整个子进程墙钟时间，**包含启动**；与 CLI 内计时不可直接相减推定某一模块耗时。

ARM/D2000、麒麟与模型性能仍待真机/权重，无外推指标。

---

以下为 0.1.0 历史记录（2026-11-08），不代表当前版本：

# Benchmark 报告

- 平台: x86_64 / Ubuntu 24.04.5 LTS, glibc 2.39, g++ 13.4.0, Qt 5.15.15（conda 环境 `proofreader`）
- 编译参数: 保守（无 -march=native/AVX2/DotProd/I8MM）
- 原则: **未运行的测试不得记为通过；无 ARM 设备/无模型权重的项一律留空并标 BLOCKED，不伪造数值。**
- 最后更新: 2026-11-08（T11/P7 最终验收）

---

## 1. 3000 字规则校审（x86_64 实测）

样本: 3000 汉字合成公文 docx（单段，`scripts/bench.sh --generate 3000` 或等价生成）。
测量方法: `/usr/bin/time -f "%e %M"`（子进程 wall 秒 / 峰值 RSS KB）+ Python `perf_counter`
（进程级 wall，含进程启动）各取多次。

| 指标 | 数值 | 备注 |
|------|------|------|
| 文件解析耗时（`inspect`，仅读取+SourceMap） | **≈5 ms**（min 4.8 / median 5.4 ms） | 进程级 wall，含启动 |
| 规则校审（`check --mode rules`，解析+12 规则） | **≈80 ms**（`/usr/bin/time` 子进程 wall，best of 3）/ ≈103 ms（进程级 wall） | 3000 字、0 issues |
| 规则处理耗时（check − inspect，min 基准） | **≈98 ms** | 进程级 wall 差值 |
| 峰值 RSS（规则版常驻） | **≈21 MB** | 远低于 P7.2 目标 <300 MB |
| 检出 issues | 0 | 合成样本为干净文本 |

**结论**: 3000 字规则校审全链路 < 0.15 s，**满足 P7.2 目标 ≤3 s**（余量充足）；
规则版常驻内存 ≈21 MB，**满足目标 <300 MB**。

> 历史统计纠正：`/usr/bin/time` 也包含子进程启动；两种测量的差异不能直接解释为启动开销。

---

## 2. 安装包体积（x86_64 实测）

| 产物 | 大小 | 目标（P7.2） | 结论 |
|------|------|--------------|------|
| `proofreader_0.1.0_x86_64_portable.tar.gz` | 635,262 B（≈621 KB） | 无模型规则版 <150 MB | 满足 |
| `proofreader_0.1.0_amd64.deb` | 636,270 B（≈621 KB） | 同上 | 满足 |
| 轻量模型完整版 | BLOCKED | <200~300 MB | 无 CSC 权重，未发布 |

SHA256 见 `dist/SHA256SUMS`（随发布产物，不入库）。

---

## 3. 模型性能（CSC）— BLOCKED

| 维度 | FP32 | INT8 | 备注 |
|------|------|------|------|
| p50 / p95 时延 | 留空 | 留空 | 无 ONNX Runtime（`PROOF_WITH_ONNX=OFF`）+ 无 CSC 权重 |
| 峰值 RSS | 留空 | 留空 | 同上 |
| 吞吐 | 留空 | 留空 | 同上 |

**BLOCKED 原因**: 无官方 CSC 模型权重（风险 B3）、本构建未启用 ONNX Runtime。
`OnnxCscBackend` 为骨架（`available()==false`），不产任何模型输出，不伪造时延/精度。
评估脚手架见 `tools/model_export/` 与 `docs/MODEL_EVALUATION.md`。

---

## 4. ARM（飞腾 D2000 / 麒麟 aarch64）— BLOCKED

P7.3 要求产出的 CSV **一律留空并标 BLOCKED**（无真机，不交叉伪造）：

- `docs/benchmark-arm-rules.csv` — **BLOCKED**（无 aarch64/D2000 设备）。
- `docs/benchmark-arm-csc.csv` — **BLOCKED**（无设备 + 无 CSC 权重 + 无 ORT）。

CSV 字段规格（待有真机后按此填充）:
`timestamp,arch,cpu,os,glibc,mode,model_version,model_sha256,quant_type,threads,batch,
input_chars,input_tokens,parse_ms,rule_ms,infer_ms,total_ms,p50_ms,p95_ms,peak_rss_mb,issues_count`。
准确率数据仅在存在明确 gold 标注时填写，不从推理输出自算"准确率"。

**跨平台等价性**（P7.1 矩阵"跨平台"行）: **BLOCKED**（无 D2000 真机，无法做同数据对照）。

---

## 5. 测量命令（可复现，x86_64）

```bash
# 规则校审基准（自动生成 3000 字合成 docx，best-of-N，可选 JSON）
scripts/bench.sh --generate 3000 --iterations 3 --output-json /tmp/bench3000.json

# 解析 vs 规则 分项（进程级 wall，含启动，15 次 min/mean/median）
build/release/proofreader-cli inspect  <doc3000.docx>   # 仅解析
build/release/proofreader-cli check <doc3000.docx> --mode rules --format json   # 解析+规则
```

> 0.2.0 已实现 CLI `bench`，见本文件顶部。ARM/模型规格 CSV 仍待相应环境。
