# 公文智能校审系统（Proofreader）项目全景总结（v0.8.0）

## 1. 项目概述与核心定位

**公文智能校审系统（Proofreader）** 是一套面向党政机关、企事业单位严肃办公场景打造的**轻量级、100% 纯离线公文（`.docx` / `.txt`）校对辅助与定稿生成系统**。系统基于现代 **C++17 + Qt 5 Widgets** 构建，不依赖 Python 运行时、显卡（GPU）或任何外部网络服务，兼顾 `x86_64` Linux 与国产信创飞腾腾锐 D2000（`aarch64`）双架构部署需求。

### 四条工程与安全红线
1. **100% 离线零外发**：客户端运行期零网络请求、零遥测埋点、零云端接口调用；所有规则库、词典与轻量模型包均在本地加载并经 SHA-256 完整性校验。
2. **源文档绝对只读**：采用 `libzip` 只读打开与 11 步原子事务导出机制，任何审阅与回写操作**只生成全新干净副本**（如 `_校订.docx` / `_校订.txt`），并前后比对源文件 SHA-256 确保原件零字节改动。
3. **受控双轨纠错（绝不盲目整段改写）**：严格区分**自动更正项**（`FixKind::Replace` 字面替换 / `FixKind::Delete` 字面删除）与**人工核阅提示项**（`FixKind::ReviewOnly`），彻底杜绝把说明性提示语误写入正文；轻量模型仅输出字符级候选建议并默认交人工逐条确认。
4. **工程诚实性原则**：采用保守编译参数（禁用 `-march=native` / AVX2 / DotProd / I8MM 以保障跨微架构兼容）；所有精度、延迟与内存指标均以可复现工具实测为准，未验证环境（如飞腾 D2000 真机、真实公文金标集）一律如实标注边界，绝不伪造数据。

---

## 2. 版本演进脉络（v0.1 → v0.8.0）

| 版本阶段 | 核心里程碑与能力跃迁 |
|---|---|
| **v0.1.0 – v0.2.0** | 完成 C++17 / Qt5 工程底座、安全只读 DOCX/TXT 解析与 Unicode 码点级 `SourceMap`、R01–R12 公文基础与全文一致性规则、JSON/HTML 离线报告、11 步安全 DOCX 副本写回事务及长文档线性索引性能优化（5 万字毫秒级）。 |
| **v0.3.0** | 全链路配置解析（`AppConfig`）、国务院 25+ 组成部门及历史机构改革专名词典扩充、HTML 报告可视化摘要卡片、GUI 拖拽导入与分级着色。 |
| **v0.4.0** | 新增 R13 本地中文错别字/漏字/否定失当/赘余 Aho-Corasick 引擎（100+ 词条与边界守卫）；实装主窗口**实时修改后定稿预览**、一键全部接受/撤销、专名词典管理器、规则启停/导入面板、目录级批量校审队列及模型配置向导。 |
| **v0.5.0** | 商业化双轨校审重构：引入 `FixKind`（`Replace` / `Delete` / `ReviewOnly`）与 `advisoryHint` 彻底隔离提示语与替换词；升级 `proofreader-session-v2` 会话持久化；新增 R14–R18 五类精悍公文规范规则（发文字号六角括号、百分数区间、标点进阶、公文用语杂糅、法定计量单位大小写）。 |
| **v0.7.0** | 构建精确区间评测框架（`evaluate_quality.py`）、段落级 `BlockCheckCache` 增量缓存、主窗口异步打开与后台导出任务（`ReviewExportJob`）、按规则分组筛选与整组批处理。 |
| **v0.8.0（当前）** | **双阶段 ONNX 轻量模型协同、硬核公文算账与 Word 原生修订生态收官**：实装 `albert-tiny-csc-int8`（11.17 MiB）与逐通道保真量化校准版 `rbt3-csc-int8`（52.69 MiB）+ `albert-tiny-context-int8`（11.17 MiB）双阶段级联复核；内置规则扩充至 **21 类（`v1.6.0`）**，新增 R19 搭配句式模板、**R20 人民币大小写与表格行/列“合计”自动算账**、**R21 OpenCC 级繁异字词规范**，升级 R09 专名音形模糊纠错、禁用词红线与 CSV 批量导入导出；交付 **Word 原生修订留痕（Track Changes）与页边批注三模态导出**、**粘贴文本即审（`Ctrl+Shift+V`）**、中文/模型**一键加入保护词**、CLI `SARIF 2.1.0 / Unified Diff` 流水线输出，并开放三类扩展槽位契约。 |

