# 公文智能校审系统（proofreader）

轻量级、**离线** 的公文（DOCX/TXT）校对辅助系统。C++17 + Qt 5 Widgets，
双架构目标：飞腾腾锐 D2000（aarch64，主）与 x86_64 Linux。

当前版本 **0.8.0**。接入真实 ONNX CPU 轻量模型校审、RBT3 / ALBERT Tiny 训练导出与切换、专名保护、后台模型加载和真实 C++ 推理评测。客户端保持离线，训练工具与依赖不随客户端分发。详见 [模型接入与使用](docs/MODEL_INTEGRATION.md)、[使用手册](docs/USER_GUIDE.md) 与 [质量评测说明](docs/QUALITY_EVALUATION.md)。

完整需求与实施计划见 [`implement.md`](implement.md)（任务书 V2.0）与
[`实施方案.md`](实施方案.md)（任务分解 T0–T11）。

## 历史升级记录

最新升级详情见 [IMPLEMENTATION_STATUS.md](docs/IMPLEMENTATION_STATUS.md)，操作说明见 [使用手册](docs/USER_GUIDE.md)。

### v0.5.0 商业化标定升级亮点
- **商业级双轨校审逻辑（自动更正 vs 人工核阅严格隔离）**：重构底层 `FixKind`（`Replace` 字面替换 / `Delete` 字面删除 / `ReviewOnly` 人工核阅），彻底根除将提示语（如“建议统一为…”“删除多余空格”“请补充文号”）误写入正文或导出副本的问题。接受建议即在窗口内**直接替换为干净定稿正文**（可选开启绿底留痕或切回原稿对照），处理后自动跳至下一条待办，导出的 `_校订.docx` / `_校订.txt` 均为可直接流转的洁净修改稿。
- **内置精悍校审规则扩展至 18 类（v1.4.0）**：在 R01–R13 基础上新增 5 项高频精悍规则：
  - **R14 `DOCNO.FORMAT` 发文字号规范**：自动将 `[2026]`、`（2026）`、`【2026】` 换为标准六角括号 `〔2026〕`，并净除多余“第”字与前导零（如 `国办发[2026]03号` → `国办发〔2026〕3号`）；
  - **R15 `NUM.RANGE_PERCENT` 数值区间与概数倍数规范**：自动补齐百分数区间首百分号（`10~20%` → `10%～20%`）、净除邻近概数误加顿号（`三、四天` → `三四天`）、提示“减少了2倍”逻辑语病；
  - **R16 `PUNCT.STANDARD` 标点进阶规范**：残缺/英文省略号归一为 `……`、中文双短横归一为 `——`、净除“、以及”多余顿号与“。）。/，、”冲突点号；
  - **R17 `OFFICIAL.WORDING` 公文规范用语与句式杂糅**：纠治“法制国家/政府/社会→法治…”、“按时报道→按时报到”、“实地考查→实地考察”、“超过/至少/高达…以上”句式杂糅等；
  - **R18 `UNIT.SYMBOL_NORM` 法定计量单位与缩写大小写规范**：自动修正 `km/kg/kW/kWh/MHz/GHz` 与 `GDP/CPI/PPI/IPv4/IPv6/5G` 标准大小写。

### v0.4.0 升级亮点
- **纯本地智能字词/漏字/错字/语病引擎（R13 `SPELL.CHINESE`）**：无需安装大模型，采用静态 Unicode 码点 Aho-Corasick 自动机与上下文边界守卫，精准识别公文高频易混搭配（如“做出决定→作出决定”“布署→部署”“截止2026年→截至2026年”“报帐→报账”“登陆系统→登录系统”）、100+ 同音/形近错别字与成语误写、核心词组中字/尾字漏字（如“中华人民国”“以人民中心”“贯彻落，”）、双重否定失当（“防止不再发生”“切忌不要”）、语义赘余（“目前的当务之急”“大约50人左右”）及数词量词误用（“二个→两个”，严格保护“第二个/十二个”）。
- **一键“全部接受”与窗口内实时修改预览**：问题详情卡片与右侧批量栏均提供 **全部接受**、**接受安全建议**、**单条/全部重置撤销** 按钮；勾选 **实时显示修改后结果**（默认开启）时，已接受建议在主窗口预览区即时呈现修改后正文（绿色底纹标注，支持点击反向定位与一键切换对照原稿）。
- **全功能管理中心闭环**：内置 **专名词典管理器**、**规则包查看/导入更新与规则开关面板**、**离线 CSC 模型配置与 SHA-256 校验向导**、**多文档/目录批量校审队列**。
- **界面体验、菜单快捷键与版本版权完善**：新增完整顶层菜单栏（文件/校审/词典与规则/视图/帮助）、启动欢迎引导页、中文类别标签、常用快捷键（`Ctrl+O`、`F5`、`Alt+A/I/Z/↓`、`Ctrl+Shift+A`）以及统一的 `v0.4.0` 版本号与版权声明。

