# 0.8.0 最新验收

ONNX 模型版与纯规则版均通过 CTest 13/13。新增验证包括真实 CSC 推理、真实上下文词语/变长/删除评分、模型输出契约、二进制和词表哈希、29 个表达模板的正负例、Unicode 定位、缓存、后台配置与人工接受/导出。

55 条定点合成回归集覆盖 19 类规则，TP=29、FP=0、FN=0；不能作为真实文稿准确率。固定公共 CSC 子集的实际结果见 [UPGRADE_0.8.0.md](UPGRADE_0.8.0.md) 和 `model-evaluation-0.8.0.json`。以下为历史记录。

---

# 0.7.0 最新验收

Release 构建与 CTest 12/12 通过，含质量评测器故意错标验证、38条定点合成集、局部缓存冷/热/资源失效与结果等价、数值小数/归一单位/多冲突、模型复用/邻域模拟、异步打开/取消/后台导出、分组更正撤销、预设管理及既有完整 GUI/CLI 流程。

完整边界见 [UPGRADE_0.7.0.md](UPGRADE_0.7.0.md)。合成性能与质量汇总分别为 `performance-0.7.0.json`、`quality-0.7.0.json`，不用于推断真实模型精度或 ARM 性能。以下是历史验收记录。

---

# 0.6.1 最新验收（2026-12-01）

Release 构建与 CTest 10/10 通过，约 2.21 秒。新增 UTF-8/UTF-16LE/BE TXT 字节级导出、损坏文件保留当前文档、重叠修改、隐藏选择、批量连续重跑及导入规则包、批量 GUI 线程更新、1280×800 布局、WordPiece/合成 logits 和模型配置测试。

完整检查矩阵、截图和未验收项见 [REVIEW_2026-12-01.md](REVIEW_2026-12-01.md)，性能原始汇总见 [performance-2026-12-01.json](performance-2026-12-01.json)。以下保留各阶段历史记录，不作为当前模型能力的声明。

---

# 0.2.0 复核验证（2026-11-16）

最新验证以本节及 [复核报告](REVIEW_2026-11-16.md) 为准，下方原阶段验收记录保留为历史。

- Release 构建；CTest 10/10 套件通过：基础、解析、规则、一致性、CLI 集成、服务、导出、模型接口、GUI 集成、分窗/缓存纯函数。
- 新增回归：跨块同位置不漏报、真实块序、多个替换在同一 w:t 生效、连续重复标点一次修正、段末日期/附件锚点、代理对、完成回调连续重启、词典写入失败不记录成功。
- GUI 自动化（Qt offscreen）：打开 DOCX→校审→选中重复标点→接受→导出 JSON/HTML→验证 accepted 与源 SHA256→导出副本→验证源未变与拒绝覆盖→打开新文件清除旧结果。
- CLI 自动化：bench JSON 指标、迭代参数错误、输入不存在、结果写入、报告目标与源相同的保护。
- 性能方法与原始汇总：BENCHMARK.md、performance-2026-11-16.json。
- 发布验证：0.2.0 deb/tar.gz 生成成功，SHA256SUMS 已输出；解压后指定 PROOF_RUNTIME_PREFIX，doctor 和真实 fixture 的 check 成功。未指定匹配运行库时本机缺 libzip.so.5，已如实记录并补启动器前缀支持。未安装 deb。
- 脚本验证：bench.sh 生成 3000 字 DOCX、两轮基准成功；损坏 ZIP 非零退出且不生成假性能结果。audit_bench.py 三轮复测：50000 字单段中位数 40.52 ms，多段 p50 335.79 ms。
- GUI 原生显示效果、打印排版与麒麟/D2000 真机尚未验证；模型推理无权重，不能作准确率承诺。

---

# Test Report

