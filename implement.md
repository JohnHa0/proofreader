# OpenCode 可执行实施计划：轻量级离线公文智能校审系统

> **文档类型**：面向 OpenCode / AI Coding Agent 的工程执行任务书（Implementation Plan）  
> **版本**：V2.0 · 2026-11-07  
> **目标硬件 A（首要验收）**：飞腾腾锐 D2000，16GB RAM，银河麒麟桌面操作系统，Linux `aarch64`  
> **目标硬件 B（必须支持）**：Intel / AMD 64 位 CPU，Linux `x86_64`（银河麒麟、Ubuntu 等按发行版验证）  
> **可选后续平台**：Windows x64；首版不以 Windows 为交付门槛  
> **核心目标**：完全离线、低资源占用、正式公文校审、中文错别字/英文 typo 检测、结果可追溯、DOCX 不破坏原文  
> **执行原则**：同一套源代码，分别为 ARM64 和 x86_64 原生构建；**规则系统先行，模型作为可卸载增强模块**。

---

## 0. 给 OpenCode 的执行指令（必读，具有最高项目优先级）

**你（OpenCode）是一名负责本项目交付的资深 C++/Qt/Linux 工程师，兼任 NLP 工程师和测试负责人。** 你需要根据本文件在当前仓库中逐步创建可以编译、测试、使用和打包的软件，而不是只输出架构说明、伪代码或没有运行的演示页面。

### 0.1 立即执行方式

1. **先检查当前仓库和宿主环境**：`pwd`、`git status --short`、`find . -maxdepth 2 -type f | head`、`uname -m`、`cat /etc/os-release`、`lscpu`、`ldd --version | head -1`、`cmake --version`、`pkg-config --modversion Qt5Core`。不得覆盖已有用户代码或未经确认删除文件。
2. 检查既有 `AGENTS.md`、`README.md`、`CMakeLists.txt` 等约束；本计划与既有业务实现冲突时，以**保留现有数据和可运行代码**为准，先在进度文件说明差异。
3. 新仓库则从 **P0** 创建工程骨架。已有仓库则映射当前模块与下面阶段，**只补缺项，不重复造轮子**。
4. 从 P0 开始，按阶段 P0→P1→P2→P3→P4→P5→P6→P7 实施；每一阶段必须有可执行产物、自动测试和记录。优先完成 **P0—P3 的可运行规则版**，再开始 AI 模型集成。
5. 创建并持续维护：`docs/IMPLEMENTATION_STATUS.md`（任务状态、阻塞、环境、已执行命令及结果）、`docs/ARCHITECTURE.md`、`docs/TEST_REPORT.md`、`docs/KNOWN_LIMITATIONS.md`。每次提交前更新状态，不得声称未运行的测试已通过。
6. 若环境没有 ARM 真机、模型文件或系统依赖，先完成可在当前架构运行的部分，以 `BLOCKED` 标记真机事项，明确复现命令；**禁止伪造 ARM 实测指标**。模型不可用时，产品仍必须提供真实可运行的规则校审能力。
7. 能继续实现下一阶段时直接继续；如果受上下文/执行时间限制，则停在最近一个**测试通过的检查点**，给出下一步准确命令和未完成事项。
8. **不得静默修改原始 DOCX**、不得调用在线 AI 服务、不得偷偷下载模型、不得自动升级系统 glibc 或修改系统核心库。
9. 发现架构/库/API 不兼容时，先给出最小复现、兼容性分析、替代方案、回归测试；不得以关闭测试、删除用户文件或硬编码模拟结果掩盖问题。

### 0.2 每个阶段完成时必须输出

- **完成内容**：实际文件路径、类/接口和主要功能。
- **执行记录**：准确的构建、运行、单元测试命令及结果摘要。
- **验收结论**：PASS / FAIL / BLOCKED，未满足的门禁不得标 PASS。
- **下一阶段入口**：明确可执行的任务，而不是泛泛地说“继续优化”。
- **提交建议**：`git diff --stat`、改动范围、合理的阶段性 commit message；未经用户要求不要执行破坏性的 Git 操作。

### 0.3 强制开发底线

- 正式产品运行时 **C++17 + Qt 5 Widgets / QtCore**；不得用 Electron、浏览器容器或带完整 PyTorch 的 Python GUI 替代。
- **无模型时也必须有用**；规则引擎、DOCX 解析、英文 typo、公文一致性检查均独立可用。
- **模型只是产生候选建议**，不是改写整篇公文；误改专有名词和公文数字属于高风险缺陷。
- 软件内部不请求公网、不上传内容、不埋点；任何离线文档只能在本机处理。
- 不允许因为 ARM 性能问题把原本“全文检测”悄悄降为“仅检查部分文本”；若是抽样/疑似片段模式，必须在 UI 和报告明确标注。
- 性能、准确率、安装包大小均为**工程目标，未实测前不是事实**。

---

## 1. 项目范围、非目标及验收优先级

### 1.1 必须实现的用户功能（首版）

| ID | 功能 | 最低行为 | 优先级 |
|---|---|---|---|
| F01 | DOCX、TXT 导入 | 读取正文、段落、表格；DOCX 保留结构定位 | P0 |
| F02 | 中文错字检测 | 规则/词典基础校对，后接可选 CSC 模型 | P0/P1 |
| F03 | 英文 typo 检测 | Hunspell 或等价本地词典、白名单、建议词 | P0 |
| F04 | 标点与重复文本 | 重复标点、括号、连续重复词、基础格式 | P0 |
| F05 | 公文结构规范 | 标题、文号、附件、落款等 **按文种** 检查 | P0 |
| F06 | 术语与机构名称 | 用户词典、规范名称、历史/旧称保护、简称关联 | P0 |
| F07 | 全文一致性 | 名称、日期、数字及计量单位的疑似冲突 | P0 |
| F08 | 审阅流程 | 高亮位置、问题来源/依据、接受/忽略/加入白名单 | P0 |
| F09 | 报告导出 | JSON + HTML（可离线打开），保留处理记录 | P0 |
| F10 | DOCX 副本导出 | **仅安全且可证明定位正确**的确认修改可写回 | P0 |
| F11 | 全离线运行 | 不需要网络/账号/服务端 | P0 |
| F12 | ARM64 与 x86_64 | 原生编译，完整一致功能 | P0 |
| F13 | 小模型增强校审 | ONNX CPU，支持关闭、懒加载、超时/取消/回退 | P1 |
| F14 | 批量 DOCX 校审 | 后续迭代 | P2 |