### v0.3.0 升级亮点
- **配置系统全链路打通**：CLI 与 GUI 支持动态加载 `app.default.json` / 自定义配置，统一安全阈值。
- **专名词典扩充至 25 条**：覆盖发改委、工信部、教育部等中央各部委及历史机构改革名称规范映射。
- **规则覆盖与误报优化**：R03 叠词扩充亲属称谓与公文高频动词；R06 扩展支持“第X章/节”与数字小节编号。
- **HTML 报告体验提升**：新增错误/警告/建议分类数字摘要卡片与锚点导航。
- **桌面工作台易用性升级**：支持拖拽打开 DOCX/TXT，问题列表按严重度软底色标注及统计展示。

## 功能（分阶段交付）

| 阶段 | 内容 |
|---|---|
| P0 | 环境探测、CMake 工程骨架、核心 API、`proofreader-cli doctor` |
| P1 | DOCX/TXT 解析、码点偏移映射（codepoint SourceMap） |
| P2 | 规则引擎 R01–R18（18 类精悍公文规则、错字漏字、文号与单位规范）、专名词典、Hunspell 英文拼写 |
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

> 已实现可选 ONNX 后端、分词/解码、模型资源复用与疑点邻域选择；本机验收构建仍为 ONNX=OFF、无真实权重，回退 `NullCscBackend`，未给出模型精度结论。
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


# 如何测试和体验软件

你可以在项目根目录 /home/junyao/文档/Code/proofreader 通过以下几种方式测试软件：

1. 启动桌面 GUI 工作台（推荐交互体验）

在有图形界面的终端中运行（使用 conda proofreader 环境）：

bash
cd /home/junyao/文档/Code/proofreader
/home/junyao/miniconda3/bin/conda run -n proofreader ./build/release/proofreader-gui

推荐手测流程：

打开与拖拽：点击 打开…（或直接把 tests/fixtures/copy_target.docx 拖入窗口），在工具栏切换不同文种（如 通知），按 F5 或点击 快速校审。
双向联动与批量采纳：观察原文的红/黄/蓝底纹标注，直接点击原文中的高亮词查看右侧联动；点击 全部接受安全建议 或逐条接受/忽略，然后点击 导出副本 生成新 .docx（原文件字节不变）。
会话恢复：关闭窗口再重新打开同一文档并按 F5，观察状态栏提示“已从会话文件恢复 N 条历史决策”。
专名词典与规则设置：点击 专名词典… 新增一条自定义机构简称映射；点击 规则设置… 关闭某条规则或调整严重度，再次按 F5 即可生效。
批量校审：点击 批量校审…，选择 tests/fixtures/ 目录，点击 开始批量校审，完成后双击任意一行跳转精审，或导出汇总报告。
2. 运行全套自动化单元测试与集成测试
bash
cd /home/junyao/文档/Code/proofreader
ctest --test-dir build/release --output-on-failure

(提示：如果更改了源码需要重新编译，先运行：export PKG_CONFIG_PATH="$CONDA_PREFIX/lib/pkgconfig" && cmake --build build/release --parallel 4)

3. 命令行（CLI）快速测试
bash
# 1. 环境与配置自检
./build/release/proofreader-cli doctor
# 2. 校审文档并输出增强版 HTML 报告（可在浏览器中离线打开）
./build/release/proofreader-cli check tests/fixtures/copy_target.docx --mode rules --format html --output /tmp/report.html
# 3. 安全回写新副本（绝不改动原文件）
./build/release/proofreader-cli apply tests/fixtures/copy_target.docx --output /tmp/fixed_copy.docx
# 4. 性能基准测试（重复运行 5 次统计 min/p50/p95）
./build/release/proofreader-cli bench tests/fixtures/simple.docx --iterations 5