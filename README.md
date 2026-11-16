# 公文智能校审系统（proofreader）

轻量级、**离线** 的公文（DOCX/TXT）校对辅助系统。C++17 + Qt 5 Widgets，
双架构目标：飞腾腾锐 D2000（aarch64，主）与 x86_64 Linux。

完整需求与实施计划见 [`implement.md`](implement.md)（任务书 V2.0）与
[`实施方案.md`](实施方案.md)（任务分解 T0–T11）。

## 当前版本：0.2.0

本轮复核与升级见 [审查报告](docs/REVIEW_2026-11-16.md)，操作说明见 [使用手册](docs/USER_GUIDE.md)。

## 功能（分阶段交付）

| 阶段 | 内容 |
|---|---|
| P0 | 环境探测、CMake 工程骨架、核心 API、`proofreader-cli doctor` |
| P1 | DOCX/TXT 解析、码点偏移映射（codepoint SourceMap） |
| P2 | 规则引擎 R01–R12、Hunspell 英文拼写 |
| P3 | Qt GUI 工作台、JSON/HTML 报告、**安全** DOCX 副本导出（不改动原文） |
| P4/P5 | CSC 模型实验与 ONNX 后端（开发机；默认关闭） |
| P6/P7 | 双架构打包、最终验收 |

## 红线（摘要）

- 不静默修改原始 DOCX；写回只产生新文件副本。
- 完全离线：不请求公网、不上传内容、不埋点、不自动升级系统库。
- 模型只产出候选建议，不整段改写；未核实规则不得伪称违反国标条款。
- 禁止伪造 ARM/D2000 实测指标；无设备项一律标 BLOCKED。

## 构建（开发机，conda-forge 环境，无需 root）

```bash
conda create -n proofreader -y -c conda-forge cmake ninja qt=5.15 libzip hunspell
conda activate proofreader
export PKG_CONFIG_PATH="$CONDA_PREFIX/lib/pkgconfig"
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release \
      -DPROOF_WITH_ONNX=OFF -DPROOF_BUILD_TESTS=ON
cmake --build build/release --parallel
ctest --test-dir build/release --output-on-failure
```

## 使用（规则版，T0–T7 已交付）

```bash
./build/release/proofreader-cli --version
./build/release/proofreader-cli doctor                    # 环境自检
# 查看文档结构/块（P1）
./build/release/proofreader-cli inspect path.docx --json
# 规则校审，输出 JSON / HTML 报告（report-schema-v1，含源 sha256/未检结构/apply_supported）
./build/release/proofreader-cli check path.docx --mode rules --format json
./build/release/proofreader-cli check path.docx --mode rules --format html --output report.html
# 副本写回：仅接受指定 issue，只产新副本（绝不改动原文件；宏/签名/加密文档拒绝）
# 不带 --id 时接受全部可回写 issue；--id 可多次指定（格式 <rule_id>#<block_id>#<start_cp>，如 PUNCT.DUPLICATE#p1#2）
./build/release/proofreader-cli apply path.docx --output out.docx --id PUNCT.DUPLICATE#p1#2
./build/release/proofreader-gui                   # Qt 工作台（T5 起提供完整 UI）
```

```bash
# 内置基准：解析、资源初始化、规则总耗时（排除进程启动与报告渲染）
./build/release/proofreader-cli bench path.docx --iterations 5 --output bench.json
```

GUI 支持 HTML/JSON 报告（含审阅状态）、已接受建议的 DOCX 副本导出、问题搜索与状态筛选。
Ctrl+O 打开文档，F5 开始校审；TXT 支持报告导出，DOCX 支持符合单一普通文本节点条件的修订副本。
规则覆盖正文/标题/表格文本；页眉、页脚、脚注可预览，内置规则暂不覆盖这些范围。

性能对比与复现步骤见 [BENCHMARK.md](docs/BENCHMARK.md)。

> 模型（CSC）当前为 `NullCscBackend`（无官方权重，BLOCKED），全面校审不产任何模型结果。
> 详见 [`docs/KNOWN_LIMITATIONS.md`](docs/KNOWN_LIMITATIONS.md) 与 [`docs/TEST_REPORT.md`](docs/TEST_REPORT.md)。

## 目录

```
include/proofreader/api/   对外 C++ API（类型与接口）
src/                       common/document/rules/spelling/consistency/
                           inference/service/export/cli/gui
tests/                     unit/integration/fixtures/golden/perf/security
config/app.default.json    默认配置（限额、路径、文档类型）
scripts/probe_system.sh    只读环境探测 → docs/system-profile-<arch>.txt
docs/                      状态、架构、测试报告、已知限制
```