### 1.2 首版明确不做

- 扫描版 PDF 的 OCR；PDF 原文回写；旧版 `.doc` 原生编辑；开放式全文 AI 润色；联网政策检索；办公软件外部服务调用；无人确认的自动批量替换。
- 不承诺依据 DOCX 的 XML 属性即可 100% 判定实际页面版式（需真实渲染才能确定分页/视觉效果）。
- 不承诺单一小型 CSC 模型能准确检查所有语法、歧义、逻辑和公文内容合规问题；无法可靠判断时显示“疑似问题/人工核对”。

### 1.3 质量优先顺序

**安全/不破坏原文 > 误报控制与正确定位 > 核心功能完整 > 运行速度 > 安装包大小 > 视觉效果。**

---

## 2. 统一技术架构与依赖边界

### 2.1 技术选型

| 层 | 技术 | 约束 |
|---|---|---|
| 编程语言 | C++17 | 编译器以目标麒麟仓库实际版本为基线 |
| GUI | Qt 5 Widgets | 不使用 Qt Private API；适配 X11/XCB、中文输入法 |
| 基础数据/JSON | QtCore (`QString`、`QJsonDocument` 等) | 避免额外重量级运行时 |
| 文档压缩格式 | libzip 或系统可用的 minizip-ng | 调查目标系统可用性；封装为接口 |
| XML | tinyxml2 / pugixml（按许可证与目标库确定） | 禁止外部实体和网络 XML 解析 |
| 规则匹配 | Qt `QRegularExpression` + Trie / Aho-Corasick | 规则预编译、批量扫描 |
| 英文拼写 | Hunspell（允许编译选项关闭） | 词典白名单和词典许可 |
| 可选 AI | ONNX Runtime CPU C API/C++ API | 仅装载兼容的本地模型；缺失自动降级 |
| 存储 | JSON + 可选 SQLite | 轻量首版尽量不依赖服务型数据库 |
| 构建 | CMake + CTest + CPack | ARM 和 x86 分别构建，统一源码 |
| 开发机模型转换 | Python + Transformers / ONNX 工具 | **不得**作为终端运行时依赖 |

建议固定依赖版本到 `third_party/versions.lock`，维护各自的 SHA256 和许可证。**不要在尚未确认麒麟目标 ABI 的情况下盲目使用 apt 最新版本或第三方 x86 二进制**。

### 2.2 模块关系

```text
proofreader-gui (Qt Widgets)                 proofreader-cli (Qt Core)
           |                                            |
           +----------------+---------------------------+
                            |
                      ReviewService
               任务管理/缓存/取消/审阅状态
                            |
              +-------------+-------------+
              |             |             |
         DocumentCore   RuleEngine    ConsistencyEngine
         DOCX/TXT       标点/结构/术语    实体/日期/数量
              |             |             |
              +-------------+-------------+
                            |
                      IssueAggregator
                            |
                   Optional CscBackend
                   ONNX Runtime on CPU
                            |
                     ReviewExporter
                JSON/HTML/DOCX安全副本
```

### 2.3 仓库结构（OpenCode 按此初始化）

```text
proofreader/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── LICENSES.md
├── config/
│   ├── app.default.json
│   └── model-manifest.schema.json
├── cmake/
├── include/proofreader/
│   ├── api/                  # 公共接口和DTO
│   └── version.h.in
├── src/
│   ├── common/               # 配置、错误码、日志、Unicode
│   ├── document/             # TXT、DOCX、源位置映射、修改副本
│   ├── rules/                # 规则载入、规则验证、检查器
│   ├── spelling/             # 英文拼写及专有词保护
│   ├── consistency/          # 跨段一致性
│   ├── inference/            # 可选 ONNX/无模型后端
│   ├── service/              # 校审调度、缓存、取消
│   ├── export/               # JSON、HTML、DOCX
│   ├── cli/                  # 真机基准和无GUI测试
│   └── gui/                  # Qt Widgets UI
├── resources/
│   ├── rules/                # 版本化规则包与引用来源
│   ├── dictionaries/         # 专业词/机构名称/英文词典
│   └── model-manifests/      # 不强制捆绑实际权重
├── models/                   # 大权重由独立模型包提供；Git忽略
├── scripts/
│   ├── probe_system.sh
│   ├── build_native.sh
│   ├── package_native.sh
│   ├── verify_offline.sh
│   └── bench.sh
├── tools/model_export/        # Python工具，仅开发机运行
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── fixtures/
│   ├── golden/
│   ├── perf/
│   └── security/
├── docs/
│   ├── IMPLEMENTATION_STATUS.md
│   ├── ARCHITECTURE.md
│   ├── TEST_REPORT.md
│   ├── BENCHMARK.md
│   ├── MODEL_EVALUATION.md
│   ├── PACKAGING.md
│   └── KNOWN_LIMITATIONS.md
└── packaging/
    ├── deb/
    └── portable/
```

### 2.4 稳定内部 API（须提供可编译头文件）

```cpp
// 伪接口定义：OpenCode 应将其整理为实际可编译的头文件。
// 核心偏移单位统一为 Unicode scalar value (code point)，半开区间。

struct Span {
    uint32_t startCp;    // inclusive
    uint32_t endCp;      // exclusive
};
struct SourceAnchor {
    std::string part;     // e.g. word/document.xml
    std::string blockId;  // document-local stable paragraph ID
    Span span;
};
struct TextBlock {
    std::string id;
    std::string textUtf8;
    std::string role;     // body/title/table/header/footer...
    // 内部 SourceMap: 逻辑 Unicode 码点 -> OOXML w:t 字符位置
};
struct Issue {
    std::string id;
    std::string category;
    std::string severity;      // error/warning/suggestion
    SourceAnchor anchor;
    std::string original;
    std::string suggestion;
    std::string explanation;
    std::string sourceKind;    // rule/model/consistency
    std::string sourceId;
    std::string sourceVersion;
    std::string evidence;
    bool safeToOfferApply;
};
class IDocumentReader;
class IRuleChecker;
class IConsistencyChecker;
class ICscBackend;
class IReviewExporter;
```