- Platform: x86_64 / Ubuntu 24.04.5 LTS, glibc 2.39（见 docs/system-profile-x86_64.txt）
- Qt 5.15.15 / g++ 13.4.0（conda 环境 `proofreader`）
- 最后更新：2026-11-08（T10/P6 打包与离线校验）
- 构建参数：保守（无 -march=native/AVX2/DotProd/I8MM）
- 原则：**未运行的测试不得记为通过；无 ARM 设备的项一律记 BLOCKED，不伪造数值。**

## 1. 自动化测试矩阵（ctest）

| 套件 | 覆盖 | 结果 | 耗时 |
|------|------|------|------|
| unit.basic | 码点工具/配置/NullCscBackend/CLI 版本 | PASS | 0.00s |
| unit.document | DOCX/TXT 读取、SourceMap、安全（zip-slip/broken archive）、只读语义（16 槽位） | PASS | 0.01s |
| unit.rules | 规则加载器/引擎/R01–R12/词典/Hunspell/HTML 转义（40 槽位） | PASS | 0.09s |
| unit.consistency | UTF-16→码点映射/实体日期抽取/R07/R08/R11/R12（20 槽位） | PASS | 0.03s |
| unit.service | ReviewService 工作线程/取消/用户词典（6 函数，见 §2） | PASS | 1.57s |
| unit.export | 报告导出/SHA256/JSON schema/副本写回事务/宏拒绝/规则→apply 端到端（9 函数，见 §3） | PASS | 0.01s |
| unit.model | 模型清单加载/校验/OnnxCscBackend 骨架/后端工厂/缺失回退（14 函数，见 §3.5） | PASS | 0.01s |
| unit.inference | 自然句切分/带重叠分窗（码点映射回原文）/增量缓存键 SHA256（15 函数，见 §3.6） | PASS | <0.01s |

汇总：`ctest` **100% tests passed out of 8**（Total ≈1.7s，0 skipped）。各套件 QtTest 实测
（含 init/cleanupTestCase）：basic 9、document 16、rules 40、consistency 20、service 6、export 9、model 16、inference 17。

> **规则包版本**：`resources/rules/builtin_rules.json` `package_version=1.1.0`（T7 起）。
> T7 将 `PUNCT.DUPLICATE` 标记 `autofix_safe=true`（12 条规则中唯一可回写项，对应 implement.md
> P3.3 示例 `，，`→`，`），使 `check → report(apply_supported=true) → apply` 全流程在真实内置规则包
> 下可运行（见 §3 `ruleToApplyE2E` 与 §5）。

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
simple.docx 3 块 1 issue ≈23ms。ARM/D2000 数值见 §7（BLOCKED，不填数）。

## 3. 导出层测试明细（T6/P3，proofreader-tests-export）

QtTest 实测输出（`proofreader-tests-export`）：

| 函数 | 断言要点 | 实测 |
|------|----------|------|
| initTestCase | 环境/夹具路径准备 | PASS |
| sha256Stable | 同输入同哈希、不同输入不同哈希 | PASS |
| jsonReportSchema | `report-schema-v1` 字段齐备；position `[startCp,endCp)`/original/suggestion/apply_supported 正确 | PASS |
| crossRunNotApplyable | 命中跨 run → `apply_supported=false`，绝不写回 | PASS |
| copyWritebackSingleWt | 单 w:t `研究，，决定部署。` span[2,4)`，，`→`，` → 输出 `研究，决定部署。`；**原文件字节不变**、未改成员哈希一致 | PASS |
| unmodifiedPartsIdentical | 未改成员逐字节一致（重哈希验证） | PASS |
| copyRejectMacro | macro.docx（含 vbaProject.bin）拒绝写回 | PASS |
| ruleToApplyE2E | **真实内置规则包端到端**：载入 `builtin_rules.json`（`package_version==1.1.0`）→ 断言 `PUNCT.DUPLICATE` 为唯一 `autofix_safe=true` → `makeBuiltInDetectors()+loadRules` 检出 `，，` issue 且 `safeToOfferApply=true`、`isApplySupported=true` → `renderJsonReport` 中 `apply_supported=true` → `DocxCopyWriter::writeCopy` 产 `研究，决定部署。` 副本、`applied==1/skipped==0`、**源 SHA256 前后一致** | PASS |
| cleanupTestCase | 清理临时资源 | PASS |

