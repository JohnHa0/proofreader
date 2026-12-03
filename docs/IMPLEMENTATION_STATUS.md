# 0.8.0 当前状态

已完成真实 ONNX CPU 模型接入、两种小模型的训练和适配、专名保护、配置后台加载、打包与 C++ 推理评测。权重为实验性增强，公共测试结果和适用边界见 [UPGRADE_0.8.0.md](UPGRADE_0.8.0.md)。早期记录中的“模型权重/ORT 未验收”仅代表历史状态；ARM 真机仍待验证。

---

# Implementation Status

- Stage: P0–P7（规则版 MVP + 模型接口/脚手架 + 推理纯函数 + 打包 + 最终验收）— 规则版基线，持续升级
- Platform: x86_64 / Ubuntu 24.04.5 LTS, glibc 2.39 (actual output, see docs/system-profile-x86_64.txt)
- Commit: 0.7.0 全流程优化；实现 d00c469，质量/完善 561d68c，最终发布见 git log；详见 UPGRADE_0.7.0.md
- Date: 2026-12-01
- State: PASS（x86_64 规则版 MVP 交付完成；ARM64 D2000/麒麟、CSC 权重、ONNX Runtime 诚实 BLOCKED）

## Completed
### T0 / P0
- [x] P0.1 环境探测脚本 scripts/probe_system.sh 已执行，产出 docs/system-profile-x86_64.txt
- [x] P0.2 CMake 工程骨架（C++17、保守编译参数，无 -march=native/AVX2/DotProd/I8MM）
- [x] P0.3 核心 API 头文件 include/proofreader/api/types.h（Span/SourceAnchor/TextBlock/Issue/接口）
- [x] P0.4 码点工具 unicode.{h,cpp}（countCodePoints/codePointAt/sliceCp/isCodePointBoundary）
- [x] P0.5 配置 AppConfig（限额默认值 50MB/200MB/5000/20）
- [x] P0.6 proofreader-cli：--version、doctor；inspect/check/bench 占位（T1+ 实现）
- [x] P0.7 proofreader-gui：QMainWindow 骨架（完整 UI 在 T5）
- [x] P0.8 NullCscBackend（模型后端占位，available()=false）
- [x] P0.9 CTest 单测 unit.basic（7 项断言全过）
- [x] P0.10 Hunspell 链接成功（conda-forge hunspell 1.7.6），doctor 报告 built-in
- [x] .gitignore / CMakePresets.json / config/app.default.json / README.md

### T1 / P1
- [x] P1.1 DOCX 读取器 src/document/docxReader.cpp：libzip 只读打开（zip_open/ZIP_RDONLY），
      50MB 输入 / 200MB 解压 / 5000 成员 / 20:1 压缩比限额；ZIP 路径穿越成员拒绝（ZipPathTraversal）；
      QXmlStreamReader 拉模式解析（DOCTYPE → XXE 防护警告，无外部实体）；
      主文档 + 样式 + 页眉/页脚（经 rels 解析，外部 rel 不加载）+ 脚注（readOnly）。
- [x] P1.2 TXT 读取器 src/document/txtReader.cpp：UTF-8/UTF-16LE/BE（BOM 优先），
      无 BOM 且首字节 0x00 → BadTextEncoding（不强行乱码导入）；严格 UTF-8 校验；段落切分。
- [x] P1.3 结构化错误码 ReaderError（FileNotFound/TooLargeInput/TooLargeUnzipped/TooManyMembers/
      CompressionBomb/BadArchive/BadXml/ZipPathTraversal/UnrecognizedDocx/BadTextEncoding/
      UnsupportedType/Internal），无崩溃（broken_archive 截断 ZIP 实测不崩溃）。
- [x] P1.4 码点 SourceMap：逐码点 WtPosition{part, wtIndex, cpOffset}，UTF-16 代理对感知；
      跨 run 错词落点可定位；块 id 优先 w14:paraId。
- [x] P1.5 只读语义：修订插入/删除（含 w:delText 不丢内容）、超链接、图形、表格合并/嵌套、
      域 → readOnly / unsupportedForPatch / 备注；页眉页脚脚注 readOnly。
- [x] P1.6 fixtures：tests/fixtures/generate_fixtures.py 生成 simple/cross_run_typo/table_nested/
      mixed_unicode/header_footer/image_links/tracked_changes/broken_archive .docx +
      utf8/utf16le/utf16be .txt；tests/security/zip_slip.docx 安全夹具。
- [x] P1.7 proofreader-cli inspect：文本与 --json 两种输出（文件/类型/警告/块 id/role/cp/只读/备注/预览）。
- [x] P1.8 单测 unit.document 16 槽位全部通过（含安全用例：broken archive、zip-slip、
      inspect 不改动原文件 sha256）。

### T2 / P2（本次）
- [x] P2.1 规则元数据与加载器 src/rules/ruleMetadata.h + ruleLoader.cpp：
      RulePack/RuleSpec JSON 加载，逐条校验（rule_id/detector/category/severity/scope/
      enabled），非法条目跳过并记 warning，不中断整体加载（容错 + 警告）。
- [x] P2.2 规则引擎 src/rules/ruleEngine.{h,cpp}：检测器注册/按启用规则分发（每块一次调用，
      引擎统一盖章 anchor.blockId）、scope（doc_type/part）过滤、
      去重键 part+blockId+sourceId+span+original、稳定排序（实际块序, startCp, sourceId）。
- [x] P2.3 检测器 R01–R06（src/rules/r01*.cpp–r06*.cpp，统一接口 IRuleChecker）：
      R01 PUNCT.DUPLICATE 重复标点；R02 PUNCT.PAIRED 括号/引号配对与嵌套；
      R03 WORD.REPEATED 相邻重复字词（码点安全）；R04 FORMAT.SPACE_WIDTH 全/半角空格混排；
      R05 DATE.EXPRESSION 日期有效性（含闰年）与同一日期跨写法提示（全文档范围，
      不同年度不硬判错，引用语不豁免）；R06 HEAD.NUMBERING 标题序号连续性/重复（
      多级“一、（一）1.”，文档级状态按块 id 推进，只报当前块）。
- [x] P2.4 内置规则包 resources/rules/builtin_rules.json（6 条规则 + 元数据），
      CLI 按 --rules / 可执行文件相对 / 安装路径顺序解析。
- [x] P2.5 proofreader-cli check <file> [--mode rules] [--format json] [--output] [--rules]：
      完全离线规则校审，JSON 输出（file/kind/mode/rules/warnings/issues/issue_count，
      issue 含 id/category/severity/part/block_id/start_cp/end_cp/original/suggestion/
      explanation/source/evidence/safe_to_offer_apply）。
- [x] P2.6 单测 unit.rules 28 槽位全部通过（加载器容错/去重排序/scope 过滤/
      R01–R06 正例与硬负例，含代理对码点定位、跨写法日期、序号回退重复）。