**实施注意**：Qt `QString` 使用 UTF-16 码元索引，UTF-8 使用字节索引，Word 的 `w:t` 还涉及多个 Run。必须实现显示/模型/Word 的双向 offset map，不得混用偏移单位。

---

## 3. P0 — 环境探测、双架构工程骨架、最小 CLI

**目标**：先得到真实可编译、可运行、可测试的最小应用，探明所有平台约束。

### P0.1 环境探测脚本

创建 `scripts/probe_system.sh`，输出 `docs/system-profile-<arch>.txt`，包含：

```bash
uname -m
uname -r
cat /etc/os-release
lscpu
awk '/^Features/{print;exit}' /proc/cpuinfo
ldd --version | head -1
getconf GNU_LIBC_VERSION || true
gcc --version | head -1
g++ --version | head -1
cmake --version | head -1
qmake -v || true
pkg-config --modversion Qt5Core Qt5Widgets 2>/dev/null || true
dpkg --print-architecture 2>/dev/null || true
free -h
```

要求脚本出错不会清理系统、不执行 `sudo` 或升级，不把机器专有/敏感信息主动上传。`aarch64`/`arm64` 与 `x86_64`/`amd64` 的命名关系要在脚本中正确映射。

### P0.2 初始化编译目标

生成 CMake targets：

- `proofreader-core`：静态或共享核心库（含 QtCore）。
- `proofreader-cli`：无图形环境可运行，先实现 `--version`、`doctor`、`check` 的命令框架。
- `proofreader-gui`：Qt 5 Widgets 主窗口，状态栏显示架构和规则模式。
- `proofreader-tests`：CTest 可执行单元测试。

统一选项：

```text
PROOF_WITH_ONNX=OFF       # P0 默认关闭，P5 之后才默认自动探测
PROOF_WITH_HUNSPELL=ON    # 依赖不存在可显式 OFF，同时在报告中标明缺功能
PROOF_BUILD_GUI=ON
PROOF_BUILD_TESTS=ON
PROOF_BUNDLE_QT=OFF
```

**不得默认设置** `-march=native`、`-mcpu=native`、AVX2、AVX512、ARM dotprod、I8MM。D2000 的通用构建采用保守的 ARMv8-A/ASIMD 兼容参数，特殊优化由真实 `/proc/cpuinfo` 与实测决定。

### P0.3 可执行命令（在目标机器或匹配 sysroot 上运行）

```bash
bash scripts/probe_system.sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release \
  -DPROOF_WITH_ONNX=OFF -DPROOF_BUILD_TESTS=ON
cmake --build build/release --parallel 4
ctest --test-dir build/release --output-on-failure
./build/release/proofreader-cli --version
./build/release/proofreader-cli doctor
```

若 Qt/Zip/XML 开发包缺失，先列出准确包名和离线依赖清单；允许在已有包管理环境中经用户授权安装，**不能**自动联网修改系统。

### P0 验收门禁

- [ ] CMake 在当前机器成功生成，CLI 与 GUI 真实编译成功。
- [ ] Qt 中文显示/输入及本地文件选择对话框正常（GUI 主机验收）。
- [ ] CTest 可运行至少 5 个真正的基础测试（UTF-8、中文标点、空文本、配置和规则模式）。
- [ ] 在两种目标架构分别记录 ABI、glibc、CPU Features；未拥有的目标机标 `BLOCKED`。
- [ ] 建立 `docs/IMPLEMENTATION_STATUS.md` 和 `docs/TEST_REPORT.md`。

---

## 4. P1 — DOCX/TXT 文档引擎及可靠位置映射

**目标**：对公文进行只读、安全、可定位的解析。先不提供任意文本回写。

### P1.1 解析路径

1. TXT：BOM 探测（UTF-8/UTF-16）；默认 UTF-8；无法确认的编码需要明确提示，而不是强行乱码导入。
2. DOCX：以 ZIP/OOXML 读取 `word/document.xml`、`word/_rels/document.xml.rels`、`word/styles.xml`、编号、表格、页眉/页脚等可选部件。
3. 解析标题、正文、段落、表格单元格、文本节点和相关样式，创建 `DocumentSnapshot` 与 `TextBlock`。
4. 为每个逻辑字符建立 **Run/`w:t` → Unicode 码点**映射，跨 Run 的一个词也能定位。
5. 受保护区域（修订记录、域代码、脚注引用、图形/文本框、超链接复杂节点、公式等）应标为 `readOnly/unsupportedForPatch`；可以给检测报告，但第一版不要盲目改写。
6. `.docm`、加密文档、存在数字签名的文档或者不确定的复杂结构，首版只读或明确拒绝写回，给用户清晰原因。

### P1.2 必须创建的 DOCX 样例

- `simple.docx`：中文正文、标题与日期。
- `cross_run_typo.docx`：错词的两个字符分属不同 `w:r/w:t`。
- `table_nested.docx`：表格、嵌套表格、合并单元格。
- `mixed_unicode.docx`：汉字、英文、非 BMP 字符、全角符号。
- `header_footer.docx`：页眉页脚、附件说明。
- `image_links.docx`：图片、超链接、未修改附件。
- `tracked_changes.docx`：修订痕迹。
- `broken_archive.docx`：损坏 ZIP/XML。

如仓库没有合法样例，可在测试生成器里程序化生成 OOXML 测试夹具；不得使用有保密内容的真实文档。

### P1.3 安全防护

- 文件上限、成员数量上限、累计解压大小上限、压缩比上限均配置化；默认保护阈值可以从：输入 50MB、解压 200MB、5000 成员起步，再用大型文档测试调整。
- 禁止 ZIP 路径穿越、XML 外部实体、网络解析、加载指向外部资源的关系目标；仅处理本地受信范围内 ZIP 部件。
- 错误返回结构化错误码，不崩溃、不覆盖原文。

### P1.4 CLI 交付

```bash
./build/release/proofreader-cli inspect tests/fixtures/simple.docx --json
./build/release/proofreader-cli inspect tests/fixtures/cross_run_typo.docx --json
```

### P1 验收门禁