Totals: 9 passed, 0 failed, 0 skipped, ~5ms。

**正确性红线（副本写回）**：写回**只产生新副本**，绝不静默修改原始 DOCX；写回前重定位
`locateTarget` 多重校验（delText/自闭合/`>` 边界/`xmlUnescape(raw)==decoded`/
`decoded[ba,bb)==original`）任一不符即保守跳过；`zip_file_add` 成功返回文件索引、失败 -1，
判失败必须 `== -1`（此前 `!= 0` 误判致 `zip_close` SEGV，已修复）。

## 3.5 模型层测试明细（T8/P4，proofreader-tests-model）

QtTest 实测输出（`proofreader-tests-model`）：

| 函数 | 断言要点 | 实测 |
|------|----------|------|
| initTestCase | 临时目录准备 | PASS |
| loadValid | 合法清单 JSON → `loadModelManifest` 成功、字段齐备 | PASS |
| loadRejectsNotJson | 非 JSON → 失败、`error` 非空 | PASS |
| loadRejectsMissingFields | 缺必填字段 → 失败 | PASS |
| validateGoodPack | 文件齐全 + SHA256 匹配 + runtime=onnx 但 ORT 未编译 → 仅 `ONNX Runtime not compiled` 问题 | PASS |
| validateBadHash | SHA256 不匹配 → 失败、问题含 hash | PASS |
| validateMissingFile | `model.onnx` 缺失 → 失败 | PASS |
| validateIncompatibleRuntime | runtime=tensorflow → 不支持运行时 | PASS |
| validateOnnxNotCompiled | runtime=onnx + ORT 未编译 → 明确「ONNX Runtime 未编译」 | PASS |
| backendEmptyDirUnavailable | `OnnxCscBackend("")` → `available()==false`、原因非空 | PASS |
| backendMissingManifest | 目录无 manifest → 不可用、原因含 manifest | PASS |
| backendBadManifest | manifest 非法 JSON → 不可用 | PASS |
| backendValidPackButOnnxOff | 合法包但 ORT 关闭 → `manifest().id=="csc-small"`、`available()==false`、原因含 `ONNX Runtime`、`suggest()` 空 | PASS |
| factoryEmptyIsNull / factoryNonEmptyIsOnnx | 工厂：空路径→`null`，非空→`onnx` | PASS（各 1 函数） |
| cleanupTestCase | 清理临时资源 | PASS |

Totals: 16 passed, 0 failed, 0 skipped（真实用例 14，含 init/cleanupTestCase 共 16 行）。

**诚实声明**：`OnnxCscBackend` 为**骨架**——当前构建 `-DPROOF_WITH_ONNX=OFF`（未集成 ONNX
Runtime），故 `available()` 恒 `false`、`suggest()` 恒空、绝不伪造任何模型候选。清单解析/校验/
后端工厂/缺失回退均为真实可测逻辑，不依赖模型权重。

## 3.6 推理纯函数测试明细（T9/P5，proofreader-tests-inference）

QtTest 实测输出（`proofreader-tests-inference`）。这些是 implement.md P5.2 中**不依赖 ONNX
Runtime** 的纯逻辑（句子分窗 + 增量缓存键），可在当前 `-DPROOF_WITH_ONNX=OFF` 构建下真实运行。

