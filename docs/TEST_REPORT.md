# Test Report

- Platform: x86_64 / Ubuntu 24.04.5 LTS, glibc 2.39（见 docs/system-profile-x86_64.txt）
- Qt 5.15.15 / g++ 13.4.0（conda 环境 `proofreader`）
- 最后更新：2026-11-07（T5/P3）
- 构建参数：保守（无 -march=native/AVX2/DotProd/I8MM）
- 原则：**未运行的测试不得记为通过；无 ARM 设备的项一律记 BLOCKED，不伪造数值。**

## 1. 自动化测试矩阵（ctest）

| 套件 | 覆盖 | 结果 | 耗时 |
|------|------|------|------|
| unit.basic | 码点工具/配置/NullCscBackend/CLI 版本 | PASS | 0.00s |
| unit.document | DOCX/TXT 读取、SourceMap、安全（zip-slip/broken archive）、只读语义（16 槽位） | PASS | 0.01s |
| unit.rules | 规则加载器/引擎/R01–R12/词典/Hunspell/HTML 转义（40 槽位） | PASS | 0.09s |
| unit.consistency | UTF-16→码点映射/实体日期抽取/R07/R08/R11/R12（20 槽位） | PASS | 0.03s |
| unit.service | ReviewService 工作线程/取消/用户词典（6 函数，见 §2） | PASS | 1.62s |

汇总：`ctest` **100% tests passed out of 5**（Total 1.76s，0 skipped）。

## 2. 服务层测试明细（T5/P3，proofreader-tests-service）

QtTest 实测输出（`proofreader-tests-service`）：

| 函数 | 断言要点 | 实测 |
|------|----------|------|
| initTestCase | 设置 PROOF_HUNSPELL_DIR | PASS |
| reviewSimpleDocx | simple.docx 读取+规则校审；校验每条 issue 的 `[startCp,endCp)` 合法且**正确定位** `sliceCp(block,startCp,endCp)==issue.original` | PASS（blocks=3 issues=1 elapsed=23ms） |
| longDocCompletes | ≥1 万字文档在**工作线程**完成，主线程不冻结；`!cancelled`、`ok`、blocks 非空、`elapsed<180000ms` | PASS（blocks=1 issues=1 elapsed=1461ms） |
| cancellationHonored | `startReview` 后立即 `cancel()` → 收到 `reviewCancelled`、`isRunning()==false` | PASS |
| userDictAddAndDedup | 用户词典同词幂等去重；空词/空白拒绝；仅写用户目录临时路径 | PASS |
| cleanupTestCase | 清理临时资源 | PASS |

Totals: 6 passed, 0 failed, 0 skipped, 1566ms。

**性能（x86_64 实测，非 ARM）**：12000 字中文长文档规则校审 ≈1.46s（CLI 主线程）/ ≈1.46s（服务线程）；
simple.docx 3 块 1 issue ≈23ms。ARM/D2000 数值见 §5（BLOCKED，不填数）。

## 3. GUI 手测清单（T5/P3 门禁）

> 门禁要求：打开 DOCX→校审→定位→接受/忽略→报告全流程；长文档 UI 不冻结、可取消。
> 本机无显示器，采用**离屏冒烟 + 逻辑层自动化**替代像素级点击；下列流程项标注了验证方式。

- [x] **离屏启动**：`QT_QPA_PLATFORM=offscreen proofreader-gui` 事件循环运行至超时（无崩溃、无异常；
      仅 offscreen 插件良性提示 `propagateSizeHints()`）。→ 已验证（§4）
- [ ] 打开 DOCX（左区显示文档来源/块树）→ 中区显示原文
- [ ] 点击「快速校审」→ 右上区出现问题列表（类别/严重度/位置）
- [ ] 点击某问题 → 中区高亮 `[startCp,endCp)` 且与 `issue.original` 一致（正确定位红线）
- [ ] 接受 / 忽略 / 加入用户词典（同词去重、空词拒绝）
- [ ] 长文档（≥1 万字）校审时 UI 不冻结、进度更新、可点「取消」即刻停止
- [ ] 「全面校审」在 NullCscBackend（available()==false）下**禁用**并给 tooltip，绝不伪造模型结果
- [ ] 导出/写回（占位）→ T6 实现并补充手测

**说明**：定位正确性已由自动化 `reviewSimpleDocx`（`sliceCp==issue.original`）与工作线程完成/取消
（`longDocCompletes`/`cancellationHonored`）在逻辑层证明；像素级点击流待有显示环境时补记。

## 4. 冒烟 / 端到端 CLI

- CLI `check simple.docx --mode rules --format json` → 合法 JSON，0 issues/warnings（simple.docx 为干净样本）。
- CLI 构造样本（重复标点 + 非法日期）→ 正确检出并码点定位（见 IMPLEMENTATION_STATUS Build & Tests）。
- 离屏 GUI 启动：exit=124（被 timeout 12s 杀掉 = 事件循环正常运行），无崩溃。

## 5. BLOCKED（不伪造数值）

- **ARM64 D2000 实测**：BLOCKED（无 aarch64/D2000 设备）。本文件所有性能数值均为 x86_64 实测，
  ARM 数值留空，待 P6/P7 有设备后补。
- **CSC 模型权重**：BLOCKED（无官方权重）。全面校审走 NullCscBackend，`available()==false`，
  不产任何模型结果、不伪造。
- **麒麟 glibc 兼容**：BLOCKED（无麒麟系统），按最低 glibc 2.17 保守参数预留。