### T3 / P2（本次）
- [x] P2.7 专名词典 src/rules/termDictionary.{h,cpp}：JSON 词典加载（容错 + warnings）、
      码点级 Aho-Corasick 多模式匹配（半开区间 [startCp,endCp)）、
      同词条被更长匹配覆盖的短匹配抑制（“人民银行”⊂“中国人民银行”不重复提示）；
      内置词典 resources/dictionaries/terminology.json（org.samr/org.pbc/org.nea，v1.0.0）
      在 configure 期生成 builtinTerminologyJson.inc 内嵌，另随 CLI 目录分发可覆盖。
- [x] P2.8 Hunspell 引擎 src/rules/hunspellEngine.{h,cpp}：PROOF_WITH_HUNSPELL 开关，
      缺库/缺词典时优雅降级（isKnown=true，不崩溃）并给出不可用原因。
- [x] P2.9 检测器 R09 TERM.PROPER_NAME（r09Terminology.cpp）：历史名称/简称 → 建议现规范名称，
      现行规范名与保护词不提示；说明含规范使用期与“词典关联提示，非违规判定”。
- [x] P2.10 检测器 R10 SPELL.ENGLISH（r10EnglishTypo.cpp）：纯英文词 Hunspell 候选建议，
      UTF-16 码元偏移→码点映射；URL/路径 token/相邻数字/全大写/白名单/--user-dict 保护；
      只产候选建议（suggestion=首选候选），不整段改写，safe_to_offer_apply=false。
- [x] P2.11 内置规则包扩至 8 条（新增 TERM.PROPER_NAME / SPELL.ENGLISH）。
- [x] P2.12 CLI：check 支持 --format html / --terminology / --dict-dir / --user-dict；
      Hunspell 词典解析 --dict-dir > $PROOF_HUNSPELL_DIR > 可执行目录 > /usr/share/hunspell
      （显式 --dict-dir 无效不静默回退）；缺词典 → warnings 报“R10 … 缺功能”，不崩溃。
- [x] P2.13 HTML 报告 src/export/reportHtml.{h,cpp}：全文本转义（<>&"'）、无 <script>、
      无外部资源、离线可打开；单测 htmlReportEscapesAll 断言注入片段全部被转义。
- [x] P2.14 单测 unit.rules 扩至 40 槽位全部通过（词典加载/区间/抑制、R09 正负例、
      R10 typo 检出 + 5 类保护、缺词典优雅降级、HTML 转义正负断言）。
      en_US 词典实际取自 /usr/share/hunspell（conda 环境 share/hunspell 为空目录，
      CMake/CLI 自动回退），R10 用例真实执行（0 skipped）。

### T4 / P2.4（本次）
- [x] P2.15 一致性基础 `src/consistency/consistency.{h,cpp}`：UTF-16→码点偏移映射
      `buildUtf16ToCpMap`（正确处理代理对），实体/机构名抽取 `extractOrgMentions`
      （PCRE leftmost-longest）、日期抽取 `extractDateMentions`（全日期优先，含日时
      抑制年-月）。
- [x] R07 附件引用 `r07Attachment.cpp`：修复 `cnNumToInt` 根因——CJK char 字面量被
      g++ 折叠为错误多字符常量（`QChar('二')`=0xBA8C），改用显式 `QChar(0xXXXX)`
      码点构造键；支持"十/十X/X十/X十X"。
- [x] R08 公文结构 `r08Structure.cpp`：主送机关判定改为手动码点检查
      `isMainRecipientLine()`（Qt5.15 PCRE 不支持 `\u` 转义，原正则无效致误报）；
      缺失要素合并为单条 issue（避免 IssueAggregator 按 sourceId+span+original 去重
      折叠）；文号正则保留，docType 限定 {通知,请示,报告,函}。
- [x] R11 数值单位一致 `r11NumericUnit.cpp`：单位量纲归一化（如 万/万元 归一到万元）
      后比较，全部用例通过。
- [x] R12 名称一致 `r12NameConsistency.cpp`：前缀名判定（shorter.size()>=4 且 longer
      以 shorter 开头），blockId 守卫 + 首次出现位置比较，报告后出现块中的提及。
- [x] 内置规则扩至 12 条：`builtin_rules.json` 新增 ATTACH.REFERENCE、STRUCT.OFFICIAL、
      NUMERIC.UNIT_CONSISTENCY、NAME.CONSISTENCY；`detectors.cpp` 注册 R07/R08/R11/R12。
- [x] P2.16 单测 unit.consistency 20 槽位全部通过（0 skipped），含代理对 UTF-16 映射
      （改用显式 QChar 代理对构造，QChar(0x1D11E) 会截断为单个错误码元）。

### T5 / P3
- [x] P3.1 ReviewService `src/service/reviewService.{h,cpp}`：QThread 工作线程承载读取+规则校审，
      主线程只收信号。`startReview(path, full)` 建线程、move worker、跨线程 queued 信号
      （reviewFinished(ReviewResult)/reviewFailed(QString)/reviewCancelled）；
      终态信号 → `thread_->quit()`，`QThread::finished` → 删除 worker/thread 并复位 running_。
      `cancel()` 置原子 `cancelFlag_`；worker 在起始/引擎准备后/校审中经 `CheckObserver` 检查，
      尽快返回（结果不完整）。`qRegisterMetaType<ReviewResult>` 支持跨线程按值传递。
- [x] P3.1b 规则引擎可观察化 `src/rules/ruleEngine.{h,cpp}`：`check(...)` 增可选
      `CheckObserver{onProgress, shouldCancel}`，每 (规则,块) 上报进度并响应取消
      （空 observer 保持既有行为不变，T2 调用零改动）。
- [x] P3.2 五区工作区 GUI `src/gui/mainWindow.{h,cpp}` + `src/gui/main.cpp`：
      左=文档树/来源、中=原文(高亮)、右上=问题列表、右下=详情(建议/说明/来源/证据)、
      底=状态栏(模式/进度/耗时)。快速校审(规则)默认启用；全面校审走 NullCscBackend
      （available()==false → 诚实禁用+tooltip，绝不伪造模型结果）。
      操作：筛选/排序、点击定位并高亮 `[startCp,endCp)`、接受/忽略/加入用户词典、
      取消。写回/导出为占位（T6）。
- [x] P3.3 用户词典：加入去重（同词幂等）、空词拒绝；写入仅用户目录临时路径（测试用），
      从不写系统文件。
- [x] P3.4 单测 `tests/unit/test_service.cpp` 6 函数全过（0 skipped）：
      reviewSimpleDocx（simple.docx blocks=3 issues=1，校验 span 合法 + 正确定位
      `sliceCp(block,startCp,endCp)==issue.original`）；longDocCompletes（≥1万字文档，
      工作线程完成不冻结主线程，elapsed≈1.5s）；cancellationHonored（立即 cancel →
      reviewCancelled，isRunning()=false）；userDictAddAndDedup（去重/空词拒绝）。
- [x] P3.5 GUI 离屏冒烟：`QT_QPA_PLATFORM=offscreen` 启动 proofreader-gui，事件循环运行至
      超时（无崩溃、无异常，仅 offscreen 插件良性提示）。
- Note（QSignalSpy 经验）：`QSignalSpy::wait(timeout)` 仅对“等待窗口内新发生”的发射返回 true；
      跨线程按值信号常在首个 wait 前已入队 → wait 恒 false 致测试卡到 QtTest 300s 上限。
      正确做法：轮询 `spy.count()>0`，并用有界 `QTest::qWait(50)` 驱动主线程事件循环投递信号，
      外层用 `QElapsedTimer` 限时。另：`QElapsedTimer::elapsed()` 非 const，timer 不可声明 const。

