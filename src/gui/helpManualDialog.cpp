#include "gui/helpManualDialog.h"
#include "gui/uiTheme.h"
#include "version.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSysInfo>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace proofreader {

namespace {
QTextBrowser* makeDocBrowser(const QString& htmlBody) {
    auto* browser = new QTextBrowser;
    browser->setOpenExternalLinks(false);
    browser->setOpenLinks(false);
    browser->setReadOnly(true);
    browser->setStyleSheet(QStringLiteral(
        "QTextBrowser { background: #FFFFFF; border: 1px solid #E2E8F0; "
        "border-radius: 6px; padding: 14px 18px; color: #1E293B; }"));
    const QString fullHtml = QString::fromUtf8(
        "<html><head><style>"
        "body { font-size: 13px; line-height: 1.72; color: #1E293B; }"
        "h3 { color: #0F172A; font-size: 15px; margin-top: 14px; margin-bottom: 6px; "
        "     border-bottom: 1px solid #E2E8F0; padding-bottom: 4px; }"
        "h4 { color: #1D4ED8; font-size: 13.5px; margin-top: 10px; margin-bottom: 4px; }"
        "ul, ol { margin-top: 4px; margin-bottom: 8px; padding-left: 20px; }"
        "li { margin-bottom: 4px; }"
        "code { background: #F1F5F9; color: #0F172A; padding: 1px 5px; border-radius: 3px; font-size: 12px; }"
        "table { border-collapse: collapse; width: 100%; margin: 8px 0; font-size: 12.5px; }"
        "th { background: #F8FAFC; color: #334155; text-align: left; padding: 6px 8px; border: 1px solid #CBD5E1; }"
        "td { padding: 5px 8px; border: 1px solid #E2E8F0; vertical-align: top; }"
        ".note { background: #EFF6FF; border-left: 3px solid #2563EB; padding: 8px 10px; margin: 8px 0; color: #1E3A8A; }"
        ".warn { background: #FFFBEB; border-left: 3px solid #D97706; padding: 8px 10px; margin: 8px 0; color: #92400E; }"
        "</style></head><body>%1</body></html>").arg(htmlBody);
    browser->setHtml(fullHtml);
    return browser;
}
}  // namespace

