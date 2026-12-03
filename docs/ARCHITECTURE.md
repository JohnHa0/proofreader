# 0.8.0 模型链路更新

R19 从数据化模板产生表达候选；共享上下文策略使用独立的语言模型比较等长替换、变长与删除，保留候选并补充偏好说明。表达模板与具体纠正重叠时优先具体词条，支持规则单独运行；上下文会话与评分结果可复用。

`ModelRuntimeConfig → ModelManifest + 权重/词表哈希 → WordPiece → 线性码点分句滑窗 → ORT CPU → 全词表概率与严格混淆集解码 → 原始输出缓存 → 每次重算专名保护 → 规则/模型去重 → 审阅与副本导出`。GUI 与 CLI 使用同一保护策略；词典变化无需重新执行模型即可更新过滤。后台配置探测以代次编号丢弃过时结果，任务不访问界面对象。

输出张量错误或推理失败会显式报告，失败结果不写入缓存。模型包扫描只读取清单与文件信息，不在 UI 线程加载会话；基础 MLM 包不会自动成为默认纠错模型。训练、蒸馏、数据准备和 C++ 评测工具均不属于客户端运行依赖。

参见 [MODEL_INTEGRATION.md](MODEL_INTEGRATION.md)。下方为既有架构说明。

---

# 架构说明（截至 T7 / P0–P3，规则版）

## 分层

```
cli / gui (Qt Widgets)
   └── service/ReviewService（编排：解析→规则→一致性→[模型]→报告）
        ├── document/  DocumentReader：DOCX(libzip)/TXT 解析
        │              SourceMap：UTF-8 / UTF-16 / Word w:t 双向偏移 ↔ 码点 [startCp,endCp)
        ├── rules/     规则引擎 R01–R12（确定性、可单测）
        │              + 专名词典 R09 + Hunspell 英文拼写 R10（PROOF_WITH_HUNSPELL 开关）
        ├── consistency/ 跨段一致性（R07/R08/R11/R12）
        ├── inference/ ICscBackend：NullCscBackend（默认）/ 未来 OnnxBackend（默认关闭）
        ├── export/    JSON/HTML 报告 + 安全 DOCX 副本（仅生成新文件，绝不动原文）
        └── common/    unicode 码点工具、AppConfig、日志
```

## 关键不变量

1. 所有区间用码点半开区间 [startCp, endCp)；任何落点必须可反查到
   DOCX part/blockId 与 UTF-16 偏移（SourceAnchor）。
2. 原始 DOCX 只读；写回只允许输出新副本文件。
3. 网络零依赖：不请求公网、不上传、不埋点。
4. 规则未核实条款时 explanation 只给事实描述，不写"违反国标第 X 条"。

## 报告与副本写回（export/）

- **报告 schema**：`report-schema-v1`（meta：源 sha256/工具版本/构建哈希/模式/未检结构
  `unchecked_structures`）+ `issues[]`（code/category/severity/position `[startCp,endCp)`/
  original/suggestion/explanation/source/evidence/`apply_supported`）。
  导出为 JSON（`renderJsonReport`）与 HTML（`renderHtmlReport`，转义完整、无 `<script>`、
  无外部资源、不内嵌敏感原文）。
- **可写回判定** `isApplySupported`：`safeToOfferApply`（= 规则 `autofix_safe`，当前仅
  `PUNCT.DUPLICATE` 为 true）+ 有 `suggestion` + 块非只读/非保护区 + 跨度落在**单一连续
  `w:t`** 内，四项全过才可回写；否则 `apply_supported=false`（跨 run 命中/无建议/
  只读块/未标记 autofix_safe 的规则均落入只读建议）。