- [ ] 所有样例可正常解析或给出预期安全失败。
- [ ] 可用码点位置定位跨 Run 问题，显示高亮与原文一致。
- [ ] TXT 与 DOCX 同等文本内容采用同一逻辑校审路径。
- [ ] 未支持结构必须显示“只读/无法安全回写”，不可悄悄丢失内容。
- [ ] 仅 `inspect` 不产生任何修改后的 DOCX。

---

## 5. P2 — 规则引擎、英文拼写、公文规范与一致性

**目标**：没有任何 AI 权重，也可以完成一套有实际价值的公文校审。

### P2.1 规则格式和加载

使用内置 JSON，规则必须具有可追溯元信息；无效规则不得导致全软件崩溃。

```json
{
  "rule_id": "PUNCT.DUPLICATE_COMMA",
  "version": "1.0.0",
  "category": "punctuation",
  "severity": "error",
  "document_types": ["all"],
  "scope": ["body", "title", "table"],
  "detector": "duplicate-chinese-comma",
  "source_type": "product-rule",
  "source_title": "内部标点规则",
  "source_clause": "",
  "effective_from": "2026-11-07",
  "effective_to": null,
  "autofix_safe": false,
  "enabled": true
}
```

规则引擎要支持按文种、部门、用户词典、规则组启停；不同来源规则冲突时提示而不是盲目覆盖。`autofix_safe` 默认 false，仅在有单元测试和验证后才可为 true，且仍需用户主动接受修改。

### P2.2 第一期规则列表（按顺序实现）

| 任务号 | 检测器 | 样例 | 防误报要求 |
|---|---|---|---|
| R01 | 连续异常标点 | `研究，，决定` | 引号和省略号特殊处理 |
| R02 | 成对符号 | `（…】` | 书名号、引用层级例外 |
| R03 | 重复字词 | `进行进行研究` | `天天`、`人人`等合法叠词保护 |
| R04 | 空白与全半角 | 标题异常空格 | 文号、英文名称例外 |
| R05 | 日期表达 | 不合理日期、同一日期不同形式 | 不能将不同年度硬判错误 |
| R06 | 标题编号 | `一、`后直接出现`三、` | 不同章节的编号作用域 |
| R07 | 附件引用 | 正文提及附件但缺少对应附件名 | 标题和附件说明区分 |
| R08 | 公文结构 | 文种模板适用字段缺失 | 通知/请示/报告/函分开处理 |
| R09 | 专名词典 | 机构名称、全称/简称、旧称 | 词典有效期与历史语境 |
| R10 | 英文 typo | 常见英文拼写错误 | 人名缩写/URL/专业词白名单 |
| R11 | 数字与单位 | 同一个指标数值不一致 | 不同时间/指标口径不能直接判错 |
| R12 | 名称一致性 | 同机构前后两种不规范名称 | 合法别名不算错误 |

先实现 **R01–R06、R09–R10**，测试稳定后再实现 R07–R08、R11–R12。每类测试包含正例、困难负例、带引用语样例。

### P2.3 公文规则依据

- 《党政机关公文格式》GB/T 9704—2012（官方当前标记“现行”，2025-05-30复审继续有效）。
- 《标点符号用法》GB/T 15834—2011。
- 《出版物上数字用法》GB/T 15835—2011：仅作适用范围合适的数字规则参考，**不能机械套用于所有公文表达**。
- 党政机关公文处理相关制度及地方/部门规则：须验证版本、有效期和适用对象后才能编为“规范性错误”。

具体国家标准的规则需记录精确条款和适用例外；拿不到标准全文或没有核验依据时，只能作为**内部启发式提示**，不能伪称“违反国标第 X 条”。

### P2.4 实体和数字一致性算法

抽取以下对象，并在一份文档范围内建立索引：

```text
EntityMention = (canonical_name, surface_form, kind, source_span, context)
NumericFact   = (entity, attribute, period, scope, unit, value, source_span)
DateMention   = (date, date_role, source_span)
```

- `NumericFact` 只有在 **主体、指标、期间、统计口径、单位可比**时才提示疑似冲突。
- 无法确定口径则标记 `warning/review_required`，不能写“数字错误”。
- 机构名称需区分现行名称、历史名称、简称、合同/法规原文引用和用户保护词。
- 可用 Trie/Aho-Corasick 批量找词，避免每个词典条目全文单独扫描。

### P2.5 英文 typo

接入 Hunspell 或兼容的离线检测器，首版支持：单词拼写检测、候选列表、忽略全部、用户词典；保护 URL、文件路径、产品编码、首字母缩写、混合字母数字的编号。

### P2.6 CLI 交付

```bash
./build/release/proofreader-cli check tests/fixtures/simple.docx \
  --mode rules --format json --output /tmp/proofreader-report.json
./build/release/proofreader-cli check tests/fixtures/simple.docx \
  --mode rules --format html --output /tmp/proofreader-report.html
```

### P2 验收门禁

- [ ] 不存在模型目录、不安装 ONNX Runtime 时，规则模式仍能运行。
- [ ] 每项问题返回：`类别 / 原文位置 / 原文 / 建议 / 依据 / 严重程度 / 规则版本`。
- [ ] 内置规则至少 30 个有意义的正负测试样例，不能只用理想正确案例。
- [ ] 文档级一致性冲突默认不自动修改。
- [ ] CLI JSON/HTML 可重现、结构完整，无网络请求。

---

## 6. P3 — Qt 桌面软件、结果展示与安全导出

**目标**：交付可直接在 D2000 和 x86_64 桌面使用的 **规则版 MVP**。

### P3.1 GUI 行为

主窗口最少包含：

- 工具区：`打开文档`、`快速校审`、`全面校审`（模型未安装则禁用并说明）、`取消`、`导出报告`、`导出已确认修改副本`。
- 中央：只读公文预览，保留段落/表格层级，点击问题滚动到定位处并高亮。
- 右侧：按错字、标点、公文规范、术语、数字一致性和英文拼写筛选的问题列表。
- 问题卡片：原文、建议、错误解释、规则/模型版本、规范来源（有则展示）、`接受/忽略/加入词典`。
- 状态栏：架构、校审模式、进度、模型状态、耗时与误差说明。