### T6 / P3（本次）
- [x] P4.1 报告公共层 `src/export/exportCommon.{h,cpp}`：`ReportMeta`（工具版本/构建哈希/
      模式/时间/源 sha256/未检结构清单）；`isApplySupported(issue, snap)` 写回判定
      （`safeToOfferApply`（=规则 `autofix_safe`）+ 有 `suggestion` + 块非只读/非保护区 +
      跨度落在单一连续 `w:t`，四项全过才允许写回，其余一律只读建议；**不按 category 过滤**）；
      `sha256Hex`/`fileSha256Hex`（纯 C++ 实现，无第三方依赖）；
      `collectUncheckedStructures`（表格/页眉页脚/批注/修订/图片/脚注脚注等未检结构）。
- [x] P4.2 问题清单 JSON `src/export/reportJson.{h,cpp}`：`renderJsonReport` 产出
      `report-schema-v1`（meta + issues[]，每条含 code/category/severity/position
      [startCp,endCp)/original/suggestion/explanation/source/evidence/apply_supported）。
- [x] P4.3 增强 HTML 报告 `src/export/reportHtml.{h,cpp}`：新增重载
      `renderHtmlReport(meta, snap, issues)`——报告头（源 sha256/版本/模式/未检结构）
      + 逐条 issue（含 `apply_supported` 标记）；转义完整、无 `<script>`、无外部资源、
      不内嵌敏感原文。保留旧签名以兼容既有调用。
- [x] P4.4 副本写回事务 `src/export/docxCopyWriter.{h,cpp}` `writeCopy(...)`：
      **绝不修改原文件**，只产新副本。11 步事务：
      (1) 拒绝已存在 outPath（`access`）；(2) libzip RDONLY 读成员（50MB 文件/200MB 总/
          5000 成员/20:1 压缩比限制 + 路径穿越拒绝）；(3) 记录 sourceSha256Before；
      (4) 拒绝 EncryptedPackage / vbaProject.bin(宏) / signature·xmldsig(数字签名) /
          缺 word/document.xml；(5) partHashesBefore；(6) 逐条被接受决策：
          `isApplySupported` → `map->at(startCp)` → `locateTarget` 重定位 w:t，
          任一校验不过即保守跳过（delText/自闭合/`>` 边界不符/`xmlUnescape(raw)!=decoded`/
          `decoded[ba,bb)!=original` 不一致）；通过才 `base[0,contentStart)+xmlEscape(new)+base[contentEnd..]`
          拼接；(7) 组装 outMembers，未改部分**逐字节保留**；(8) 写临时 ZIP
          `outPath+".proofreader.tmp"`（`ZIP_CREATE|ZIP_EXCL`）；(9) 重开临时件，重哈希验证
          未改部分逐字节一致；(10) 原子 `rename(tmp, outPath)`；(11) 置 ok、记
          sourceSha256After/partHashesAfter。`locateTarget` 用 `characterOffset()`→
          UTF-16 单元→字节映射、原始字节 `/` 判自闭合、首个 `</` 定内容端，镜像 reader
          的 `wtCounter`（仅统计 w:p 内 w:t/delText）。
      **关键经验**：libzip 1.6 的 `zip_file_add` 成功返回**文件索引（0 基，第 2 个成员=1…）**、
      失败返回 -1，判失败必须 `== -1`（用 `!= 0` 会把成功误判为失败，随后 `zip_close`
      在损坏归档上触发 `zip_source_stat` SEGV）；而 `zip_stat_index/zip_fread/zip_close`
      是 0 成功/-1 失败，仍用 `!= 0`。
- [x] P4.5 CLI 接线 `src/cli/main.cpp`：`check` 支持 `--format json|html` 报告产出（含
      源 sha256/未检结构/apply_supported）；`apply` 子命令走副本写回（仅产新副本，原文件不动）。
- [x] P4.6 单测 `tests/unit/test_export.cpp` 6 槽位全过（0 skipped）：
      sha256Stable（同输入同哈希/不同输入不同哈希）；jsonReportSchema（schema 字段齐备、
      position/original/suggestion/apply_supported 正确）；crossRunNotApplyable（跨 run 命中
      `apply_supported=false`，绝不写回）；copyWritebackSingleWt（单 w:t `研究，，决定部署。`
      span[2,4)`，，`→`，` → 输出 `研究，决定部署。`，原文件字节不变、未改部分哈希一致）；
      unmodifiedPartsIdentical（未改成员逐字节一致）；copyRejectMacro（macro.docx 含
      vbaProject.bin → 拒绝写回）。
- [x] 测试夹具 `tests/fixtures/generate_fixtures.py`：新增 `copy_target.docx`（单 w:t，
      块 id `p1`，9 码点）与 `macro.docx`（含 vbaProject.bin）。

### T7 / P0–P3 规则版 MVP 验收（本次）
- [x] 规则包版本与回写白名单落地：`resources/rules/builtin_rules.json` `package_version`
      `1.0.0`→`1.1.0`；将 `PUNCT.DUPLICATE` 标记 `autofix_safe=true`（12 条规则中**唯一**
      可回写项，对应 implement.md P3.3 示例 `，，`→`，`）。此前 12 条全部 `autofix_safe=false`，
      导致规则产出的 issue 从不会 `apply_supported=true`，`apply` 流程对真实规则包不可用；
      本项修复使 `check → report(apply_supported=true) → apply` 在真实内置规则包下端到端可运行。
- [x] 端到端单测 `tests/unit/test_export.cpp` 新增 `ruleToApplyE2E()`：载入真实
      `builtin_rules.json`（断言 `package_version==1.1.0`、`PUNCT.DUPLICATE` 为唯一
      `autofix_safe=true`）→ `makeBuiltInDetectors()+loadRules` 检出 `，，` issue 且
      `safeToOfferApply=true`、`isApplySupported=true` → `renderJsonReport` 中
      `apply_supported=true` → `DocxCopyWriter::writeCopy` 产 `研究，决定部署。` 副本、
      `applied==1/skipped==0`、源 SHA256 前后一致。unit.export 6→**7** 槽位（含 init/cleanup 共 9 PASS）。
- [x] 既有单测 `tests/unit/test_rules.cpp` 断言对齐：`rulePackLoadsBuiltIn`（改为断言
      **仅** `PUNCT.DUPLICATE` `autofix_safe=true`、`safeCount==1`）与
      `engineStampsRuleMetadata`（`PUNCT.DUPLICATE` issue `safeToOfferApply=true`）。
- [x] 文档定稿：`docs/ARCHITECTURE.md`、`docs/KNOWN_LIMITATIONS.md`（含"同一 w:t 多处修复
      保守跳过""跨 run 命中不可回写"等红线说明）、`README.md` 定稿；`README` CLI 示例
      `-o`→`--output`（`-o` 无短形式，实测 `check/apply` 均报 `Unknown option 'o'`）。
