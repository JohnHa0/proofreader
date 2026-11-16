# 使用手册（0.2.0）

打开 `proofreader-gui`，按 Ctrl+O 选择 DOCX 或 TXT，点击“快速校审”或按 F5。校审在后台执行，可以取消；当前未安装真实模型，“全面校审”不可用。

校审后在右侧选择问题，左侧预览滚动到对应位置并高亮。可按严重度、类别、处理状态筛选，也可搜索原文、建议和解释。长段落自动换行。提示信息显示在列表上方，缺少英文词典时会明确说明。

- **接受并用于副本**：此问题可回写；仅在导出新副本时应用，不改变当前预览和原文。
- **标记已接受（人工修改）**：记录判断，可在报告中交接；该规则或位置不支持自动回写。
- **忽略**：保留问题及已忽略状态，报告仍可查阅。
- **加入词典**：仅英文拼写问题提供此按钮；作为用户英文白名单，下次校审生效。中文专名保护需通过 CLI 自定义专名词典，目前没有 GUI 管理器。

点击“导出报告”保存 HTML 或 JSON，包含全部问题、审阅状态、源文件摘要与规则版本，筛选不会删掉报告中的问题。TXT 也能导出报告。报告可供离线阅读，HTML 不加载外部资源。

接受至少一条可回写建议后，“导出副本”可用。选择一个新的 DOCX 文件名，系统只应用已接受且符合条件的修订，并显示应用/跳过数。原文不变；若源文档在校审后被其他程序编辑，需要重新校审。跨 Word 文本节点、修订、域等复杂位置仍需人工修改。

当前会话的接受/忽略状态仅在内存中；关闭、打开另一份文件或重新校审会清空，需留档时先导出报告。报告尚不能作为会话重新导入。预览展示抽取文本，不还原 Word 字体、页码和版式。

命令行示例：

```bash
build/release/proofreader-cli check 文档.docx --format html --output 校审报告.html
build/release/proofreader-cli check 文档.txt --format json --output 校审报告.json
build/release/proofreader-cli check 文档.docx --user-dict 用户英文词典.txt --terminology 专名词典.json
build/release/proofreader-cli apply 文档.docx --output 修订副本.docx
build/release/proofreader-cli bench 文档.docx --iterations 5 --output 性能.json
```

CLI `apply` 默认接受全部可自动修复项，可重复指定 `--id` 只应用所选问题。GUI 只应用用户已接受项。用户英文词典为 UTF-8、每行一个词，支持 `#` 注释；GUI 默认路径由 Qt 用户配置目录确定，加入成功时状态栏显示实际路径。