长任务在工作线程中运行；线程与主 UI 的连接使用 Qt signals/slots，不得从 worker 直接更新 QWidget。支持取消，GUI 不能因读取 DOCX 或模型推理冻结。

### P3.2 安全接受与 DOCX 修改

以 **保留原文、保留格式** 为第一要求。

1. 所有校审默认只读，用户逐条确认后形成审阅动作列表 `ReviewDecision`。
2. 任何回写前验证：文档初始 SHA256、对应逻辑位置的原文、源 XML 节点及样式信息仍匹配。
3. **V1 允许写回的最小安全集合**：确定性替换、位置完全位于单个普通 `w:t` 文本节点、无域/修订/复杂结构干扰。对跨 Run 问题**可以定位/给建议，但暂不允许自动写回**；在界面清晰提示“请在办公软件中人工修改”。
4. 后续才扩展跨 Run 回写；须新增样式策略（保留首字符 Run 样式还是逐 Run 分配），并通过视觉+结构回归测试后启用。
5. 修改目标必须是新的输出路径，禁止覆盖源文件；生成临时文件、校验 ZIP/OOXML、再原子重命名到用户选择的新文件名。
6. 若输出文档已存在，则明确提醒，不自动覆盖；未经允许不得清理任何现有用户文档。
7. 对修改之外的部件比较其**解压后内容哈希**；ZIP 整包字节不同不代表文档内容变化。不能承诺输出 ZIP 与原 ZIP 字节级相同。
8. 如果原文带数字签名、宏等复杂构件，则首版禁止写回或明确标为报告模式。

### P3.3 报告格式

统一 `issue-schema-v1.json`，每项包括：

```json
{
  "issue_id": "a1b2:block-17:8-10:PUNCT.DUPLICATE_COMMA",
  "category": "punctuation",
  "severity": "error",
  "source": "rule",
  "source_id": "PUNCT.DUPLICATE_COMMA",
  "source_version": "1.0.0",
  "anchor": {"part": "word/document.xml", "block_id": "block-17", "start_cp": 8, "end_cp": 10},
  "original": "，，",
  "suggestion": "，",
  "explanation": "连续出现两个中文逗号",
  "evidence": "内部明确规则",
  "review_state": "pending",
  "apply_supported": true
}
```

在报告头部附：文件哈希、规则包版本、模型包版本（无则 null）、运行模式、时间、软件版本、平台架构、未检查的结构/例外、检查范围。所有 HTML 文本正确转义，避免文档原文注入报告脚本。

### P3 验收门禁

- [ ] ARM64 与 x86_64 上都可启动 GUI（无真机仍标 BLOCKED）。
- [ ] 用户能打开 DOCX、执行规则检查、定位问题、接受/忽略、生成报告。
- [ ] 仅经确认且安全可写的问题能生成 DOCX **副本**，原文件字节不变。
- [ ] 带图片/表格/页眉页脚/Run 样式的未修改内容无意外丢失。
- [ ] 跨 Run 错字能定位但不会被危险地强制回写。
- [ ] 长文档审查时 UI 响应正常、可取消且不产生半成品覆盖。

---

## 7. P4 — 校审数据集与中文纠错模型实验（开发机进行）

**重要**：这是研发/基准阶段，不代表自动引入 1B+ 生成式大语言模型。

### P4.1 候选路线（必须做定量比较）

| 编号 | 模型/算法 | 角色 | 说明 |
|---|---|---|---|
| B0 | 规则 + 错字词典 + 混淆集 | 无模型基线 | 最轻、最快 |
| B1 | MacBERT4CSC（完整模型） | 精度对照 | 不默认进入发布包 |
| B2 | 4～6层轻量 CSC 编码器 | 优先部署候选 | 需要训练/蒸馏与验证 |
| B3 | 混淆集候选生成 + 轻量排序器 | 性能备选 | 当 B2 太慢时采用 |

不得仅依据参数量或模型发布时间判断质量与速度；尤其 D2000 不可假设支持 Dot Product/I8MM 指令。

### P4.2 训练/评估流程

1. 建立合法可用的公共中文纠错数据集，核对许可；真实公文只使用获得授权且完成脱敏的数据。
2. 建立**文档级分组**训练/验证/测试集，避免同一份文档的相似句跨集合泄漏。
3. 标注：`原句 / 错误字符位置 / 修正字符 / 错误类别 / 是否应保护 / 证据`。
4. 包含大量正常句和困难负样本：机构名称、专有名词、法条引用、历史旧称、年度数据、合法叠词、专业术语。
5. 分别计算检测 Precision/Recall/F1、改正 Precision/Recall/F1、每千字误报、正常句误报率。
6. 提供 `model_card.md`：来源、许可、训练集、验证集、适用范围、局限、校准方式。
7. 训练与转换脚本置于 `tools/model_export/`；依赖 `requirements-dev.txt`，不得打入最终软件。

### P4.3 ONNX 导出与推理约束

- 使用固定的 tokenizer、vocab、max token 长度（建议首先测试 64、128、192）、OPSET 与模型 checksum。
- 对 FP32、动态 INT8、静态 INT8（仅符合量化要求才试）逐一验证输出精度和速度。
- 对无错误句保持不修改；保护专名、数字、文号、法条及引用区域。
- 纠错从模型输出提取 **位置 + 候选字符/词 + 可校准分数**，再经过原文锚点验证，绝不直接整段替换。
- 模型不支持某些 ARM 指令/ONNX 算子时保留 fallback，不得让产品核心功能受影响。

### P4.4 实际选型门禁

设定 **发布候选模型**必须同时满足：

- 在真实公文测试集上，高置信度修改建议的 Precision **初始目标 ≥ 90%**（需报告样本量、置信区间；未达标就仅作人工提示/不发布该模型）。
- D2000 上 3000 字全面 CSC 校审尽量 **≤30 秒**；**>60 秒**触发更小模型/候选排序路线复评；这些均为设计门槛，不能写成已实现。
- 峰值进程 RSS 目标 **<1.5GB**；用户 16GB 总内存不代表可无限占用。
- FP32/INT8 **同一测试集**对比，INT8 没有优势就不强求。

模型无法取得、权重许可不清或真机不可用时，本阶段输出 `BLOCKED` 与复现脚本，**规则版仍视为可独立交付的 MVP**。