| 函数 | 断言要点 | 实测 |
|------|----------|------|
| initTestCase | 无外部依赖（纯函数，无需夹具） | PASS |
| splitThreeSentences | `"第一句。第二句！第三句？"` → 3 自然句；每句 `sliceCp` 映射回原文一致（含终止符） | PASS |
| splitSkipsBlankRuns | `"甲。\n\n乙！"` 跨空白/换行 → 2 句，空白不产生空句 | PASS |
| splitTrailingNoTerminator | `"开头结尾无标点"` → 1 句 `[0, 全码点数)` | PASS |
| splitEmpty | 空串 / 纯空白 → 空结果 | PASS |
| shortSentenceOneWindow | `"短句。"` maxTokens=512 → 单窗 `[0,3)`，`partOfLongSentence=false`，`text` 一致 | PASS |
| longWindowsCoverWithoutGaps | 20 汉字长句 maxTokens=8/overlap=2 → 3 窗 `[0,8][6,14][12,20]`；每窗 `text==sliceCp`、长度≤8；相邻重叠恰=2；`[0,20)` 全覆盖无缺口；均 `partOfLongSentence=true` | PASS |
| longWindowsNoOverlap | overlap=0 → `[0,8][8,16][16,20]` 无缝（`w[i+1].start==w[i].end`），末端=20 | PASS |
| clampsOverlapToHalfWindow | overlap=100 被夹取到 maxTokens/2=2；step 恒>0 收敛，末端=20，起点严格递增 | PASS |
| clampsMaxTokensMinimum | maxTokens=0 夹取到 2；`"abcdef."` 7 码点 → 4 窗，覆盖 `[0,7)` | PASS |
| cacheKeyDeterministic | 同输入同键；键长 64（SHA256 hex） | PASS |
| cacheKeyDiffersByParagraph | 仅 `paragraphHash` 不同 → 键不同 | PASS |
| cacheKeyDiffersByModelAndConfig | 仅 `modelVersion` 不同、或 `configVersion` "1" vs 空(none) → 键不同 | PASS |
| cacheKeyCanonicalContainsFields | 规范化串含各字段值、`\x1F` 分隔符、空字段归一 `none` | PASS |
| cacheKeyValidRejectsEmpty | 缺 `paragraphHash`/`modelVersion` 必填字段 → `valid()==false`；补齐→true | PASS |
| cacheKeyReadableNormalizesOptional | 可读键含 `para=h`、`|dict=none`、`|cfg=none`（可选空字段归一） | PASS |
| cleanupTestCase | 无资源需清理 | PASS |

Totals: 17 passed, 0 failed, 0 skipped（真实用例 15，含 init/cleanupTestCase 共 17 行）。

**诚实声明**：本套件只覆盖 P5.2 的**纯函数**（句子切分/带重叠分窗/码点映射回原文；增量缓存键
SHA256）。推理本体——ORT 模型执行、线程数调优、FP32/INT8 精度·时延指标、ARM·x86 输出等价——
仍为 **BLOCKED**（本构建无 ONNX Runtime、无 CSC 权重、无 aarch64/D2000 设备），此处不伪造任何
模型输出或指标（见 §7）。

## 4. GUI 手测清单（T5/P3 门禁）

> 门禁要求：打开 DOCX→校审→定位→接受/忽略→报告全流程；长文档 UI 不冻结、可取消。
> 本机无显示器，采用**离屏冒烟 + 逻辑层自动化**替代像素级点击；下列流程项标注了验证方式。

- [x] **离屏启动**：`QT_QPA_PLATFORM=offscreen proofreader-gui` 事件循环运行至超时（无崩溃、无异常；
      仅 offscreen 插件良性提示 `propagateSizeHints()`）。→ 已验证（§5）
- [ ] 打开 DOCX（左区显示文档来源/块树）→ 中区显示原文
- [ ] 点击「快速校审」→ 右上区出现问题列表（类别/严重度/位置）
- [ ] 点击某问题 → 中区高亮 `[startCp,endCp)` 且与 `issue.original` 一致（正确定位红线）
- [ ] 接受 / 忽略 / 加入用户词典（同词去重、空词拒绝）
- [ ] 长文档（≥1 万字）校审时 UI 不冻结、进度更新、可点「取消」即刻停止
- [ ] 「全面校审」在 NullCscBackend（available()==false）下**禁用**并给 tooltip，绝不伪造模型结果
- [ ] 导出/写回：逻辑层已由自动化 `unit.export`（§3）覆盖（JSON/HTML 报告 + 副本写回 + 宏拒绝）；
      GUI 内像素级导出流待有显示环境时补记