- [x] 全量回归：`ctest` **100% tests passed out of 6**（0 skipped）。CLI 真实端到端：
      `check copy_target.docx --mode rules --format json --output r.json`
      （`rules_pack_version=1.1.0`，`PUNCT.DUPLICATE` `apply_supported=true`，id
      `PUNCT.DUPLICATE#p1#2`）；`apply copy_target.docx --output out.docx`（接受全部可回写）
      与 `--id PUNCT.DUPLICATE#p1#2`（按 id 精确回写）均 → 已回写 1 / 跳过 0 / **源未变=是**，
      输出块 `w:t="研究，决定部署。"`。

### T8 / P4 模型接口与脚手架（本次）
- [x] 抽象与工厂：`include/proofreader/api/types.h` 既有 `ICscBackend`（`backendName/
      available/unavailableReason/suggest`）作为唯一模型接口；新增 `src/inference/cscBackend.h`
      工厂 `makeCscBackend(modelPackDir)`：空目录→`NullCscBackend`（无模型、不造虚假结果），
      非空→`OnnxCscBackend`（自校验 + 失败自动回退）。`src/service/reviewService.cpp`
      `fullMode_` 分支改走工厂（`PROOF_MODEL_PACK_DIR`），后端不可用仅追加**诚实告警**，
      绝不伪造错字；`src/cli/main.cpp` `doctor` 据实报告后端名与不可用原因。
- [x] 清单校验 `src/inference/modelManifest.{h,cpp}`：`loadModelManifest` 解析 manifest.json
      并校验必填字段（id/version/runtime/format/opset>0/max_tokens>0/input_names/output_names/
      tokenizer_type/sha256）；`validateModelPack` 校验 runtime∈{onnx,onnxruntime}、format==onnx、
      模型文件存在性与 **SHA256**（`QCryptographicHash`，不依赖 export 层）、
      以及 **ONNX Runtime 是否已编译**（`PROOF_WITH_ONNX`）。`ManifestValidation` 汇总可读问题，
      `primaryReason()` 供"失败原因显示 + 自动回退"。
- [x] `OnnxCscBackend` 骨架 `src/inference/onnxBackend.{h,cpp}`：按目录读 manifest 并校验，
      `available()` 仅在全部通过时 true；`PROOF_WITH_ONNX=OFF`（当前构建）下即便清单/文件/
      哈希全部合法也 `available()==false` 并给出 "ONNX Runtime 未编译…" 原因；`suggest()`
      **恒为空**（绝不伪造）。真实 ORT Session 推理属 T9（BLOCKED）。
- [x] 脚手架 `tools/model_export/`：`requirements-dev.txt`（**不随发布分发**）、
      `dataset_license_checklist.md`（数据落地前逐项许可/PII 核对模板）、
      `annotation_schema.json`（原句/错误字符位置/修正字符/错误类别/是否应保护/证据 + doc_id）、
      `split_documents.py`（**文档级分组切分**，doc_id 分组、可复现、空/文档过少拒绝切分）。
      本地实测：40 文档切分可复现（同 seed `diff` 一致），空输入 exit 1 拒绝伪造。
- [x] 文档 `docs/MODEL_EVALUATION.md`：B0–B3 路线对比模板（B0=规则基线已发布；
      B1/B2/B3 精度/延迟/内存**全 BLOCKED 空白**）、§P4.4 门禁（Precision≥90%+CI、
      D2000 3000字≤30s、峰值 RSS<1.5GB、FP32/INT8 对照，均 BLOCKED）、§P5.1 模型包布局与校验说明、
      诚实声明（不伪造任何指标，模型只产候选、绝不整段改写）。
- [x] 全量回归：`ctest` **100% tests passed out of 7**（新增 `unit.model`，0 skipped）。
      CLI `doctor` 据实显示 `model_backend: null (不可用：未安装模型包…)`；
      `check <txt>` 正常（`run_mode=rules`、`has_model=false`）——模型缺失时 CLI 正常，
      无伪造模型输出。

### T9 / P5 推理纯函数（本次）
- [x] 句子分窗 `src/inference/sentenceWindow.{h,cpp}`（P5.2）：
      `splitNaturalSentences`（中文。！？；… / 英文 .!?\n 自然句切分，终止符计入句尾，跳过纯空白）
      + `windowSentences`（长句带重叠窗口，`maxTokens`/`overlap` 保守夹取，step 恒 >0 必收敛，
      窗口整体覆盖原句无缺口、末尾恰止于句尾）。每个窗口用**码点半开区间 [startCp,endCp)** 表示
      并携带 `text`，可直接映射回原文字符位置；无 tokenizer 时以码点数作 token 数的保守上界。
- [x] 增量缓存键 `src/inference/cacheKey.{h,cpp}`（P5.2）：对
      `(段落内容哈希, 模型版本, tokenizer 版本, 词典版本, 配置版本)` 生成稳定键——
      `cacheKeyCanonical`（\x1F 分隔、无歧义、空字段归一 "none"）→ `makeCacheKey`（SHA256 hex）
      + `cacheKeyReadable`（日志可读）+ `CacheKeyInputs::valid`（必填校验 + 禁 \x1F/NUL）。
- [x] 测试 `tests/unit/test_inference.cpp`（15 真实用例，`unit.inference`）：自然句切分正/负例、
      带重叠/无重叠窗口覆盖与映射回原文、overlap/maxTokens 夹取收敛、缓存键确定性/字段敏感性/
      规范化含字段/必填校验/可选归一。
- [x] 诚实标注 **BLOCKED**：ONNX Runtime 推理本体（`-DPROOF_WITH_ONNX=OFF`）、CPU 线程调优
      （intra_op 1/2/4/6/8）、FP32/INT8·长短句实测指标、ARM·x86 相同模型等价性——均无 ORT/无权重/
      无 ARM 设备，不伪造任何推理结果或指标；`OnnxCscBackend` 仍为骨架（`available()==false`）。

### T10 / P6 打包（本次）
- [x] `scripts/build_native.sh`：参数解析（--release/--build-dir/--with-gui/--without-onnx/
      --without-hunspell/--no-tests/--jobs）；conda 激活时自动注入 `-DCMAKE_PREFIX_PATH=$CONDA_PREFIX`
      便于定位 Qt5/libzip；失败诊断提示（见 docs/PACKAGING.md）。
- [x] `scripts/package_native.sh`：从 CMakeLists 读取 VERSION → `build_native.sh` 构建 →
      `cpack -G "TGZ;DEB"` 产出便携包 + deb → 生成 `dist/SHA256SUMS`（对实际产物文件）→ 打印体积门禁。
- [x] `scripts/verify_offline.sh`：5 类离线校验（file 架构、ldd 无 not found、--version 可运行、
      内置规则包 + 专名词典存在、apply 仅产新副本不覆盖原件）。实测 **PASS=6 FAIL=0，RESULT: OK**。
- [x] `scripts/bench.sh`：驱动 `proofreader-cli check`（CLI `bench` 为占位），`--generate N` 生成 N 字
      合成 docx，`/usr/bin/time -f "%e %M"` 逐次测 wall/RSS，保留最优迭代，可选 JSON 输出。
      实测 3000 字合成文档（x86_64）：wall≈0.090s、峰值 RSS≈21MB、issues=0（3 次取最优）。