---

## 8. P5 — ONNX 原生推理模块、缓存与降级

### P5.1 模型包独立管理

程序只依赖 `ICscBackend`，实现：

- `NullCscBackend`：不加载模型，不制造虚假的错字结果。
- `OnnxCscBackend`：按 `ModelManifest` 加载本地 ONNX/ORT，执行 CPU 推理。

模型包目录示例：

```text
model-packs/csc-small-0.1/
├── manifest.json
├── model.onnx                 # 或符合部署引擎要求的 model.ort
├── vocab.txt / tokenizer.json
├── model_card.md
├── LICENSE
└── SHA256SUMS
```

`manifest.json` 至少包含 `id/version/runtime/format/opset/max_tokens/input_names/output_names/tokenizer_type/normalization/sha256`。启动时校验校审算法/模型与 tokenizer 的兼容性、哈希，失败显示原因并自动回退规则模式。

### P5.2 CPU 推理调度

- ONNX Runtime `intra_op_num_threads` 测试 1/2/4/6/8；默认保守配置（建议2～4），性能最优值按 CPU profile 选择。
- `inter_op_num_threads` 初始1，防止与 Qt 线程池竞争。
- Batch 采用相似句长分桶，不把所有短句 pad 到最大长度。
- 优先按自然句切分，长度以 **tokenizer token 数**计，长句使用带重叠的窗口，推理输出映射回原文字符位置。
- 异步任务支持取消、进度、超时、异常恢复；不能在 GUI 线程推理。
- 对 `(段落内容哈希, 模型版本, tokenizer版本, 词典版本, 配置版本)` 进行增量缓存；用户修改一段后只重审该段和受影响的邻域。
- 若是“快速模式的疑似片段复核”，明确显示其**非全文语义审查**属性。
- 模型输出和规则冲突时不自动覆盖，应合并证据或交给人工判断。

### P5.3 ONNX Runtime 发行瘦身

1. 优先用完整运行库验证模型和 CPU 功能。
2. 模型固定后，根据 ONNX Runtime 官方工具生成需要的算子配置。
3. 用 `--include_ops_by_config` 精简构建；如采用 `minimal build`，必须核对 **模型格式、可用 API 和运行算子**，不可简单拿普通 ONNX 当作最小运行时支持的模型。
4. 在 ARM64 和 x86_64 **分别**编译对应 `libonnxruntime.so`；不得拷贝 x86 库到 ARM 包。
5. `ldd`、`readelf -V` 检查运行时对旧版 glibc 的依赖，杜绝升级用户系统 glibc 的建议。

### P5 验收门禁

- [ ] 无模型/坏模型/格式不匹配/加载失败均可回退规则模式，不崩溃。
- [ ] ARM 和 x86 在相同模型与输入上给出逻辑等价的候选结果（允许浮点微差，比较容差写入测试）。
- [ ] 长文本能分块处理、可取消、有进度与缓存命中统计。
- [ ] 性能报告列出 FP32/INT8、线程数、batch、长短句的实际指标。
- [ ] UI 明确区分“规则检查/中文模型全文校审/疑似片段复核”。

---

## 9. P6 — 双架构离线构建、打包与安装验证

### P6.1 平台矩阵

| 平台 | 架构 | 目标包 | 验收 |
|---|---|---|---|
| 银河麒麟桌面 V10 + 飞腾 D2000 | `aarch64` / deb `arm64` | `.deb` + `.tar.gz` | **必须** |
| 银河麒麟桌面 x86 64位 | `x86_64` / deb `amd64` | `.deb` + `.tar.gz` | **必须** |
| Ubuntu x86_64 | `x86_64` | `.deb` 或 `.tar.gz` | 验证版 |
| 统信 UOS x86_64 | `x86_64` | `.deb` | 条件允许时验证 |
| Windows x64 | `x86_64` | `.exe` / installer | 后续扩展 |

银河麒麟发行版本号与 Qt/GLIBC 实际情况需要 P0 真机确认，不能仅凭“V10”猜测所有设备库版本一致。首选 **目标系统原生编译**，跨平台自动化可在得到完整 sysroot 后增加交叉编译。

### P6.2 统一构建入口

实现实际可用的：

```bash
# 当前 Linux 主机原生 Release 编译
bash scripts/build_native.sh --release --with-gui --without-onnx

# 验证模型模式（需模型/ORT已准备）
bash scripts/build_native.sh --release --with-gui --with-onnx

# CTest + 核心 fixture 回归
ctest --test-dir build/release --output-on-failure

# 生成当前架构的安装包及 checksum
bash scripts/package_native.sh
```

上述脚本选项是**本计划要求实现的 CLI**，不是现成命令；OpenCode 应实现参数解析和失败诊断。

### P6.3 部署策略

- `.deb` 声明明确的系统依赖；`.tar.gz` 便携包包含启动脚本与运行库扫描工具。两者分别验证。
- Qt 插件目录、XCB 平台插件、中文输入法与字体需要测试；可优先复用同版系统 Qt 动态库，但不能混装不同 Qt ABI 的插件。
- 应用包、模型包、规则包分离发布，例如：

```text
proofreader_0.1.0_arm64_kylin-v10.deb
proofreader_0.1.0_amd64_linux.deb
proofreader_0.1.0_aarch64_portable.tar.gz
proofreader_0.1.0_x86_64_portable.tar.gz
proofreader-rules_0.1.0.zip
proofreader-model-csc-small_0.1.0.tar.gz
SHA256SUMS
```

- 输出 `docs/PACKAGING.md`：离线依赖清单、安装、卸载、升级、迁移规则包、校验 SHA256、常见 glibc/Qt 错误诊断。
- 检查第三方许可证：Qt、libzip/XML、Hunspell、ONNX Runtime、词典和模型权重分别列出许可及再分发条件；不要把下载来源不明或许可不允许的权重打包。
- 开发阶段网络依赖仅在开发机且经用户允许执行；最终用户安装、运行、校审全程禁联网。

### P6 验收门禁

