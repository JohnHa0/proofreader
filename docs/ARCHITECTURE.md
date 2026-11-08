# 架构说明（T0 骨架，随阶段完善）

## 分层

```
cli / gui (Qt Widgets)
   └── service/ReviewService（编排：解析→规则→一致性→[模型]→报告）
        ├── document/  DocumentReader：DOCX(libzip)/TXT 解析
        │              SourceMap：UTF-8 / UTF-16 / Word w:t 双向偏移 ↔ 码点 [startCp,endCp)
        ├── rules/     规则引擎 R01–R12（确定性、可单测）
        ├── spelling/  Hunspell 英文拼写（R09/R10），PROOF_HAVE_HUNSPELL 编译开关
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

详见 implement.md §3（架构）、§4（偏移模型）、§5（安全约束）。