- [x] `scripts/proofreader-launch.sh` / `scripts/scan_deps.sh`（安装为 proofreader-scan-deps.sh）：
      便携包启动器与依赖扫描（file 架构 + ldd 标记 not found）。
- [x] CMake `GNUInstallDirs` + `install()`：CLI（+GUI）→ bindir；`builtin_rules.json`→
      datadir/proofreader/rules；`terminology.json`→datadir/proofreader/dictionaries；
      launch/scan 脚本 → bindir；`LICENSES.md` + `docs/PACKAGING.md` → datadir/proofreader。
      CPack：`NAME proofreader` `VERSION 0.1.0`，架构探测（aarch64/arm64→arm64/aarch64，else
      amd64/x86_64），`CPACK_DEBIAN_FILE_NAME proofreader_${VERSION}_${DEB_ARCH}`，
      `CPACK_DEBIAN_PACKAGE_DEPENDS libc6,libqt5core5,libqt5xml5,libzip5,libhunspell-1.7-0[,libqt5widgets5]`，
      `GENERATOR TGZ;DEB`，`CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF`。
- [x] `third_party/versions.lock`：全量第三方组件 版本 | 许可证 | 来源 | 库文件 | **真实 SHA256**
      （Qt 5.15.15/libzip 1.12.1/hunspell 1.7.6/icu 78.3/zlib/zstd 1.5.7/bzip2/openssl 3.6.5/
      pcre2 10.47/libiconv/glib 2.90/libstdcxx/glibc 2.39 系统），资源哈希（builtin_rules.json、
      terminology.json）；BLOCKED 脚注（ARM64 D2000/麒麟、ONNX Runtime/权重）。
- [x] `docs/PACKAGING.md`（离线依赖清单、安装/卸载/升级、迁移规则包与专名词典、SHA256 校验、
      glibc/Qt 错误诊断、模型包 BLOCKED、实测记录已回填）、`LICENSES.md`（全量第三方许可，
      明确 XML 用 Qt5Xml(QXml) 非 tinyxml2/pugixml，ONNX Runtime 未启用）。
- [x] 真实产物（x86_64 本机 2026-11-08）：
      `dist/proofreader_0.1.0_x86_64_portable.tar.gz`（635,262 B）+ `dist/proofreader_0.1.0_amd64.deb`
      （636,270 B）+ `dist/SHA256SUMS`；`file` 架构 x86-64、`ldd` 无 not found、deb `Depends` 正确、
      包内容含 CLI/GUI/launch/scan + rules/dictionaries/LICENSES/PACKAGING；均 < 150 MB 门禁。
- [x] 诚实标注 **BLOCKED**：ARM64（aarch64/飞腾 D2000/麒麟）构建与实包——无真机，不交叉伪造，
      无 aarch64 deb/tar.gz 产物。

### T11 / P7 最终验收（本次）
- [x] `docs/BENCHMARK.md`：x86_64 实测基准——3000 字规则校审（解析 ≈5 ms + 规则 ≈100 ms，
      总 <0.15 s，峰值 RSS ≈21 MB，issues=0）；安装包 635,262 B / 636,270 B（< 150 MB）。
      **ARM 数值与 CSC 模型性能一律留空 + BLOCKED**（无设备/无权重/无 ORT），
      并保留 P7.3 ARM 基准 CSV 字段规格（`docs/benchmark-arm-rules.csv` / `-csc.csv`）。
- [x] `docs/TEST_REPORT.md` §6 最终验收：P7.1 质量测试矩阵 10 维逐维执行
      （**7 维 PASS**（x86_64 实测）/ **3 维 BLOCKED**：校审质量 P/R/F1 无标注集、
      模型性能无权重无 ORT、跨平台无 D2000）；P7.2 目标 vs 实测（规则时延/内存/包体积/
      无联网/不覆盖/确认制/损坏不丢文件全部满足，CSC 时延/模型内存/Precision BLOCKED）；
      P7.4 终验清单 9 项逐条核对（**7 PASS** / #4 回退 PASS+模型实测 BLOCKED / #1 BLOCKED）。
- [x] 实测证据（真实 CLI/脚本，非伪造）：`ctest` 8/8（全功能等价）；保守编译无
      `-march=native`/`AVX2`/`FMA`/`SSE4`/`DotProd`/`I8MM`；`SPELL.ENGLISH` recieve→receive
      （码点跨度 5–12）；`STRUCT.OFFICIAL` 证据明确“GB/T 9704-2012 方向、具体条款未核验、
      仅提示不自动修改”；`broken_archive` exit=1 干净报错、`zip_slip` 路径穿越拒绝；
      `verify_offline.sh` PASS=6 FAIL=0（含 apply 仅产副本、源 SHA256 不变）。
- [x] 发布物核对：`dist/SHA256SUMS`（2 包 SHA256）+ `LICENSES.md` + `docs/TEST_REPORT.md` +
      `docs/KNOWN_LIMITATIONS.md` + `docs/PACKAGING.md` + `docs/BENCHMARK.md` 齐套。
- [x] 诚实标注 **BLOCKED**：D2000/麒麟 ARM64 离线安装/卸载（无真机）、CSC 模型效果与性能实测
      （无权重/无 ORT）、校审质量 P/R/F1（无人工标注 gold 集）——均不填数、不伪造。

## Build & Tests
- Command: cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DPROOF_WITH_ONNX=OFF -DPROOF_BUILD_TESTS=ON && cmake --build build/release --parallel 4 && ctest --test-dir build/release
- Result: PASS (8/8 ctest：unit.basic 9、unit.document 16、unit.rules 40、unit.consistency 20、unit.service 6、unit.export 9、unit.model 16、unit.inference 17（含 init/cleanupTestCase；真实用例 7/14/38/18/4/7/14/15），0 skipped)
- 打包验证（T10）: `build_native.sh --release --with-gui --without-onnx` + `package_native.sh` 真实产出
  `dist/proofreader_0.1.0_x86_64_portable.tar.gz`(635,262 B) + `proofreader_0.1.0_amd64.deb`(636,270 B)
  + `dist/SHA256SUMS`；`file`=ELF x86-64、`ldd` 无 not found、`dpkg-deb --info/--contents` 架构 amd64/
  Depends 正确/内容含 CLI+GUI+launch+scan+rules+dictionaries+LICENSES+PACKAGING；`verify_offline.sh`
  PASS=6 FAIL=0（含 apply 仅产副本、源 SHA256 不变）。ARM64 产物 BLOCKED（不交叉伪造）。
- 最终验收（T11）: P7.1 质量矩阵 10 维 = 7 PASS / 3 BLOCKED（校审质量 P/R/F1、模型性能、跨平台 ARM）；
  P7.2 目标全部满足或诚实 BLOCKED（3000 字规则校审 ≈0.08–0.11 s ≪3 s；RSS ≈21 MB <300 MB；
  包 635,262/636,270 B <150 MB；无联网/不覆盖原文/确认制/损坏不丢文件）；P7.4 九项清单
  7 PASS + 1 半（#4 模型回退 PASS、效果/性能实测 BLOCKED）+ 1 BLOCKED（#1 D2000）；
  基准与矩阵见 `docs/BENCHMARK.md`、`docs/TEST_REPORT.md` §6；发布物 `dist/SHA256SUMS` 齐套。