HelpManualDialog::HelpManualDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QString::fromUtf8("使用手册与说明文档 — %1 v%2")
                       .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
                            QString::fromUtf8(PROOFREADER_VERSION)));
    resize(920, 680);
    setStyleSheet(UiTheme::dialogStyleSheet());

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 12);
    root->setSpacing(10);

    auto* header = new QLabel(QString::fromUtf8(
        "<b>%1 v%2</b> · 本地离线公文智能校审工具（支持 ARM64 / x86_64 平台 · 导出副本保留原件）")
        .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
             QString::fromUtf8(PROOFREADER_VERSION)));
    header->setStyleSheet(QStringLiteral("color: #334155; font-size: 13px;"));
    root->addWidget(header);

    auto* tabs = new QTabWidget;

    // Tab 1: 快速上手与审阅工作流
    tabs->addTab(makeDocBrowser(QString::fromUtf8(
        "<h3>1. 导入文档与“粘贴文本即审”</h3>"
        "<ol>"
        "<li><b>打开或拖入本地文件（<code>Ctrl+O</code>）</b>：点击左上角<b>“打开文档…”</b>或将 <code>.docx</code> / <code>.txt</code> 直接拖入窗口，系统后台解析并以轻量级类 Word 多页 A4 纸面还原红头标题、版头红线、继承字体字号、首行缩进、原生表格网格及页眉页脚。</li>"
        "<li><b>随手“粘贴文本即审”（<code>Ctrl+Shift+V</code>）</b>：在 OA、网页或即时通讯中复制公文片段后，按 <code>Ctrl+Shift+V</code>（或点击“打开文档…”右侧下拉箭头选择<b>粘贴文本即审</b>），无需生成磁盘临时文件即可在内存中完成分段校审；核改后点击预览栏<b>“复制净稿”</b>（<code>Ctrl+Shift+C</code>）一键回贴。</li>"
        "<li><b>选择公文文种与触发校审</b>：按需在工具栏选择文种（通用/通知/请示/报告/函），按 <code>F5</code> 执行 <b>21 类内置规则极速校审</b>，按 <code>Shift+F5</code> 启动<b>规则 + 本地 ONNX INT8 双阶段轻量模型</b>深度协同校审。</li>"
        "</ol>"
        "<h3>2. 人在环路（HITL）双轨处置与多视图</h3>"
        "<ul>"
        "<li><b>交互式确认原则</b>：校审完成后正文保持原样，所有修改均由审稿人确认后生效。</li>"
        "<li><b>自动更正项（替换 / 删除）</b>：点击纸面波浪线或右侧列表定位问题，可在检视坞微调建议词后按 <code>Alt+A</code> 接受（或 <code>Alt+I</code> 忽略、<code>Alt+Z</code> 撤销）。点击<b>“批量采纳…”</b>（<code>Ctrl+Shift+A</code>）可分级预览勾选；<b>“高置信采纳”</b>仅处理高确定性规则。</li>"
        "<li><b>人工核阅项（<code>ReviewOnly</code>）</b>：人民币大小写分位核对、表格合计算账偏差、缺文号/附件提示、无效日期等均标为 <code>[人工核阅]</code>，批量采纳不会改写此类业务数字，也不会将提示语写入正文。</li>"
        "<li><b>一键加入保护词</b>：针对本单位专有词、人名或规则/模型误报（中英文均支持），点击检视坞<b>“加入保护词”</b>即可写入本地保护词典并同步消解当前文档同名待办，后续校审自动保护不再误报。</li>"
        "<li><b>多视图与温润宣纸护眼</b>：预览栏支持切换<b>审阅留痕视图</b>（可选勾选<b>原词对照</b>行内对比）/ <b>定稿净览</b> / <b>原稿视图</b>；点击<b>“宣纸护眼”</b>可在纯白公文纸（<code>#FFFFFF</code>）与温润宣纸底色（<code>#F6F0E1</code>）间一键切换，支持 <code>85%～150%</code> 缩放及翻页。</li>"
        "</ul>"
        "<h3>3. 常用快捷键速查</h3>"
        "<table>"
        "<tr><th>快捷键</th><th>功能说明</th><th>快捷键</th><th>功能说明</th></tr>"
        "<tr><td><code>Ctrl + O</code></td><td>打开 DOCX / TXT 文档</td><td><code>Ctrl + Shift + V</code></td><td>粘贴剪贴板文本即审</td></tr>"
        "<tr><td><code>F5</code></td><td>标准规则校审（21 类规则）</td><td><code>Shift + F5</code></td><td>深度协同校审（规则 + 模型）</td></tr>"
        "<tr><td><code>Alt + A</code></td><td>接受更正 / 标记已核阅</td><td><code>Ctrl + Shift + A</code></td><td>打开分级批量采纳预览</td></tr>"
        "<tr><td><code>Alt + I / Alt + Z</code></td><td>忽略问题 / 撤销更正恢复原文</td><td><code>Alt + ↓</code></td><td>定位下一条待处理问题</td></tr>"
        "<tr><td><code>Ctrl + S</code></td><td>导出审阅报告（HTML/JSON/SARIF/Diff）</td><td><code>Ctrl + Shift + S</code></td><td>导出文档副本（定稿/留痕/批注）</td></tr>"
        "<tr><td><code>Ctrl + Shift + C</code></td><td>复制更正后净稿纯文本</td><td><code>Ctrl + B / Ctrl + F</code></td><td>批量校审队列 / 搜索问题</td></tr>"
        "</table>")), QString::fromUtf8("快速上手与审阅"));

    // Tab 2: 21 类规则与专名词典
    tabs->addTab(makeDocBrowser(QString::fromUtf8(
        "<h3>内置 21 类公文校审规则（规则包 v1.6.0）</h3>"
        "<table>"
        "<tr><th>编号与规则 ID</th><th>类别</th><th>核心检查内容与处置轨道</th></tr>"
        "<tr><td><b>R01</b> <code>PUNCT.DUPLICATE</code></td><td>标点符号</td><td>连续重复中英文点号（如 <code>，，</code>、<code>。。</code>）自动合并（高置信）</td></tr>"
        "<tr><td><b>R02</b> <code>PUNCT.PAIRED</code></td><td>标点符号</td><td>圆括号、方括号、六角括号、书名号、引号配对纠错与未闭合提示</td></tr>"
        "<tr><td><b>R03</b> <code>WORD.REPEATED</code></td><td>重复字词</td><td>相邻重复单字/双音词删重（豁免“研究研究”“统筹统筹”等叠用词）</td></tr>"
        "<tr><td><b>R04</b> <code>FORMAT.SPACE_WIDTH</code></td><td>版式与文号</td><td>中文字符间多余半角/全角空格净除与全半角标点规范</td></tr>"
        "<tr><td><b>R05</b> <code>DATE.EXPRESSION</code></td><td>日期表达</td><td>公历日期合法性（大小月/闰年）及全文跨格式混写一致性提示</td></tr>"
        "<tr><td><b>R06</b> <code>HEAD.NUMBERING</code></td><td>标题结构</td><td>多级公文序号（一、（一）、1.、第X章/节/条）跳号、重号与回退检出</td></tr>"
        "<tr><td><b>R07</b> <code>ATTACH.REFERENCE</code></td><td>版式与文号</td><td>正文“详见附件 X”与文末附件清单双向核对、缺漏提示</td></tr>"
        "<tr><td><b>R08</b> <code>STRUCT.OFFICIAL</code></td><td>标题结构</td><td>通知/请示/报告/函文种的主送机关、发文字号、落款与成文日期核阅</td></tr>"
        "<tr><td><b>R09</b> <code>TERM.PROPER_NAME</code></td><td>专名词典</td><td>部委机构规范全称/简称/历史旧称映射、禁用词红线及音形近模糊纠偏（支持 CSV 批量导入导出）</td></tr>"
        "<tr><td><b>R10</b> <code>SPELL.ENGLISH</code></td><td>英文拼写</td><td>Hunspell 离线英文拼写检错（自动豁免 URL、路径、全大写缩写与白名单）</td></tr>"
        "<tr><td><b>R11</b> <code>NUMERIC.UNIT_CONSISTENCY</code></td><td>全文一致</td><td>跨段落同指标数值与量纲归一化冲突核查</td></tr>"
        "<tr><td><b>R12</b> <code>NAME.CONSISTENCY</code></td><td>全文一致</td><td>同一实体/机构全称与非规范简称前后呼应一致性核查</td></tr>"
        "<tr><td><b>R13</b> <code>SPELL.CHINESE</code></td><td>字词与语病</td><td>高频错字成语、核心专名漏字、双重否定失当、赘余及“二个→两个”边界守卫</td></tr>"
        "<tr><td><b>R14</b> <code>DOCNO.FORMAT</code></td><td>版式与文号</td><td>发文字号六角括号 <code>〔〕</code> 归一、去前导零与多余“第”字</td></tr>"
        "<tr><td><b>R15</b> <code>NUM.RANGE_PERCENT</code></td><td>全文一致</td><td>百分数区间首百分号补齐、邻近概数去顿号、“减少 N 倍”逻辑提示</td></tr>"
        "<tr><td><b>R16</b> <code>PUNCT.STANDARD</code></td><td>标点符号</td><td>省略号/破折号归一（<code>……</code> / <code>——</code>）、“、以及”与句末冲突点号净除</td></tr>"
        "<tr><td><b>R17</b> <code>OFFICIAL.WORDING</code></td><td>字词与语病</td><td>法治/法制、报到/报道、考察/考查、启用/起用及句式杂糅修正</td></tr>"
        "<tr><td><b>R18</b> <code>UNIT.SYMBOL_NORM</code></td><td>版式与文号</td><td>法定计量单位（<code>km/kW/kWh/GHz</code>）与缩写（<code>GDP/IPv6/5G</code>）大小写归一</td></tr>"
        "<tr><td><b>R19</b> <code>LANG.EXPRESSION</code></td><td>用词与句式</td><td>29 组可扩展搭配/关联词/句式模板（可配合上下文模型对数似然复核）</td></tr>"
        "<tr><td><b>R20</b> <code>NUMERIC.ARITHMETIC</code></td><td>金额与表格</td><td>人民币大写分位精确比对（附标准大写）、DOCX 表格行/列“合计”算账、单句分项闭合核对（仅 <code>ReviewOnly</code>）</td></tr>"
        "<tr><td><b>R21</b> <code>CHAR.TRADITIONAL_NORM</code></td><td>字词与语病</td><td>OpenCC 级无歧义繁转简词级合并（豁免财务大写与整篇繁体引文）、异形词规范及“法人代表”法务提醒</td></tr>"
        "</table>")), QString::fromUtf8("21 类内置规则"));

    // Tab 3: Word 修订导出与 CLI
    tabs->addTab(makeDocBrowser(QString::fromUtf8(
        "<h3>1. Word 原生修订留痕 / 批注三模态导出（<code>Ctrl+Shift+S</code>）</h3>"
        "<p>点击工具栏<b>“导出更正文档”</b>，在保存框“文件类型”中选择对应模式，所有模式均保留原文件不变、输出新副本：</p>"
        "<ul>"
        "<li><b>Word 干净定稿副本（<code>*.docx</code>）</b>：直接应用已采纳修改，产出无痕迹洁净终稿。</li>"
        "<li><b>Word 原生修订留痕副本 [Track Changes]（<code>*.docx</code>）</b>：生成标准 OOXML <code>&lt;w:del&gt;</code> 与 <code>&lt;w:ins&gt;</code> 修订节点，<b>完整继承原段落红头颜色、加粗与字体字号</b>，在 Microsoft Word / WPS Office 中可直接点击“接受/拒绝修订”。</li>"
        "<li><b>Word 修订留痕 + 核阅批注副本 [Track Changes + Comments]（<code>*.docx</code>）</b>：除写入已采纳修订外，自动生成 <code>word/comments.xml</code> 将未自动改写的人工核阅项（如 R20 金额算账差异、缺文号提示）及待确认建议注入为页边批注气泡。<b>即使 0 处自动修改被采纳，也可直接导出纯核阅批注稿退回起草人。</b></li>"
        "</ul>"
        "<h3>2. 多格式审阅报告（<code>Ctrl+S</code>）与命令行流水线</h3>"
        "<ul>"
        "<li>GUI 报告支持 <b>HTML 可视化审阅单</b>、<b>JSON（<code>issue-schema-v1</code>）</b>、<b>SARIF 2.1.0（<code>.sarif</code>）</b> 与 <b>Unified Diff（<code>.diff</code>）</b>。</li>"
        "<li>无头命令行 <code>proofreader-cli</code> 常用指令示例：</li>"
        "</ul>"
        "<pre style='background:#F8FAFC; border:1px solid #E2E8F0; border-radius:6px; padding:10px; font-size:12px;'>"
        "# 环境、模型包与扩展槽位自检\n"
        "proofreader-cli doctor\n\n"
        "# 校审并输出 SARIF 2.1.0（适配 GitLab/GitHub/VS Code）或段落 Diff\n"
        "proofreader-cli check draft.docx --mode full --format sarif --output draft.sarif\n"
        "proofreader-cli check draft.docx --mode rules --format diff\n\n"
        "# 导出 Word 原生修订留痕或修订+批注副本（保留原文件不变）\n"
        "proofreader-cli apply draft.docx --output draft_track.docx --docx-mode track-changes\n"
        "proofreader-cli apply draft.docx --output draft_comments.docx --docx-mode comments"
        "</pre>")), QString::fromUtf8("修订导出与 CLI"));

    // Tab 4: 轻量模型、安全红线与版权
    tabs->addTab(makeDocBrowser(QString::fromUtf8(
        "<h3>1. 双阶段轻量 ONNX INT8 模型架构</h3>"
        "<ul>"
        "<li><b>第一阶段 Direct-CSC 逐字检错 + 第二阶段 Context-MLM 上下文复核</b>：默认内置 <code>albert-tiny-csc-int8</code>（11.17 MiB，高查准轻量首选）与逐通道保真量化校准版 <code>rbt3-csc-int8</code>（52.69 MiB，高召回备选），搭配 <code>albert-tiny-context-int8</code>（11.17 MiB）过滤不通顺误报并增强 R19 表达复核。</li>"
        "<li><b>三档严谨度策略</b>：可在“设置与模型 → 轻量模型与精度策略”中切换<b>均衡协同（默认）/ 公文高准守门 / 深度探索模式</b>，并支持预登记 <code>onnx_electra</code>、<code>kenlm_ngram</code>、<code>gguf_llm</code> 扩展槽位。</li>"
        "</ul>"
        "<h3>2. 已知能力边界与使用说明</h3>"
        "<ul>"
        "<li><b>离线运行与平台支持</b>：面向 ARM64 与 x86_64 平台，本地离线运行无需联网；含宏（<code>vbaProject.bin</code>）、数字签名或加密的 DOCX 不支持自动写回。</li>"
        "<li><b>DOCX 自动回写边界</b>：要求目标片段位于单一普通 <code>w:t</code> 节点且非域代码/超链接/既有修订区；跨节点复杂位置与 R20 算账提示均仅作报告或批注交接。</li>"
        "<li><b>模型与规则边界</b>：轻量模型主要覆盖等长错别字替换，R20 覆盖人民币大小写、单层表格行/列合计与单句闭合分项加总，不替代开放域深度语义审稿与跨表复杂财务审计。</li>"
        "</ul>"
        "<h3>3. 开发团队与版权声明</h3>"
        "<div class='note'>"
        "<b>软件名称</b>：%1（v%2 · 构建日期 %3 · 运行架构 %4）<br/>"
        "<b>开发与维护</b>：%5<br/>"
        "<b>版权所有</b>：%6<br/>"
        "<b>开源组件致谢</b>：Qt 5、libzip、Hunspell、ONNX Runtime（许可明细见发布包 <code>LICENSES.md</code>）。"
        "</div>")
        .arg(QString::fromUtf8(PROOFREADER_APP_NAME),
             QString::fromUtf8(PROOFREADER_VERSION),
             QString::fromUtf8(PROOFREADER_BUILD_DATE),
             QSysInfo::currentCpuArchitecture(),
             QString::fromUtf8(PROOFREADER_DEVELOPER),
             QString::fromUtf8(PROOFREADER_COPYRIGHT))), QString::fromUtf8("模型、边界与版权"));

    root->addWidget(tabs, 1);

    auto* bottom = new QHBoxLayout;
    auto* copyLbl = new QLabel(QString::fromUtf8("开发：%1 · %2")
                                   .arg(QString::fromUtf8(PROOFREADER_DEVELOPER),
                                        QString::fromUtf8(PROOFREADER_COPYRIGHT)));
    copyLbl->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11.5px;"));
    auto* closeBtn = new QPushButton(QString::fromUtf8("关闭"));
    closeBtn->setObjectName(QStringLiteral("primaryBtn"));
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottom->addWidget(copyLbl, 1);
    bottom->addWidget(closeBtn);
    root->addLayout(bottom);
}

}  // namespace proofreader
