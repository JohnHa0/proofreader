# Implementation Status

- Stage: P2
- Platform: x86_64 / Ubuntu 24.04.5 LTS, glibc 2.39 (actual output, see docs/system-profile-x86_64.txt)
- Commit: 70263b9 (T1/P1)
- Date: 2026-11-08
- State: PASS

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
      去重键 sourceId+span+original、稳定排序（blockId, startCp, sourceId）。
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

## Build & Tests
- Command: cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DPROOF_WITH_ONNX=OFF -DPROOF_BUILD_TESTS=ON && cmake --build build/release --parallel 4 && ctest --test-dir build/release
- Result: PASS (3/3 ctest：unit.basic、unit.document 16 槽位、unit.rules 28 槽位)
- CLI 冒烟: check 对 tests/fixtures 全部 .docx/.txt 输出合法 JSON（exit 0，0 issues/warnings）；
  broken_archive.docx → exit 1 + “读取失败: ZIP 归档损坏或无法读取”；
  构造样本“研究，，决定。…2026年13月1日…” → 2 issues（PUNCT.DUPLICATE、DATE.EXPRESSION）码点定位正确。
- Note: 构建依赖来自 conda 环境 `proofreader`（conda-forge：cmake 4.4.5 / ninja / qt 5.15 / libzip / hunspell 1.7.6）；
  需 export PKG_CONFIG_PATH=$CONDA_PREFIX/lib/pkgconfig。libzip 头/库为 0.11 时代 API（zip_open(int*)/
  zip_stat_index/zip_fopen_index），代码使用该 API（新版 libzip 仍导出，可移植）。
  系统无 root，未改动系统库。

## Blockers
- ARM64 D2000 runtime test: BLOCKED（无 aarch64/D2000 设备；本机仅 x86_64）
- CSC 模型权重: BLOCKED（无官方权重包，P4/P5 只能做脚手架 + NullCscBackend）
- 麒麟 glibc 兼容: BLOCKED（无麒麟系统，按最低 glibc 2.17 保守参数预留）
- en_US Hunspell 词典: 待 T3 处理（conda 环境未带 hunspell-dicts，需下载 aff/dic）

## Next Actions
1. T3/P2：Hunspell R09/R10（PROOF_WITH_HUNSPELL 开关，含 en_US aff/dic 获取）+ CLI HTML 导出
2. T4/P2.4：一致性检查 R07/R08/R11/R12（可比主体守卫）
3. T5/P3：Qt GUI 工作区