**说明**：定位正确性已由自动化 `reviewSimpleDocx`（`sliceCp==issue.original`）与工作线程完成/取消
（`longDocCompletes`/`cancellationHonored`）在逻辑层证明；像素级点击流待有显示环境时补记。

## 5. 冒烟 / 端到端 CLI

- CLI `check simple.docx --mode rules --format json` → 合法 JSON；`STRUCT.OFFICIAL` 1 条 warning
  （通知缺文号/落款/成文日期，真实结构性提示，非无错句误报）。干净样本
  （`mixed_unicode`/`table_nested`/`header_footer`/`image_links`/`tracked_changes`）均 0 issues。
- CLI 构造样本（重复标点 + 非法日期）→ 正确检出并码点定位（见 IMPLEMENTATION_STATUS Build & Tests）。
- CLI 导出（T6）：`check ... --format json|html --output <path>` → report-schema-v1（源 sha256/未检结构/逐条 apply_supported）；
  `apply copy_target.docx --output out.docx` 仅产新副本 `研究，决定部署。`（原文件不变）；macro.docx 拒绝写回。
- **规则→apply 端到端（T7，真实 CLI 实测）**：
  - `check copy_target.docx --mode rules --format json --output r.json` →
    `rules_pack_version="1.1.0"`，`PUNCT.DUPLICATE` issue `apply_supported=true`（id `PUNCT.DUPLICATE#p1#2`）。
  - `apply copy_target.docx --output out.docx`（不带 `--id`，接受全部可回写）→
    已回写 1、跳过 0、**源未变=是**（源 SHA256 前后一致）；输出块 `w:t="研究，决定部署。"`。
  - `apply copy_target.docx --output out.docx --id PUNCT.DUPLICATE#p1#2`（按 id 精确回写）→ 结果同上。
  - **CLI 选项校验**：`-o` 无短形式，`check ... -o` 与 `apply ... -o` 均报 `Unknown option 'o'`；
    正确写法为 `--output <path>`（README 已同步更正）。
- 离屏 GUI 启动：exit=124（被 timeout 12s 杀掉 = 事件循环正常运行），无崩溃。

## 5.5 打包与离线校验（T10/P6，x86_64 本机实测）

- 构建：`scripts/build_native.sh --release --with-gui --without-onnx`（conda 激活时自动注入
  `-DCMAKE_PREFIX_PATH=$CONDA_PREFIX`）→ `scripts/package_native.sh`（`cpack -G "TGZ;DEB"`）。
- 真实产物（2026-11-08）：
  | 产物 | 大小 | SHA256（见 dist/SHA256SUMS） |
  |------|------|------|
  | `dist/proofreader_0.1.0_x86_64_portable.tar.gz` | 635,262 B | `7f544306…716490` |
  | `dist/proofreader_0.1.0_amd64.deb` | 636,270 B | `57a0bff4…3716490` |
- 体积门禁：两包均 **< 150 MB**（实际 ≈621 KB）。
- `file` 校验：便携包内 CLI = `ELF 64-bit LSB pie executable, x86-64, dynamically linked,
  interpreter /lib64/ld-linux-x86-64.so.2`；deb = `Debian binary package (format 2.0), data compression gz`。
- `ldd` 校验：全部依赖解析成功，**无 `not found`**（Qt5Core/Xml、libzip、hunspell、icu、zstd、bz2、
  glib/gthread、pcre2、crypto、iconv、stdc++、libc）。
- `dpkg-deb --info`：`Architecture: amd64`、`Depends: libc6,libqt5core5,libqt5xml5,libzip5,
  libhunspell-1.7-0, libqt5widgets5`、`Installed-Size: 1629`（KB）。
- 包内容（`tar -tzf` / `dpkg-deb --contents`）：`bin/{proofreader-cli,proofreader-gui,
  proofreader-launch.sh,proofreader-scan-deps.sh}` + `share/proofreader/{LICENSES.md,PACKAGING.md,
  dictionaries/terminology.json,rules/builtin_rules.json}`。
