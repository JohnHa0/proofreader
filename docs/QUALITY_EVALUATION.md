# 校审质量评测

运行环境只需已有 CLI；评测脚本使用 Python 标准库，是开发工具，不进入软件运行依赖。

```bash
python3 scripts/evaluate_quality.py \
  --cli build/release/proofreader-cli \
  --dataset tests/quality/seed.json \
  --output /tmp/quality.json
```

当前 seed 为 **38 条人工编写的合成回归样本**，定点覆盖 18 类规则，包含错误与困难负例；英文拼写样本仅检查 URL 保护，不代表拼写词典准确率。共 19 条期望问题，本轮匹配 19 条、无额外命中或遗漏。这是固定回归集上的结果，不能表述为真实公文准确率 100%。

评测器按规则、块、Unicode 码点半开区间、原文、修改建议进行精确匹配。每例仅评估其 `rules` 中列出的规则，其他规则的输出不计入该例；该口径是定点规则评测，不是全文综合误报率。重复命中按多重集合计数，不能用重复结果提高分数。

JSON 同时记录软件/规则包版本、数据集 SHA256 与各例输入摘要，便于复现。输出包括总体与分规则 TP/FP/FN、precision、recall、F1，以及每例漏报/误报详情；没有相应正例时指标为 null。若存在误报或漏报，进程非零退出。`quality.contract` 测试用故意错误的标注确认 FP/FN 机制生效。

## 导入真实脱敏标注

复制 seed 文件作为新数据集，填写 `name` 与 `provenance`，说明来源、脱敏、复核方法和许可。标注应由人工独立完成，不能从待测软件输出自动生成正确答案。

```json
{
  "name": "independently-reviewed-corpus-v1",
  "provenance": "填写真实来源与复核过程",
  "cases": [{
    "id": "case-001",
    "rules": ["PUNCT.DUPLICATE"],
    "blocks": ["研究，，决定。"],
    "expected": [{
      "source_id": "PUNCT.DUPLICATE",
      "anchor": {"block_id": "para-1", "start_cp": 2, "end_cp": 4},
      "original": "，，", "suggestion": "，"
    }]
  }]
}
```

也可用 `"file": "脱敏文件.docx"` 或 TXT 文件替代 `blocks`，路径相对于数据集文件；软件只读该文件，标注使用 inspect 实际块 ID 和码点区间。

`blocks` 是抽取后的非空段落文本；为保持 TXT 读入位置一致，每段不带首尾空白或内含空行。`para-N` 从 1 开始。ReviewOnly 或 Delete 项的 suggestion 为空字符串。可用 `rules_path` 指定相对于数据集文件的规则包路径，便于固定版本对比；省略则使用 CLI 当前生效规则。

实际推广前，应按文种、问题类型、正确文本、历史引用、专名、数字口径分层抽样，并单独记录自动更正建议的错误修改率。当前没有真实脱敏标注语料，本轮没有给出真实精度、召回率或模型准确率结论。