---

## 3. 系统总体架构与模块职责

```mermaid
flowchart TB
    subgraph Input["1. 安全解析与映射层 (src/document)"]
        Docx["DocxReader (libzip 只读 + 防压缩炸弹/XXE/穿越)"]
        Txt["TxtReader (UTF-8 / UTF-16LE/BE 严格解码)"]
        Snap["DocumentSnapshot (TextBlock + 逐码点 WtPosition SourceMap + 段落样式)"]
        Docx --> Snap
        Txt --> Snap
    end

    subgraph Engine["2. 规则与轻量模型协同校审层 (src/rules, src/consistency, src/inference)"]
        Rules["R01–R21 规则引擎 (21 类检测器 + BlockCheckCache)"]
        Terms["TermDictionary (25+ 部委专名 + 用户自定义词典)"]
        Spell["HunspellEngine (英文拼写 + 用户白名单)"]
        Csc["OnnxCscBackend (ALBERT Tiny / RBT3 INT8 + WordPiece + 音形混淆集解码)"]
        CtxLM["Context MLM (albert-tiny-context-int8 等长/变长/删除对数似然评分)"]
        Ext["预留扩展槽位 (onnx_electra / kenlm_ngram / gguf_llm + 清单预检契约)"]
        Guard["ReviewPolicy (专名/白名单保护 + 规则优先去重 + 保留会话复用)"]
    end

    subgraph App["3. 服务调度、交互工作台与安全导出层 (src/service, src/gui, src/cli, src/export)"]
        Svc["ReviewService / ReviewWorker / ReviewExportJob (独立工作线程 + 可取消)"]
        Gui["Qt 五区审阅工作台 + 批量校审队列 + 词典/规则/模型三大配置中心"]
        Cli["proofreader-cli (doctor / inspect / check / apply / bench)"]
        Exp["DocxCopyWriter (干净定稿 / 原生 Track Changes / 页边批注) + HTML/JSON/SARIF/Diff 报告"]
    end

    Snap --> Rules
    Terms --> Rules
    Spell --> Rules
    Snap --> Csc
    Ext -.-> Csc
    Rules --> CtxLM
    CtxLM --> Guard
    Csc --> Guard
    Terms --> Guard
    Guard --> Svc
    Svc --> Gui
    Svc --> Cli
    Gui --> Exp
    Cli --> Exp
```