- **离线校验 `scripts/verify_offline.sh`：PASS=6 FAIL=0，RESULT: OK**（file 架构 / ldd 无 not found /
  `--version` 可运行 / 内置规则包+专名词典存在 / **apply 仅产新副本、源 SHA256 不变**）。
- `scripts/bench.sh`（驱动 `check`，`--generate 3000` 合成 docx，3 次取最优）：wall≈0.090s、
  峰值 RSS≈21MB、issues=0（x86_64）。
- **ARM64 产物 BLOCKED**：无 aarch64/飞腾 D2000/麒麟真机，不交叉伪造，无 arm64 deb/tar.gz 产物。

## 6. 最终验收（T11/P7，x86_64 本机实测）

> 验收口径：能做的做、做不了标 BLOCKED，绝不伪造。所有数值为 x86_64（Ubuntu 24.04.5 /
> glibc 2.39 / g++ 13.4.0 / Qt 5.15.15 / conda `proofreader`）实测；ARM64 D2000 数值一律留空 +
> BLOCKED。规则包版本 `builtin 1.1.0`，软件版本 `0.1.0`。

### 6.1 P7.1 质量测试矩阵（10 维）

| # | 维度 | 结论 | 证据 |
|---|------|------|------|
| 1 | 规则正确性 | **PASS** | `unit.rules` 40 用例（真实规则包 v1.1.0，12 规则）+ 干净样本 0 误报；实测 CLI 命中 `SPELL.ENGLISH`（recieve→receive）、`PUNCT.*`、`FORMAT.SPACE_WIDTH`、`STRUCT.OFFICIAL`（见 §1、§5）。 |
| 2 | 字符定位 | **PASS** | `unit.document`（UTF-16BE/LE/UTF-8 代理对 + 跨 Run `SourceMap` 的 `cpOffset`/`wtIndex`）、`unit.consistency`；实测 `anchor.start_cp/end_cp`（`recieve` 跨度 5–12 = 7 码点，精确）。见 §1、§5。 |
| 3 | 校审质量（P/R/F1） | **BLOCKED** | 无真实人工标注的 gold 数据集；仅设**目标（非保证值）**，不产出/不伪造 P·R·F1 数值。 |
| 4 | 无错句误报 | **PASS** | 干净样本 `mixed_unicode`/`table_nested`/`header_footer`/`image_links`/`tracked_changes` 均 0 issues；3000 字合成文档 `issues=0`。见 §5、§5.5、§6.2。 |
| 5 | 模型性能（FP32·INT8） | **BLOCKED** | 无官方权重且 `-DPROOF_WITH_ONNX=OFF`；`OnnxCscBackend::available()==false`、`suggest()` 空。见 §7、`BENCHMARK.md` §3。 |
| 6 | 文档保真 | **PASS** | apply 仅产新副本，源 SHA256 前后一致（`verify_offline.sh` 检查 5 PASS；T6/T7 未改成员哈希）。见 §5、§5.5。 |
| 7 | 软件健壮性 | **PASS** | `broken_archive.docx` → 干净报错 `exit=1`（无崩溃）；`zip_slip.docx` → “检测到 ZIP 路径穿越成员，已拒绝”；压缩炸弹限额（T1）；`macro`/`tracked_changes`/`table_nested` 安全解析。 |
| 8 | UI 性能 | **PASS（x86_64 离屏）** | 离屏冒烟 `exit=124`（被 timeout 12s 杀掉 = 事件循环正常、无崩溃）；工作线程 1 万字 ≈1.46s、可取消。见 §4、§5。 |
| 9 | 全离线 | **PASS** | `scripts/verify_offline.sh` **PASS=6 FAIL=0**（file 架构 / ldd 无 `not found` / `--version` / 规则包+专名词典 / apply 副本源不变）；全程无联网。见 §5.5。 |
| 10 | 跨平台 | **BLOCKED（ARM）** | x86_64 全功能等价（`ctest` 8/8 + 保守编译，见 §6.3 项 2）；**ARM64/D2000 实测 BLOCKED**（无设备，不交叉伪造）。 |