- [ ] 在 D2000 麒麟 ARM64 上**真实离线安装、启动、导入 DOCX、校审、导出**。
- [ ] 在 x86_64 Linux 上执行相同用例，结果语义一致。
- [ ] `file` 输出正确 ELF 架构，`ldd` 没有 `not found`，没有 `Illegal instruction` 或 Qt 插件失败。
- [ ] 不要求安装 Python/PyTorch，不要求管理员升级 glibc。
- [ ] 包体积明确记录；目标规则版尽量 <150MB（可复用系统 Qt 时），含小模型尽量 <200～300MB，均以实测为准。
- [ ] 发布包带 `SHA256SUMS`、第三方许可清单和离线使用手册。

---

## 10. P7 — 质量、安全、性能和最终发布验收

### P7.1 质量测试矩阵

| 维度 | 测试 | 必须输出 |
|---|---|---|
| 规则正确性 | 各规则正例、负例、边界样例 | 测试通过率与误报用例 |
| 字符定位 | UTF8/UTF16/码点、跨 Run、表格 | Golden 文件对比 |
| 校审质量 | 字符级与句级 Precision/Recall/F1 | 数据集版本/样本量 |
| 无错句误报 | 正确公文、专名、合法数字、引用 | 每千字误报数、正常句误报率 |
| 模型性能 | FP32/INT8、不同 batch/线程 | p50/p95、峰值 RSS、吞吐 |
| 文档保真 | 读取/不修改/修改副本 | 未修改 ZIP 部件内容哈希 |
| 软件健壮性 | 乱码、压缩包炸弹、损坏 XML、空文档 | 无崩溃、无原件破坏 |
| UI 性能 | 取消、拖拽、并发打开、长文档 | 界面响应、正确异常处理 |
| 全离线 | 断网安装/启动/校审/导出 | 实际验证记录 |
| 跨平台 | D2000 ARM 与 x86 同数据 | 结果差异报告 |

### P7.2 第一版验收目标（**目标而非保证值**）

- `3000 字规则校审`：争取 ≤3 秒（要单独记录文件解析耗时）；低端 ARM 性能不达标需提交优化记录。
- `3000 字中文 CSC 模型全文校审`：争取 ≤30 秒，>60 秒必须复评默认模型是否合适。
- `规则版常驻内存`：尽量 <300MB；`模型激活后峰值 RSS`：尽量 <1.5GB。
- `无模型规则版安装包`：尽量 <150MB；`轻量模型完整版`：尽量 <200～300MB。
- `模型高置信纠错 Precision`：初始门槛 ≥90%（只能基于真实标注测试集给结论）；不达标则仅作低风险人工参考。
- **强制绝对要求**：无联网、原文件不被覆盖、所有风险替换需确认、损坏文档不能导致丢失文件。

### P7.3 ARM 真机 benchmark 命令（由 OpenCode 实现）

```bash
./build/release/proofreader-cli bench \
  --corpus tests/perf/corpus-3000 \
  --mode rules \
  --output docs/benchmark-arm-rules.csv

./build/release/proofreader-cli bench \
  --corpus tests/perf/corpus-3000 \
  --mode csc \
  --model model-packs/csc-small-0.1 \
  --threads 1,2,4,6,8 \
  --batch 1,4,8 \
  --output docs/benchmark-arm-csc.csv
```

CSV 字段至少：`timestamp,arch,cpu,os,glibc,mode,model_version,model_sha256,quant_type,threads,batch,input_chars,input_tokens,parse_ms,rule_ms,infer_ms,total_ms,p50_ms,p95_ms,peak_rss_mb,issues_count`。准确率数据另有明确 gold 标注时才填，不从推理输出自己计算所谓“准确率”。

### P7.4 完整最终验收清单

- [ ] 真实 D2000 / 麒麟 ARM64 上可离线安装、使用与卸载。
- [ ] x86_64 Linux 上完整等价功能，二者原生编译无架构指令错误。
- [ ] 不依赖任何模型也能完成公文规则校审、英文 typo 和文档级一致性检查。
- [ ] 可选中文纠错模型正常加载/卸载/故障回退；模型效果和性能均有实测报告。
- [ ] 原文 SHA256 始终不变，确认修改只输出新 DOCX 副本。
- [ ] 跨 Run 错字能检测与定位，未实现安全回写的结构不可危险修改。
- [ ] 规则依据、版本、文种范围、有效日期可追溯，未核实规则不冒充国标条款。
- [ ] 畸形 DOCX、加密/签名文件、复杂修订文档安全处理。
- [ ] 离线安装包及校验文件、许可证清单、测试报告、已知限制齐全。

---

## 11. 故障处理决策树（OpenCode 必须遵循）

| 故障 | 首选策略 | 不能采取的策略 |
|---|---|---|
| D2000 上 ONNX 依赖失败 | 按目标系统 ABI 原生编译 ORT；暂回退规则模式 | 强迫系统升级 glibc |
| ARM INT8 比 FP32 慢 | 保留实测更快方案、试更小模型 | 以“INT8 理论快”覆盖实测 |
| 模型误报专有名词 | 增加保护词典、阈值校准、困难负样本 | 自动改名、自动改数字 |
| DOCX 跨 Run 难以安全替换 | 检测定位+报告、禁用自动回写 | 拼接文本后整体重写所有 Run |
| Qt GUI 在麒麟报插件错 | 检查 Qt ABI / XCB / 插件路径并原生构建 | 直接复制另一发行版 Qt 插件 |
| 无飞腾真机 | 当前架构先完成逻辑与回归测试，ARM 标 BLOCKED | 宣称“已兼容 ARM” |
| 无公开模型权重/许可限制 | 完成规则版 MVP，保留模型接口并标 BLOCKED | 伪造模型结果、随意重分发 |
| 公文规范难以确定 | 降级为建议+明确来源待核实 | 编造标准条款或政策解释 |

---

## 12. OpenCode 的阶段执行清单（可以按此逐项打勾）

### Sprint A — 必须先完成：可运行的规则版

- [ ] P0.1 环境调查和 `scripts/probe_system.sh`。
- [ ] P0.2 CMake、Qt5 Widgets、CLI、CTest、README。
- [ ] P1.1 DOCX/TXT 解析与 Unicode/OOXML source map。
- [ ] P1.2 文档安全边界、fixtures、跨 Run 定位测试。
- [ ] P2.1 规则 Schema、规则包加载、规则开关和日志。
- [ ] P2.2 标点/重复词/编号/日期等基础检查。
- [ ] P2.3 公文结构规则、术语库、英文 typo、一致性。
- [ ] P3.1 Qt GUI、后台校审、定位与审阅状态。
- [ ] P3.2 JSON/HTML 报告、仅单 `w:t` 安全回写、DOCX 副本。
- [ ] 在当前系统上 CTest 全通过并提供测试记录。

