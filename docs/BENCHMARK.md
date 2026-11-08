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

> 说明: `/usr/bin/time` 只计子进程自身 wall（不含 fork/exec 启动），Python `perf_counter`
> 计进程级 wall（含启动），两者差约 20 ms 即进程启动开销。均如实记录。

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

> CLI 内置 `bench` 子命令当前为占位（`src/cli/main.cpp`），真实基准由 `scripts/bench.sh`
> 驱动 `check` 完成；待 P7 有真机/模型后实现 CLI `bench` 并产出 P7.3 规格 CSV。