**矩阵小结**：10 维中 7 维 PASS（x86_64 实测），3 维 BLOCKED（校审质量 P/R/F1 无标注集、模型
性能无权重/无 ORT、跨平台无 D2000 设备）——BLOCKED 均不填数、不伪造。

### 6.2 P7.2 目标 vs 实测（x86_64）

| 目标 | 阈值 | 实测（x86_64） | 结论 |
|------|------|----------------|------|
| 3000 字规则校审 | ≤3 s | 总 ≈0.08–0.11 s（解析 ≈5 ms + 规则 ≈100 ms） | ✅ 满足 |
| 3000 字 CSC 模型 | ≤30 s | —（无权重/无 ORT） | BLOCKED |
| 规则版常驻内存 | <300 MB | 峰值 RSS ≈21 MB | ✅ 满足 |
| 模型激活峰值内存 | <1.5 GB | —（无权重/无 ORT） | BLOCKED |
| 无模型安装包体积 | <150 MB | 635,262 B（tar.gz）/ 636,270 B（deb）≈621 KB | ✅ 满足 |
| 模型 Precision | ≥90% | —（无权重/无标注） | BLOCKED |
| 强制：无联网 | 必须 | `verify_offline.sh` PASS、全程无网络 | ✅ |
| 强制：原文不覆盖 | 必须 | apply 仅产新副本，源 SHA256 不变 | ✅ |
| 强制：风险替换需确认 | 必须 | apply 需显式 `--id` 或 `safe_to_offer_apply`，无确认不回写 | ✅ |
| 强制：损坏文档不丢文件 | 必须 | `broken_archive` 干净报错、不回写、源不变 | ✅ |

> 3 项性能/精度目标（CSC 时延、模型内存峰值、模型 Precision）因无权重且 `-DPROOF_WITH_ONNX=OFF`
> 而 BLOCKED，留空待 P5/P6 有依赖与权重后补；其余目标 x86_64 全部满足。

### 6.3 P7.4 终验清单（9 项逐条核对）