- **副本写回事务** `DocxCopyWriter::writeCopy`（11 步，只产新副本）：
  拒已存在 outPath → 限额读成员(50MB/200MB/5000/20:1+路径穿越拒绝) → 记源 sha256 →
  拒 加密/宏(vbaProject.bin)/数字签名/缺 document.xml → 记部件哈希 → 逐条保守校验
  （`locateTarget` 重定位 + delText/自闭合/`>``<` 边界/`xmlUnescape(raw)==decoded`/
  `decoded[ba,bb)==original`，任一不符即跳过）→ 未改成员逐字节保留 → 写临时 ZIP
  (`ZIP_CREATE|ZIP_EXCL`) → 重开重哈希验证未改部分 → 原子 `rename` → 置 ok + 记后哈希。
  **同一 w:t 多处修复**：逐条在累积副本上重定位，校验不符即保守跳过（计入 skipped）。
- **libzip 经验**：`zip_file_add` 成功返回文件索引（0 基）、失败 -1，判失败必须 `== -1`。

详见 implement.md §2（统一技术架构与依赖边界）、§4（P1 文档引擎与位置映射）、
§6（P3 GUI / 安全接受与 DOCX 修改 / 报告格式，见 P3.2、P3.3）。


## 0.2.0 更新（2026-11-16）

- ReviewResult 携带完整 DocumentSnapshot、源 SHA256 与规则包版本，GUI 复用同一次校审快照导出；源文件变化时要求重新校审。
- ReviewService 在工作线程退出、清理后才发布终态信号；进度每个百分比最多一次，避免大量排队事件。
- IRuleChecker::checkDocument 可选返回全文问题；引擎按 blockId 分发并统一补齐元数据。R05/06/07/11/12 用一次全文计算，普通字符规则保持按块执行。
- Unicode TextIndex 在每个字符检测器调用内持有码点和字节偏移索引，生命周期局限于当前块，无全局缓存失效问题。
- 报告元数据附带 warnings 与 issue_id→review_state 映射；GUI 用 QSaveFile 保存报告，副本复用 DocxCopyWriter。

## 0.6.1 业务一致性更新（2026-12-01）

- 批量线程逐文件调用 ReviewWorker，统一规则包/覆盖、词典、文种、限额与检查提示；不再独立维护一份规则处理逻辑。结束处理在 GUI 线程执行，线程退出清理后才允许再次启动。
- TXT 快照保存完整解码原稿、编码/BOM 与抽取块在原稿中的 UTF-16 起点。修订按原文全局偏移从右向左应用，保留块外空行/缩进/行尾；原有检测器继续使用块内码点位置。
- 会话保存记录规则包版本，新会话名含源扩展名；载入保留对旧文件名的兼容。
- UI 以单条更正、筛选范围批量操作、源文档与修订预览明确分工；重叠已接受项在操作时解释冲突，避免预览和导出静默跳过。


## 0.7.0 执行路径

`IRuleChecker::blockLocal` 默认 false，只有明确无文档依赖的内置检测器启用缓存。缓存保存原始 Issue，规则引擎命中后重新填写当前 blockId/part/id、严重度和依据，避免跨文档复用旧锚点。CheckObserver 携带会话缓存与资源命名空间；全文规则不缓存。

ReviewService 持有有界 BlockCheckCache 和模型会话，传给顺序工作线程；用户词典/规则资源按内容签名变化失效，模型配置/资源签名变化重建后端。批量工作线程内复用缓存，结束后释放，无磁盘内容缓存。

MainWindow 生产入口用 QtConcurrent 与 QFutureWatcher 读取和导出。ReviewExportJob 是不依赖 QWidget 的审阅值快照，源 ReviewResult 通过 shared_ptr<const> 共享，当前建议与决定独立保存。后台任务不访问 QWidget；完成回调在主线程更新状态。原同步 API 用于自动化与集成。

富文本预览保存各块上次显示文本与偏移，普通更正/撤销在一个 QTextCursor 编辑事务中替换变化块；标签布局改变时全量重建。组筛选不把问题变成不可定位的父节点，每个问题仍是独立可访问行。