### 核心源码目录索引
- 对外契约与类型：[types.h](file:///home/junyao/文档/Code/proofreader/include/proofreader/api/types.h)
- 文档只读解析与源码点映射：[docxReader.cpp](file:///home/junyao/文档/Code/proofreader/src/document/docxReader.cpp)、[txtReader.cpp](file:///home/junyao/文档/Code/proofreader/src/document/txtReader.cpp)、[sourceMap.h](file:///home/junyao/文档/Code/proofreader/src/document/sourceMap.h)
- 21 类规则与词典引擎：[ruleEngine.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/ruleEngine.cpp)、[r09Terminology.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/r09Terminology.cpp)、[r13ChineseTypo.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/r13ChineseTypo.cpp)、[r14OfficialCompactRules.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/r14OfficialCompactRules.cpp)、[r19Expression.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/r19Expression.cpp)、[r20NumericArithmetic.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/r20NumericArithmetic.cpp)、[r21TraditionalRedline.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/r21TraditionalRedline.cpp)、[termDictionary.cpp](file:///home/junyao/文档/Code/proofreader/src/rules/termDictionary.cpp)
- ONNX 推理、分词解码与扩展配置：[onnxBackend.cpp](file:///home/junyao/文档/Code/proofreader/src/inference/onnxBackend.cpp)、[wordpieceTokenizer.cpp](file:///home/junyao/文档/Code/proofreader/src/inference/wordpieceTokenizer.cpp)、[cscDecoder.cpp](file:///home/junyao/文档/Code/proofreader/src/inference/cscDecoder.cpp)、[reviewPolicy.h](file:///home/junyao/文档/Code/proofreader/src/inference/reviewPolicy.h)、[modelConfig.cpp](file:///home/junyao/文档/Code/proofreader/src/inference/modelConfig.cpp)、[extensionBackends.h](file:///home/junyao/文档/Code/proofreader/src/inference/extensionBackends.h)
- 异步服务与安全导出：[reviewService.cpp](file:///home/junyao/文档/Code/proofreader/src/service/reviewService.cpp)、[reviewExportJob.cpp](file:///home/junyao/文档/Code/proofreader/src/service/reviewExportJob.cpp)、[docxCopyWriter.cpp](file:///home/junyao/文档/Code/proofreader/src/export/docxCopyWriter.cpp)、[reportHtml.cpp](file:///home/junyao/文档/Code/proofreader/src/export/reportHtml.cpp)、[reportJson.cpp](file:///home/junyao/文档/Code/proofreader/src/export/reportJson.cpp)、[reportSarif.cpp](file:///home/junyao/文档/Code/proofreader/src/export/reportSarif.cpp)
- 桌面工作台与命令行：[mainWindow.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/mainWindow.cpp)、[uiTheme.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/uiTheme.cpp)、[wordPreviewEdit.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/wordPreviewEdit.cpp)、[batchAcceptDialog.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/batchAcceptDialog.cpp)、[modelConfigDialog.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/modelConfigDialog.cpp)、[ruleSettingsDialog.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/ruleSettingsDialog.cpp)、[termDictDialog.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/termDictDialog.cpp)、[batchReviewDialog.cpp](file:///home/junyao/文档/Code/proofreader/src/gui/batchReviewDialog.cpp)、[main.cpp](file:///home/junyao/文档/Code/proofreader/src/cli/main.cpp)
- 离线训练、蒸馏导出与 C++ 评测工具：[prepare_public_csc.py](file:///home/junyao/文档/Code/proofreader/tools/model_export/prepare_public_csc.py)、[build_lightweight_csc_pack.py](file:///home/junyao/文档/Code/proofreader/tools/model_export/build_lightweight_csc_pack.py)、[evaluate_model.cpp](file:///home/junyao/文档/Code/proofreader/tools/model_export/evaluate_model.cpp)

---

## 4. 本地 21 类确定性校审规则与词典体系（`builtin_rules.json` v1.6.0）

无需加载神经网络模型即可独立运行的 21 类本地校审规则：

| 规则编号与标识 | 类别 | 核心检查内容与处置轨道 |
|---|---|---|
| **R01** `PUNCT.DUPLICATE` | 标点符号 | 连续重复中英文点号（如 `，，`、`。。`）自动合并替换（`autofix_safe=true`） |
| **R02** `PUNCT.PAIRED` | 标点符号 | 圆括号、方括号、六角括号、书名号、中英文引号配对、错配修复与未闭合提示 |
| **R03** `WORD.REPEATED` | 重复字词 | 相邻重复单字与双音词检出删除，内置亲属称谓与公文叠用动词（研究研究、统筹统筹）白名单 |
| **R04** `FORMAT.SPACE_WIDTH` | 版式与文号 | 中文字符间多余半角/全角空格一键净除（`Delete`）与全半角空白规范 |
| **R05** `DATE.EXPRESSION` | 日期表达 | 公历日期合法性（含大小月、闰年校验）及全文同一日期跨格式混写一致性核阅 |
| **R06** `HEAD.NUMBERING` | 标题结构 | 多级公文序号（`一、`、`（一）`、`1.`、`1.1.`、`第X章/节/条`）跳号、重号与回退检出 |
| **R07** `ATTACH.REFERENCE` | 版式与文号 | 正文“详见附件 X”与文末附件说明清单双向核对、缺漏提示 |
| **R08** `STRUCT.OFFICIAL` | 标题结构 | 通知/请示/报告/函等文种的主送机关、发文字号、落款与成文日期要素完备性提示（`ReviewOnly`） |
| **R09** `TERM.PROPER_NAME` | 专名词典 | 25+ 国务院部委规范全称、简称/历史旧称映射、禁用慎用词红线（`forbidden`）及 4 字以上机构全称音形近错字/邻字颠倒模糊检出（支持 CSV 批量导入导出） |
| **R10** `SPELL.ENGLISH` | 英文拼写 | Hunspell 离线英文拼写检查与候选建议（自动豁免 URL、路径、全大写缩写及用户白名单） |
| **R11** `NUMERIC.UNIT_CONSISTENCY` | 全文一致 | 同指标跨段落数值与量纲归一化冲突检查（如“万”与“万元”、小数精度对比） |
| **R12** `NAME.CONSISTENCY` | 全文一致 | 同一实体/机构全称与非规范简称前后文呼应一致性核查 |
| **R13** `SPELL.CHINESE` | 字词与语病 | 100+ 同音形近错字成语、核心专名/四字格漏字、双重否定失当、赘余及“二个→两个”边界守卫 |
| **R14** `DOCNO.FORMAT` | 版式与文号 | 发文字号自动换标准六角括号 `〔〕`、去除“第”字与序号前导零（`国办发[2026]03号→国办发〔2026〕3号`） |
| **R15** `NUM.RANGE_PERCENT` | 全文一致 | 百分数区间首百分号自动补齐（`10~20%→10%～20%`）、邻近概数去顿号、“减少 N 倍”逻辑提示 |
| **R16** `PUNCT.STANDARD` | 标点符号 | 残缺省略号/双短横破折号归一（`……` / `——`）、“、以及”多余顿号与句末冲突点号净除 |
| **R17** `OFFICIAL.WORDING` | 字词与语病 | 法治/法制、报到/报道、考察/考查、启用/起用等公文易混词及“超过…以上”“本着…为原则”杂糅修正 |
| **R18** `UNIT.SYMBOL_NORM` | 版式与文号 | 法定计量单位（`km/kg/kW/kWh/MHz/GHz`）与高频缩写（`GDP/CPI/PPI/IPv4/IPv6/5G`）大小写归一 |
| **R19** `LANG.EXPRESSION` | 用词与句式 | 数据化 29 组可扩展表达模板（动宾搭配、关联词呼应、主语残缺、语义重复、汉字间异常夹杂字符） |
| **R20** `NUMERIC.ARITHMETIC` | 金额与表格 | 人民币大写与阿拉伯金额分位精确核对（附人民银行标准大写）、DOCX 二维表格行/列“合计/总计”自动算账、单句闭合分项加总核对（严格 `ReviewOnly`） |
| **R21** `CHAR.TRADITIONAL_NORM` | 字词与语病 | OpenCC 级公文无歧义繁转简字词合并提示（豁免财务大写与整篇繁体引文）、《第一批异形词整理表》规范及“法人代表/法定代表人”法务审慎提示 |

---

## 5. 轻量级离线模型与可扩展插件架构

### 5.1 已实装 ONNX INT8 主引擎与双阶段上下文级联复核
系统通过原生 C++ `Ort::Session`（CPU 顺序执行、关闭空闲自旋）集成三款离线模型包，并构建了**第一阶段 Direct-CSC 检错 + 第二阶段 Context-MLM 双向掩码似然复核**的双阶段协同流水线：
1. **`albert-tiny-csc-int8`（11.17 MiB，默认超轻量首选包）**：基于 `voidful/albert_chinese_tiny` 经公开语料与 `shibing624/macbert4csc-base-chinese` 教师一致性蒸馏 + 400 步书写错误适配量化导出；配合双阶段上下文复核后查准率达 `87.1%～88.6%`。
2. **`rbt3-csc-int8`（52.69 MiB，高精度高召回备选包）**：基于 `hfl/rbt3`（3 层中文 RoBERTa）经两阶段蒸馏适配、**逐通道 `QInt8` 保真动态量化**（FP32/INT8 argmax 一致率 `96.74%`）与 **120 步干净公文负样本校准**导出，查准率跃升至 `86.2%～88.5%`，召回率达 `46.2%～47.0%`。
3. **`albert-tiny-context-int8`（11.17 MiB，双用途配套上下文语言模型）**：独立加载并共享保留会话，一方面在第二阶段对 CSC 候选计算掩码对数似然增益（`verifyCscCandidatesWithContext`，精准否决不通顺误报、确认双字连词与高频同音纠错），另一方面通过 `replacementLogRatio()` 为 R19 表达模板检出的等长替换、变长修改与字符删除提供语境倾向评分。

### 5.2 多重防误报与工程加速机制
- **分级 3500 常用字音形混淆矩阵与双字联动解码**：区分 `Core`（标准普通话同音字簇、高频平翘舌/前后鼻音近音对、核心公文形近对）与 `Extended`（外部训练统计对），支持相邻两字连词（如“报欠→抱歉”）联合解码与“的/地/得”虚词高门槛守卫，并提供**均衡协同 / 公文高准守门 / 深度探索**三档严谨度策略。
- **专名词典与白名单强保护**：`modelProtectionDictionary()` 自动提取专名词典中的规范名、现用简称、保护词及用户白名单，精准屏蔽重叠的模型误改建议，同时保留历史旧称由 R09 正常提示。
- **保留会话与指纹缓存**：`ModelSession` 与 `BlockCheckCache` 依据主模型、配套上下文模型目录签名及精度档位（`modelResourceFingerprint`）跨轮次、跨批量文档复用推理会话与未改动段落结果。

### 5.3 三类预留扩展槽位契约与配置管理
围绕 `ICscBackend` 工厂（`makeConfiguredModelBackend`）与 `proofreader-model-config-v2` 规范，系统已为后续演进预留三类标准化扩展槽位，并在 GUI 模型配置中心（Tab 2）与 CLI `doctor` 中提供路径登记、参数编辑与 `manifest.json` + SHA-256 离线完整性预检（`inspectExtensionSlotPack`）：
- **槽位 A（`onnx_electra`）**：面向 ~13 MB `chinese-electra-180g-small-discriminator` 的可疑错漏字位置判别接口；
- **槽位 B（`kenlm_ngram`）**：面向 8–25 MB 量化字符级 N-gram 语言模型（`.klm` / `.bin`）的超低功耗统计评分接口；
- **槽位 C（`gguf_llm`）**：面向 ~360 MB `Qwen3-0.6B` / `Qwen2.5-0.5B` GGUF Q4_K_M 的受控局部 Diff 语病建议接口。

---

## 6. 商业化交互工作流与 CLI 工具链

### 6.1 “小而精美”精品五区审阅工作台（`proofreader-gui`）
- **纯代码高清矢量微设计系统（`UiTheme`）**：零外部图片资源依赖，采用 `QPainter` 实时渲染 `@1x/@2x` HiDPI 矢量图标、主次胶囊按钮层级、8px 极细圆角滚动条与全对话框统一现代样式；欢迎态与纯阅读态自动收起底部三段紧凑式检视坞（`inspectorDock_`），闲时自动隐藏状态栏进度条，将视觉焦点完全让位于公文纸面。
- **轻量级类 Word 多页 A4 纸张视图与温润宣纸护眼模式（`WordPreviewEdit`）**：纯 Qt5 实现，完整解析还原 `word/styles.xml` 样式继承、中文字体、红头标题色与版头红线、首行缩进、段距行距、`QTextTable` 原生表格网格以及四类 DOCX 原生分页信号与 A4 版高自适应分页；独立绘制浅灰办公桌面、多张纸面投影、每页页眉页脚与 GB/T 9704 公文页码（`— 1 —`），支持一键切换**纯白公文纸（`#FFFFFF`）**与**温润宣纸护眼色（`#FCFBF7`）**、`85%～150%` 缩放与实时页码翻页。
- **交互式指标筛选胶囊、双模式留痕与人在环路分级闭环**：右侧顶部提供可一键点击过滤的交互式统计胶囊（`全部 / 错误 / 警告 / 建议 / 待审`）；支持**审阅留痕（柔和绿底 + 行内 `原词̶ → 新词` 对照一键切换） / 定稿净览 / 原稿视图**三态自由切换；校审完成 **100% 保持原稿零静默自动改写**，配合历史会话显式恢复横幅、`BatchAcceptDialog` 分级批量采纳预览弹窗，以及中英文词组/模型建议**一键“加入保护词”**，实现越用越准的人在环路核稿体验。
- **高频“粘贴文本即审”与 Word 原生修订留痕/批注流转**：支持 `Ctrl+Shift+V` 零临时文件内存粘贴即审与一键 **复制净稿（`Ctrl+Shift+C`）**；DOCX 导出在不增加工具栏按钮的前提下支持 **干净定稿副本**、**Word 原生修订留痕（Track Changes `<w:del>/<w:ins>` 继承 `<w:rPr>` 样式）** 与 **修订留痕 + 页边核阅批注（`word/comments.xml`）** 三种标准 OOXML 交付形态。
- **会话安全持久化**：按文档保存 `proofreader-session-v2`，同时校验源文件 SHA-256、规则包版本、模型 ID/版本与单条问题原文一致性。
- **配套管理中心**：专名词典可视化管理（含禁用词类型与 RFC-4180 CSV 批量导入导出）、规则启停/严重度调整与规则包导入、模型与扩展引擎异步校验配置中心、支持可选轻量模型会话复用的目录级批量校审队列。

### 6.2 全功能无头命令行（`proofreader-cli`）
- `doctor [--model-config <path>] [--model-pack <dir>]`：输出版本、架构、glibc、安全限额、Hunspell/ORT 状态、主模型/上下文模型及预登记扩展槽位校验结果；
- `inspect <file> [--json]`：只读输出文档结构块、码点数与只读/不可回写保护备注；
- `check <file> [--mode rules|full] [--format json|html|sarif|diff] [--output <path>]`：执行规则或规则+模型联合校审，产出 `issue-schema-v1` JSON、离线 HTML、OASIS **SARIF v2.1.0**（直连 GitLab/GitHub/VS Code 审阅流）或段落级 **Unified Diff**；
- `apply <file> --output <new.docx> [--mode rules|full] [--docx-mode clean|track-changes|comments] [--id <issue_id>]...`：执行 11 步原子事务生成干净定稿、Word 原生修订留痕或带页边批注的新副本，绝不修改源文件；
- `bench <file> [--mode rules|full] [--iterations N] [--output <json>]`：统计规则或保留会话下规则+模型校审的 `min / p50 / p95` 耗时。

---

## 7. 质量评测、性能基准与工程验证汇总

本机实测环境：Ubuntu 24.04.5 LTS（`x86_64`，glibc 2.39，Intel Xeon w7-3465X，ONNX Runtime CPU 1.32.0，推理线程数 `2`）。

### 7.1 自动化测试套件（CTest 全量 13 套件）
- **C++ 单元与离屏 GUI 集成测试（10 套）**：`unit.basic`、`unit.document`（含截断归档与 `zip_slip` 安全穿越防护）、`unit.rules`（覆盖 R01–R21 正例与困难负例）、`unit.consistency`、`integration.cli`、`unit.service`（万字文档异步与即时取消）、`unit.export`（报告转义防注入、宏文档拒写、副本字节一致性）、`unit.model`（二进制哈希、张量契约、实模推理、扩展槽位预检与配置往返）、`integration.gui`（离屏全流程自动更正、分组、批量队列与模型配置）、`unit.inference`（分句滑窗与缓存键）。
- **Python 质量与工具契约测试（3 套）**：`model.tools`（训练数据无泄漏隔离与等长对齐校验）、`quality.contract`（评测器防漏检/误报自检）、`quality.seed`（55 条覆盖 21 类规则的合成回归门禁，`TP=29, FP=0, FN=0`）。

### 7.2 轻量模型真实 C++ 双阶段级联评测与性能指标
基于与训练集/验证集完全无重叠的 400 句冻结公共 CSC 测试子集（266 处预期修改，门限 `0.85` + 分级混淆集 + `albert-tiny-context-int8` 双阶段复核）：
- **`albert-tiny-csc-int8`（11.17 MiB）**：均衡协同档精确率 **87.1%**（108/124）、召回率 **40.6%**（108/266）、$F_1 = 55.4\%$（较单阶段基线召回相对提升 **+18.7%**）；公文高准守门档精确率 **88.6%**（101/114）、干净句误报仅 `7/200`；单句 `p50 = 10.0 ms`。
- **`rbt3-csc-int8`（52.69 MiB，v0.8.1 逐通道 `QInt8` + 干净公文校准）**：均衡协同档精确率 **86.2%**（125/145）、召回率 **47.0%**（125/266）、$F_1 = 60.8\%$；公文高准守门档精确率 **88.5%**（123/139，较初版 `79.4%` 跃升 **+9.1 个百分点**）、召回率 **46.2%**、干净句误报由 `13/200` 降至 **`8/200`**（下降 **38.5%**）；单句 `p50 = 9.1 ms`（较初版 `14.3 ms` 提速 **36%**）。
- **完整 CLI 联合流水线（冷启动 + 21 类规则 + 模型 + JSON 报告）**：普通 3000 字公文约 **0.92 s**（RSS ~76 MiB）；高密度触发 180 次上下文表达评分的压力样本（3000 字）约 **3.23 s**（RSS ~114 MiB）。

---

## 8. 交付产物、已知限制与后续演进建议

### 8.1 打包交付形态
- 支持通过 `CMake + CPack` 产出离线便携包（`proofreader_0.8.0_x86_64_portable.tar.gz`）、Debian 安装包（`proofreader_0.8.0_amd64.deb`）及独立模型压缩包（含匹配的 `libonnxruntime.so` 动态库、第三方许可证清单 `LICENSES.md`、`versions.lock` 与 `SHA256SUMS`）。

### 8.2 当前已知边界
1. **模型泛化与算账边界**：当前两款轻量 CSC 模型以等长字符替换为主，R19 + 上下文语言模型覆盖常见搭配与句式模板，R20 已覆盖人民币大小写分位核对、二维表格单层行/列“合计/总计”与单句闭合分项加总，但对开放域未知漏字/多字、跨段落复杂事实矛盾、多层嵌套财务表及同比增幅重算尚不能完整覆盖；算账类提示固定为 `ReviewOnly`，模型建议保持人工确认制。
2. **DOCX 回写与修订批注边界**：干净定稿、原生 Track Changes 修订与页边批注写入均针对单一普通 `w:t` 节点内的非保护文本；跨 XML run、既有修订嵌套区、域代码及含宏/签名/加密文档仅提供审阅报告与人工核阅指引。
3. **待真机验收项**：飞腾腾锐 D2000（`aarch64`）/ 银河麒麟桌面系统上的原生打包、DPI 缩放显示及真实党政公文人工标注金标集上的 P/R/F1 验收待对应环境到位后补齐。

### 8.3 下一阶段演进路线图
1. **飞腾 D2000 / 麒麟真机基准与干净环境部署验收**：在 ARM64 国产办公终端实测 `threads=2/4` 下的 ORT INT8 延迟与包依赖闭环；
2. **政企公文专有语料精调**：利用已建成的 `prepare_public_csc.py` + `build_lightweight_csc_pack.py` + `proofreader-model-eval` 流水线，在脱敏真实公文错情集上提升查准率至 ≥90% 门禁；
3. **按需激活预留扩展槽位**：优先落地槽位 A（`ELECTRA-Small` 漏字/多字可疑位置检测）以补齐未知漏字召回，并在高配工作站可选挂载槽位 C（`GGUF` 0.6B 局部语病 Diff 引擎）；
4. **跨表勾稽与同比/环比增长率核验器**：在 R20 表格横纵向“合计”算账基础上，进一步拓展跨表指标核对与百分比增幅复算能力。