| # | 清单项 | 核对结果 | 证据 |
|---|--------|----------|------|
| 1 | D2000/麒麟 ARM64 离线安装/使用/卸载 | **BLOCKED** | 无 aarch64/D2000/麒麟真机，不交叉伪造。 |
| 2 | x86_64 全功能等价 + 无架构指令错误 | **PASS（x86_64）**；ARM 半项 BLOCKED | `ctest` **8/8（100%）** 全功能等价；保守编译：CMake 无 `-march=native`/`AVX2`/`FMA`/`SSE4`/`DotProd`/`I8MM`（grep 仅命中禁止声明注释）。 |
| 3 | 规则校审 + 英文 typo + 文档级一致性，均不依赖模型 | **PASS** | 实测 CLI `has_model=false`：`SPELL.ENGLISH` recieve→receive（跨度 5–12）、`STRUCT.OFFICIAL`（文种/文号）、`NAME.CONSISTENCY`/`NUMERIC.UNIT_CONSISTENCY`/`ATTACH.REFERENCE` 检测器就位（`unit.rules` 40 用例）。 |
| 4 | 中文纠错模型 正常加载/卸载/失败回退；模型效果与性能实测报告 | **回退 PASS；效果/性能实测 BLOCKED** | `NullCscBackend` 回退（`available()==false` → `suggest()` 空，不伪造）；`OnnxCscBackend` 骨架 + `makeCscBackend` 工厂（T8）。模型**效果/性能实测报告 BLOCKED**（无权重、无 ORT）。 |
| 5 | 原文 SHA256 始终不变，确认修改只输出新 DOCX 副本 | **PASS** | `verify_offline.sh` 检查 5 **PASS**（apply 仅产新副本、源 SHA256 不变）；T6/T7 源未改。 |
| 6 | 跨 Run 错词可检出可定位，未实现安全回写的结构不做危险修改 | **PASS** | `crossRunTypoSourceMap`（“己/经”跨 2 个 `w:t`，`cpOffset`/`wtIndex` 定位）；`crossRunNotApplyable`（即使 `safeToOfferApply=true` 也 `isApplySupported=false`、JSON `apply_supported=false`）。 |
| 7 | 规则依据/版本/文种范围/生效期可追溯，未核实规则不冒充国标条款 | **PASS** | `resources/rules/builtin_rules.json` v1.1.0（12 规则，`rule_id`/`version`/`category`/`document_types`/`scope`/`detector`/`source_type`/`evidence`）；报告逐条 `source_id`/`source_version`/`evidence`；`STRUCT.OFFICIAL` 证据明确标注“GB/T 9704-2012 **方向，具体条款未核验，仅提示、不自动修改**”。 |
| 8 | 畸形 DOCX、加密/签名、复杂修订文档安全处理 | **PASS** | `broken_archive` `exit=1` 干净报错（无崩溃）；`zip_slip` 路径穿越拒绝；压缩炸弹限额（T1）；`tracked_changes`/`macro`/`table_nested` 安全解析。加密/签名文件在 ZIP 层按不可读归档干净报错（不崩溃、不丢文件、不静默改写）。 |
| 9 | 离线安装包 + 校验文件、许可清单、测试报告、已知限制齐全 | **PASS** | `dist/SHA256SUMS`（2 包）、`LICENSES.md`、`docs/TEST_REPORT.md`（本文件）、`docs/KNOWN_LIMITATIONS.md`、`docs/PACKAGING.md`、`docs/BENCHMARK.md` 齐套。 |

**清单小结**：9 项中 7 项 PASS（x86_64 实测）、1 项（#4）“回退 PASS + 模型实测 BLOCKED”、1 项
（#1）BLOCKED（无 D2000/麒麟真机）。无一项伪造。

### 6.4 发布产物

- 安装包：`dist/proofreader_0.1.0_x86_64_portable.tar.gz`（635,262 B）、
  `dist/proofreader_0.1.0_amd64.deb`（636,270 B）。
- 校验文件：`dist/SHA256SUMS`（含两包 SHA256，与本文件 §5.5 一致）。
- 性能实测：`docs/BENCHMARK.md`（x86_64 实数；ARM/CSC 留空 + BLOCKED）。
- 许可：`LICENSES.md`；已知限制：`docs/KNOWN_LIMITATIONS.md`。
- **ARM64 产物 BLOCKED**：无 arm64 deb/tar.gz，不交叉伪造。

## 7. BLOCKED（不伪造数值）

- **ARM64 D2000 实测**：BLOCKED（无 aarch64/D2000 设备）。本文件所有性能数值均为 x86_64 实测，
  ARM 数值留空，待 P6/P7 有设备后补。
- **CSC 模型权重**：BLOCKED（无官方权重）。`OnnxCscBackend` 骨架 + `makeCscBackend` 工厂已就位
  （T8）；`-DPROOF_WITH_ONNX=OFF` 下 `available()==false`、`suggest()` 空，全面校审走 NullCscBackend，
  不产任何模型结果、不伪造。评估脚手架见 `tools/model_export/` 与 `docs/MODEL_EVALUATION.md`。
- **ONNX Runtime 集成**：BLOCKED（本构建 `-DPROOF_WITH_ONNX=OFF`）。P5 已交付不依赖 ORT 的纯
  逻辑（句子分窗 + 增量缓存键，见 §3.6，15 真实用例全 PASS）；`OnnxCscBackend` 推理本体（ORT
  执行/线程调优/FP32·INT8 指标）仍待 P5/P6 有依赖后实现，此处不伪造任何模型输出或时延/精度数值。
- **麒麟 glibc 兼容**：BLOCKED（无麒麟系统），按最低 glibc 2.17 保守参数预留。