- 模型层（T8）: `unit.model` 14 真实用例全绿——`loadModelManifest` 合法/非 JSON/缺字段；
  `validateModelPack` 好哈希/坏哈希/缺文件/不兼容 runtime/ONNX 未编译；`OnnxCscBackend`
  空目录/缺 manifest/坏 manifest/合法包但 `PROOF_WITH_ONNX=OFF`；`makeCscBackend` 空→null、
  非空→onnx。全部门禁：后端不可用 `available()==false` + 诚实原因，`suggest()` 恒为空。
- 推理纯函数（T9）: `unit.inference` 15 真实用例全绿——`splitNaturalSentences` 三句/跳空白/
  无终止符尾句/空串；`windowSentences` 短句单窗、长句带重叠窗口覆盖无缺口 + `sliceCp` 映射回原文、
  无重叠无缝、overlap/maxTokens 夹取收敛；`makeCacheKey` 确定性/段落/模型/配置敏感、`canonical` 含字段、
  `valid` 必填校验、`readable` 可选归一 none。ONNX 本体/线程调优/FP32·INT8/ARM·x86 等价仍 BLOCKED。
- GUI 冒烟(T5): `QT_QPA_PLATFORM=offscreen proofreader-gui` 事件循环运行至超时（无崩溃）；
  服务层实测：simple.docx blocks=3 issues=1 (23ms)；≥1万字文档工作线程完成 (≈1461ms) 不冻结主线程；
  立即 cancel → reviewCancelled；用户词典去重/空词拒绝通过。
- CLI 冒烟: check 对 tests/fixtures 全部 .docx/.txt 输出合法 JSON（exit 0，0 issues/warnings）；
  broken_archive.docx → exit 1 + “读取失败: ZIP 归档损坏或无法读取”；
  构造样本“研究，，决定。…2026年13月1日…” → 2 issues（PUNCT.DUPLICATE、DATE.EXPRESSION）码点定位正确。
- CLI 冒烟（T3）: 样本“原工商总局发布通知。\nThe teh quick brown fox.” → 2 issues
  （TERM.PROPER_NAME [1,5) 工商总局→国家市场监督管理总局；SPELL.ENGLISH [15,18) teh→the，
  候选 the/eh/teth）；--format html 输出转义完整、无 <script>、无外部资源；
  --dict-dir /nonexistent → warnings“R10 英文拼写检查缺功能…”且 exit 0 不崩溃；
  --user-dict 含 teh → R10 不误报；doctor 报告 hunspell built-in (enabled)。
- 导出/写回冒烟（T6）: `check ... --format json|html --output <path>` 产出 report-schema-v1
  （含源 sha256、未检结构、逐条 apply_supported）；`apply copy_target.docx --output out.docx`
  仅产新副本 `研究，，决定部署。`→`研究，决定部署。`，原文件字节不变、未改成员哈希一致；
  macro.docx（含 vbaProject.bin）拒绝写回。
- 规则→apply 端到端冒烟（T7）: `check copy_target.docx --mode rules --format json
  --output r.json` → `rules_pack_version=1.1.0`、`PUNCT.DUPLICATE` `apply_supported=true`
  （id `PUNCT.DUPLICATE#p1#2`）；`apply copy_target.docx --output out.docx`（不带 --id，
  接受全部可回写）与 `--id PUNCT.DUPLICATE#p1#2`（按 id 精确回写）均 → 已回写 1 / 跳过 0 /
  **源未变=是**（源 SHA256 前后一致），输出块 `w:t="研究，决定部署。"`。
  CLI 选项校验：`-o` 无短形式，`check/apply ... -o` 均报 `Unknown option 'o'`，正确写法 `--output`。
- Note: 构建依赖来自 conda 环境 `proofreader`（conda-forge：cmake 4.4.5 / ninja / qt 5.15 / libzip / hunspell 1.7.6）；
  需 export PKG_CONFIG_PATH=$CONDA_PREFIX/lib/pkgconfig。libzip 头/库为 0.11 时代 API（zip_open(int*)/
  zip_stat_index/zip_fopen_index），代码使用该 API（新版 libzip 仍导出，可移植）。
  系统无 root，未改动系统库。

## Blockers
- ARM64 D2000 runtime test: BLOCKED（无 aarch64/D2000 设备；本机仅 x86_64）
- CSC 模型权重: BLOCKED（无官方权重包，P4/P5 只能做脚手架 + NullCscBackend）
- 麒麟 glibc 兼容: BLOCKED（无麒麟系统，按最低 glibc 2.17 保守参数预留）
- en_US Hunspell 词典: 已解决 — conda 环境 share/hunspell 为空，回退使用系统 /usr/share/hunspell
  （en_US.aff/dic 已存在），CMake 测试定义与 CLI 解析均已含回退路径；R10 用例真实执行。

## Next Actions
1. ~~T7：规则 MVP 验收~~ **DONE**：x86_64 全量回归 6/6 PASS、规则包 1.1.0
   `PUNCT.DUPLICATE` 唯一可回写、规则→report(apply_supported)→apply 端到端单测 + 真实 CLI 验证、
   ARCHITECTURE.md / KNOWN_LIMITATIONS.md / README（`-o`→`--output`）定稿。
2. ~~T8：模型接口/脚手架~~ **DONE**：`ICscBackend` 抽象 + `makeCscBackend` 工厂 +
   模型清单校验 + `OnnxCscBackend` 骨架（`-DPROOF_WITH_ONNX=OFF` 下 `available()==false`、
   `suggest()` 空，绝不伪造）+ `tools/model_export/` 脚手架 + `docs/MODEL_EVALUATION.md`；
   x86_64 全量回归 7/7 PASS（新增 unit.model 14 真实用例）。CSC 权重 BLOCKED（诚实标注）。
3. ~~T9：ONNX 推理模块~~ **DONE**（本次）：交付不依赖 ORT 的纯逻辑——句子分窗
   （`splitNaturalSentences` + 带重叠 `windowSentences`，码点映射回原文）+ 增量缓存键
   （段落哈希×模型/词表/词典/配置版本，SHA256 稳定键）+ 15 真实用例（unit.inference）；
   x86_64 全量回归 8/8 PASS。推理本体（ORT 执行/线程调优/FP32·INT8 指标/ARM·x86 等价）
   仍 BLOCKED（无 ORT/无权重/无 ARM 设备），不伪造。
4. ~~T10：打包~~ **DONE**（本次）：`build_native.sh`/`package_native.sh`/`verify_offline.sh`/
   `bench.sh`/launch/scan 脚本 + CMake install/CPack + `third_party/versions.lock`（真实 SHA256+许可）+
   `docs/PACKAGING.md`/`LICENSES.md`；x86_64 真实产出 `proofreader_0.1.0_x86_64_portable.tar.gz`
   （635,262 B）+ `proofreader_0.1.0_amd64.deb`（636,270 B）+ SHA256SUMS，`file`/`ldd`/`dpkg-deb` 校验通过、
   `verify_offline.sh` PASS=6/FAIL=0；全量回归 8/8 PASS。ARM64 构建/实包 BLOCKED（无 D2000 麒麟环境，不交叉伪造）。