### Sprint B — 以实验数据决定是否入包的 AI 增强

- [ ] P4.1 构建合法训练/评测集与无错句负样本。
- [ ] P4.2 导出 B1 基线 ONNX 并验证结果。
- [ ] P4.3 训练或取得有许可的 B2/B3 轻量候选。
- [ ] P4.4 D2000 FP32/INT8 性能与质量对比，选部署模型。
- [ ] P5.1 模型清单、校验、OnnxCscBackend、NullCscBackend。
- [ ] P5.2 推理线程、缓存、取消、降级、精简 ORT。

### Sprint C — 跨架构交付和发布

- [ ] P6.1 ARM64 原生 `.deb` / portable。
- [ ] P6.2 x86_64 原生 `.deb` / portable。
- [ ] P6.3 断网安装、glibc / Qt ABI、许可证验证。
- [ ] P7.1 安全、回归、性能、准确性测试。
- [ ] P7.2 发布文档及已知限制。

---

## 13. 建议的里程碑提交方式与进度模板

建议 Git commit 描述：

```text
feat(scaffold): initialize Qt5 CMake CLI and system probe
feat(document): add safe OOXML reader and unicode source map
feat(rules): add punctuation and official-document validation
feat(ui): add interactive review workspace
feat(export): add copy-only DOCX patch transaction
feat(model): add optional ONNX CSC backend with fallback
build(linux): package aarch64 and x86_64 offline builds
test(release): add offline and D2000 acceptance reports
```

`docs/IMPLEMENTATION_STATUS.md` 必须采用可机器识别的简洁格式：

```markdown
# Implementation Status

- Stage: P1
- Platform: x86_64 / Ubuntu XX.XX (actual output)
- Commit: <actual git hash>
- Date: <actual date>
- State: PASS | FAIL | BLOCKED | IN_PROGRESS

## Completed
- [x] ...

## Build & Tests
- Command: cmake ...
- Result: PASS (n/n)

## Blockers
- ARM64 D2000 runtime test: BLOCKED (no device)

## Next Actions
1. Implement ...
2. Add tests for ...
```

每个阶段若失败，必须先修复或把不可用外部条件明确标 `BLOCKED`，不把失败的断言/测试注释掉以通过门禁。

---

## 14. 一键交给 OpenCode 的主任务提示词

将本文件放在项目根目录，推荐文件名 `IMPLEMENTATION_PLAN.md`。然后在 OpenCode 的仓库会话中发送下面这段：

```text
请阅读项目根目录的 IMPLEMENTATION_PLAN.md，并将其作为本项目的实施总计划。

你不是在写方案，而是按计划直接开发可运行的软件。

执行规则：
1. 先检查已有仓库和主机环境，不覆盖已有工作。
2. 建立 docs/IMPLEMENTATION_STATUS.md，列出 P0-P7 的当前状态。
3. 首先执行 P0-P3：构建 Qt5/C++17 跨架构工程、DOCX/TXT 解析、正式公文规则引擎、英文拼写、校审 GUI、JSON/HTML 报告与安全 DOCX 副本。
4. 每完成一个阶段，必须实际构建、运行测试并记录准确结果，若失败则修复，不允许伪造测试通过。
5. 完成规则版 MVP 后，再推进 P4-P5 模型实验；模型不是基础软件的强依赖。
6. 同一源码兼容银河麒麟 ARM64（飞腾 D2000）与 Linux x86_64，分别构建；不能在非 ARM 机器上声称已完成 ARM 真机验收。
7. 所有校审默认本地离线，保留原文，不允许静默修改。
8. 若缺失依赖/设备/数据，保留可执行的已有成果、明确 BLOCKED 与复现步骤，继续处理不依赖该条件的任务。

现在开始 P0：检查环境、生成最小 CMake/Qt5 项目、创建 CLI/GUI 和 CTest，再继续 P1。请在每个阶段结束时提供提交内容、测试结果和下一阶段任务。
```

如果 OpenCode 已有计划执行机制/任务列表，可以据本文件创建任务，但**不依赖特定 OpenCode 插件、子代理或不稳定的命令扩展**；按普通仓库文件和终端命令也能完整执行。

---

## 15. 开发参考资料（版本锁定前需再次核对）

- 飞腾 D2000 官方产品与 ARMv8/ASIMD 规格：https://www.phytium.com.cn/homepage/production/1/
- 飞腾 D2000 数据手册（官方）：https://www.phytium.com.cn/media/page/document/2022/07/22/飞腾腾锐D2000系列处理器数据手册.pdf
- ONNX Runtime 官方构建说明：https://onnxruntime.ai/docs/build/inferencing.html
- ONNX Runtime 裁剪构建：https://onnxruntime.ai/docs/build/custom.html
- ONNX Runtime Reduced Operators（官方源码说明）：https://github.com/microsoft/onnxruntime/blob/main/docs/Reduced_Operator_Kernel_build.md
- ONNX Runtime 量化评估：https://onnxruntime.ai/docs/performance/model-optimizations/quantization.html
- Qt 平台支持：https://www.qt.io/development/qt-framework/platforms
- pycorrector / MacBERT4CSC 参考实现：https://github.com/shibing624/pycorrector
- Hunspell：https://github.com/hunspell/hunspell
- 《党政机关公文格式》GB/T 9704—2012 官方标准页：https://openstd.samr.gov.cn/bzgk/std/newGbInfo?hcno=F3CC9BEF482524C895FDA7A08BB4A70E

> **终极交付标准**：能够把同一套代码交给 OpenCode 按本计划一步步落地，在飞腾 D2000 / 银河麒麟 ARM64 和 Intel/AMD Linux x86_64 两个平台分别编译和离线运行；规则版不依赖模型即可实际校审公文；模型只是有真实精度/性能证据后才纳入的增强功能；校审结果必须可复核，原件始终安全。