5. ~~T11：最终验收~~ **DONE**（本次，项目终态）：P7.1 质量测试矩阵 10 维逐维执行
   （7 PASS / 3 BLOCKED：校审质量 P/R/F1、模型性能、跨平台 ARM）；`docs/BENCHMARK.md`
   x86_64 实测（3000 字规则校审 ≈0.08–0.11 s、RSS ≈21 MB、包 ≈621 KB；ARM/CSC 一律留空+BLOCKED）；
   `docs/TEST_REPORT.md` §6 汇总（含 P7.2 目标对照 + P7.4 九项终验清单逐条核对）；
   release 发布物齐套（`dist/SHA256SUMS` + LICENSES/TEST_REPORT/KNOWN_LIMITATIONS/PACKAGING/BENCHMARK）。
   **项目 T0–T11 全部完成**：MVP 规则版 x86_64 交付；ARM64 D2000/麒麟、CSC 权重、
   ONNX Runtime、麒麟 glibc 均诚实 BLOCKED 登记，不伪造。

## 2026-11-16 完整性与易用性复核（第一批）

- 已修复跨段落同位置同原文被去重导致的漏报；按实际文档块序展示问题。
- 已修复单个 w:t 多处修订因偏移变化被跳过，改为从右向左应用。
- 已补齐 GUI HTML/JSON 报告和 DOCX 副本导出，保留审阅状态、原始快照与 SHA256。
- 已增加问题搜索、状态筛选、自动换行、Ctrl+O / F5；正常词典加载不再弹告警。
- 已修复服务终态先于线程清理的问题，支持完成回调立即再次校审；取消后合作退出。
- 验证：Release 构建成功；CTest 9/9 通过（含新增 GUI 校审→接受→报告→副本集成测试，offscreen）。
- 旧 engineDedupSort 测试把不同块合并当作正确行为，已改为验证同块同跨度合并；另增不同块不合并测试。
- 继续检查：长文档热路径、基准工具与文档中遗留的阶段性描述。

## 2026-11-16 性能与定位复核（第二批）

- R01–R04 改为索引访问 Unicode 码点，消除长单段逐字符重扫；R05/R06/R07/R11/R12 改为每次校审只做一次全文抽取，再分发到对应块。
- 修复正则命中段末时 UTF-16→码点映射缺少终点的问题（日期、附件、实体等）；保留代理对语义。
- 重复标点连续区间一次修正；结构提示原文与锚点统一按码点截取。
- 实现 CLI bench（min/p50/p95），修复脚本吞掉失败、生成字数不足、架构写死等问题。
- 验证：CTest 10/10 通过（新增 CLI 基准/参数错误/源路径保护、Unicode 索引、段末锚点回归）。
- 同机 Release、3 次进程级中位数：3000 字 117.14→27.00 ms；12000 字 1427.77→33.63 ms；50000 字 23640.15→40.99 ms。干净合成 TXT；含启动，不能代表真实文档准确率。
- 1000 段/32000 字：优化前单轮 115025.85 ms，优化后三轮 p50 336.99 ms（CLI 内计时，口径与上表不同）。


## 2026-11-16 0.2.0 发布文档与本机产物（第三批）

- 更新 README、使用手册、复核矩阵、架构、测试、性能原始汇总、已知限制与实施方案状态；明确配置模板、模型和平台尚未完成的边界。
- 0.2.0 构建与 10/10 CTest 通过；新增可复现脚本 scripts/audit_bench.py。
- 新包放 dist/release-0.2.0/，旧 dist 文件保留；生成 deb、tar.gz 和 SHA256SUMS。
- 包解压后本机默认缺少 libzip.so.5；新增 PROOF_RUNTIME_PREFIX/CONDA_PREFIX 运行库入口，在匹配环境下 doctor/check 冒烟通过。该包未作干净系统安装验证。
- Git 使用单次提交级作者 Codex <codex@localhost>，未修改全局身份配置。

## 2026-11-19 0.3.0 功能优化与规则质量升级

- **配置系统全链路接入 (U1)**：新增 `AppConfig::resolve()` 动态检索机制（`--config` 参数 > `$PROOF_CONFIG` 环境变量 > 可执行目录旁 `app.json` > `app.default.json` > 默认值）。CLI `inspect`、`check`、`apply`、`bench` 与 GUI `ReviewWorker` 均接入统一配置驱动，受限额 `limits`、`user_dictionary_path`、`doc_type` 与 `hunspell_enabled` 控制。
- **R03 重复词保护扩充 (U3)**：新增亲属称谓（姐姐、哥哥、妈妈、爸爸、奶奶、爷爷等）与公文高频动词（协调、汇报、汇总、核查、梳理、推进、统筹、健全等），消除常见叠用误报。
- **R06 标题编号识别扩展 (U3)**：扩展对“第X章/节/条/款/项”以及数字小节“1.1.”等编号格式识别与跳号检查。
- **内置专名词典扩充至 25 条 (U4)**：覆盖国务院主要组成部门（发改委、工信部、教育部、科技部、财政部、人社部、生态环境部、住建部、卫健委等）及历史名称与规范简称映射。
- **HTML 报告体验大幅提升 (U5)**：重构生成器，增加共计/错误/警告/建议分类数字摘要卡片、红/黄/蓝语义行背景、可应用与状态标识以及分类锚点快速导航。
- **GUI 交互体验升级 (U6)**：支持从文件管理器拖拽打开 `.docx` 与 `.txt`；问题列表根据严重度进行软底色高亮展示；列表上方增加问题统计摘要。
- **版本对齐 (F)**：工程版本升级为 `0.3.0`，内置规则包升级为 `1.2.0`。
- **验证**：Release 编译成功；全量 10/10 CTest 通过（100% PASS，0 skipped，0 failed）。CLI `doctor`、`inspect`、`check`、`apply` 与 HTML 导出冒烟全部通过。

## 2026-11-26 0.4.0 本地智能检错、全部接受与实时修改预览升级

- **新增 R13 本地中文错别字、漏字与公文语病引擎 (`src/rules/r13ChineseTypo.cpp`, `SPELL.CHINESE`)**：在不引入大模型的纯离线条件下，基于静态单次构建的 Unicode 码点 Aho-Corasick 自动机与上下文边界守卫（`RightStopOnly` / `RightNotExpected` / 数词前缀守卫），实现 4 大类高频低级错误检出与确定性替换建议：
  1. 公文高频动宾搭配与规范汉字（如“做出决定→作出决定”“布署→部署”“截止目前/截止2026年→截至…”“帐号/台帐/报帐→账号/台账/报账”“登陆系统→登录系统”“合法权力→合法权利”“必须品→必需品”等）；
  2. 100+ 高频同音/形近错别字与四字成语误写（如“以经/己经→已经”“再接再励→再接再厉”“按步就班→按部就班”等）；
  3. 专名与核心公文词组中字脱落及句末四字格尾字漏字（如“中华人民国→中华人民共和国”“以人民中心→以人民为中心”“贯彻落，→贯彻落实，”“人民群的→人民群众的”等）；
  4. 常见语病赘余、双重否定失当与数词量词误用（如“目前的当务之急→当务之急”“防止不再发生→防止再次发生”“切忌不要→切忌”“大约50人左右→大约50人”“二个→两个”，严格豁免“第二个/十二个/一、二个”）。
- **一键“全部接受”、单条/全局重置与窗口内实时修改预览 (`src/gui/mainWindow.{h,cpp}`)**：
  - 在问题详情卡片与右侧批量操作栏同步提供 **全部接受**（`acceptAll`）、**接受安全建议**（`acceptAllSafe`）、**单条重置**（`onResetIssue`）与 **重置全部**（`resetAllDecisions`）；
  - 新增 **实时显示修改后结果** 开关（默认开启）：接受建议或自定义编辑替换词后，主窗口预览区在不改动原文件的前提下实时重构并展示修改后正文（绿色底纹标注 + 悬停前后对比提示），同时利用分段线性 UTF-16 偏移映射保持同段其余待处理问题的高亮与反向点击定位精确无误，并保持滚动条位置不跳动。
- **全套管理界面、菜单快捷键与版本版权闭环**：完善顶层菜单栏（文件/校审/词典与规则/视图/帮助）、空状态欢迎引导页、中文规则类别展示、关于与快捷键指南对话框；统一升级软件版本至 `0.4.0`、内置规则包至 `1.3.0`（13 条规则，4 条默认 `autofix_safe=true`），并在窗口标题、状态栏、关于页、CLI `--version`/`doctor` 及 HTML 导出报告页脚加入版权标识。
- **验证**：全量 10/10 CTest 测试套件（含新增 `r13ChineseTypoPositives`、`r13ChineseTypoHardNegatives` 及 `acceptAllAndLivePreviewUpdate` 界面实时预览集成测试）全部通过。

## 2026-11-26 0.5.0 商业化双轨自动更正逻辑重构与 18 类精悍规则扩充

- **根治“提示说明混入正文/副本”问题并重构双轨 `FixKind` 架构**：
  - 在 `include/proofreader/api/types.h` 引入 `FixKind`（`Replace` 纯字面替换 / `Delete` 字面删除 / `ReviewOnly` 人工核阅提示）与独立的 `advisoryHint` 字段；
  - 全面清理 R02、R04、R05、R07、R08、R10、R11、R12 的建议输出：R04 多余空格与 R02 孤立多余右括号升级为真正的自动删除（`FixKind::Delete`），R02 错配右括号输出纯闭合符号（`FixKind::Replace`），R05/R07/R08/R11/R12 等结构与疑难项统一归为 `FixKind::ReviewOnly`（`suggestion` 严格置空）；
  - 升级 `exportCommon::isApplySupported` 支持单节点安全删除，升级会话协议至 `proofreader-session-v2` 自动隔离历史旧会话；新增单测门禁 `noAdvisoryTextInAutoReplacements` 与真实 DOCX 端到端测试 `commercialDocxAutoCorrectWithoutAdvisoryPollution` 永久锁死该红线。
- **商业化审校交互与洁净定稿预览 (`src/gui/mainWindow.{h,cpp}`)**：
  - 接受更正或一键全部更正后，窗口默认以**定稿洁净模式**直接展示自动替换/删除后的干净正文（不再在正文中残留底色或提示语，可按需勾选“标记已更正位置”或取消“实时显示修改后结果”对照原稿）；
  - 新增 **处理后自动下一条** 连续审校流，并补齐 TXT 文档的更正副本导出（`_校订.txt`）。
- **新增 5 类精悍小巧的公文校审规则 (`src/rules/r14OfficialCompactRules.cpp`，规则包升至 `v1.4.0` 共 18 条)**：
  - `R14 DOCNO.FORMAT`：发文字号六角括号 `〔〕`、去前导零与多余“第”字自动规范；
  - `R15 NUM.RANGE_PERCENT`：百分数范围补齐首 `%`（`10~20%→10%～20%`）、邻近概数去顿号、“减少N倍”逻辑语病提示；
  - `R16 PUNCT.STANDARD`：残缺/西文省略号归一 `……`、双短横归一 `——`、“、以及”去顿号、“。）。/，、”冲突点号修正；
  - `R17 OFFICIAL.WORDING`：公文规范用语与句式杂糅（法治/法制、报到/报道、考察/考查、“超过/至少/高达…以上”等）；
  - `R18 UNIT.SYMBOL_NORM`：法定计量单位（`km/kg/kW/kWh/MHz/GHz`）与常见缩写（`GDP/CPI/PPI/IPv4/IPv6/5G`）大小写规范。

## 2026-12-01 产品复核（0.6.1）

- [x] 保存用户尚未提交的模型更新为独立基线，修复另作提交。
- [x] 批量线程与单文档规则配置一致性、TXT 编码/格式保留、重叠修改及隐藏选择修复。
- [x] 1280×800 布局、筛选数量/重置、Ctrl+F、会话文件名与保存反馈优化。
- [x] 模型纯函数与配置契约测试；CTest 10/10 通过，实际 UI 截图和合成性能数据已归档。
- [ ] 真实模型与 ARM/麒麟验收：需要权重/运行时和目标环境；未宣称通过。

## 0.7 优化第一批（2026-12-01）

- 金额小数/年度/归一单位索引与全文全部冲突检出；专名前文全称保护与前缀索引。
- 会话级 8 MiB LRU，明确声明局部规则后才缓存；全文规则每次重算；模型会话按资源签名复用，增加可选疑点邻域检查。
- 生产入口异步打开/取消、报告与副本后台导出；导出逻辑提取为不依赖 QWidget 的值快照。
- 同类建议聚合筛选与本组接受/忽略，上下文卡片，富文本只替换变化块。
- 本批 CTest 10/10 通过；质量评测集和最终发布文档继续完善。

## 0.7 优化第二批（2026-12-01）

- [x] 38 条独立人工合成质量样本，覆盖 18 类规则，19 条标注；评测器按精确位置与建议统计 FP/FN，并测试故意错标不能通过。
- [x] 常规公文/错字标点格式/一致性三套可编辑校审方案；模型就绪后台探测。
- [x] 模型资源/结果复用契约、真实服务冷/热缓存及用户词典变化失效测试。
- [x] 导出共享只读源快照，避免任务额外复制 SourceMap；修复词典文件末行无换行时的追加。
- [x] 日期、编号、英文分词固定正则在线程内复用；长段落落款判定提前按长度排除。
- [x] Release 构建与 CTest 12/12 通过；最终三轮基准 5万字单段 54.40 ms、多段 p50 36.04 ms、密集999处冲突 p50 39.07 ms（测量口径见基准报告）。

## 0.7.0 发布收尾

- [x] 软件/规则包/数据集与输入摘要写入质量报告；支持相对路径标注 DOCX/TXT 评测。
- [x] README、使用手册、架构、质量格式、性能/测试、限制与原实施方案状态同步；界面截图与原始汇总入库。
- [x] 新包 dist/release-0.7.0 独立保存；匹配运行库下 doctor/check 与离屏 GUI 启动冒烟通过；未动旧包和系统库。
