# 已知限制（Known Limitations）

> 原则：**只写事实，不夸大能力；无法在本机验证的一律标 BLOCKED，不伪造数值。**
> 平台：x86_64 / Ubuntu 24.04.5 LTS（见 docs/system-profile-x86_64.txt）。

## 1. 规则版（当前交付范围，P0–P3）

- **仅规则引擎 R01–R12**：确定性、可单测的文本/结构/一致性/拼写检查。
  不依赖任何模型；`model_backend` 恒为 `NullCscBackend (model mode not loaded)`。
- **未检结构（不检查、不承诺）**：表格内文本、页眉/页脚、批注、修订(track-changes)
  文本、图片/公式、脚注/尾注、域代码。当前仅覆盖 `word/document.xml` 中 `w:p` 内
  `w:t` 的正文。报告中以 `unchecked_structures` 明示，绝不谎称"全文已校"。
- **英文拼写依赖 Hunspell en_US 词典**：R10 需要 `en_US.aff/.dic`。conda 环境
  `share/hunspell` 为空时回退系统 `/usr/share/hunspell`；若两者皆无，R10 降级为
  warning 且跳过，不崩溃、不伪造结果。

## 2. 副本写回（V1，保守白名单）

- **绝不修改原始 DOCX**：`apply` 只产生新副本文件，原文件字节不变（重哈希验证）。
- **可写回判定 `isApplySupported`**：需同时满足 `safeToOfferApply==true`（= 规则
  `autofix_safe`，当前 12 条规则中**仅 `PUNCT.DUPLICATE`** 为 true）、有 `suggestion`、
  块非只读/非保护区、跨度落在单一连续 `w:t` 内。不满足任一条件（跨 run 命中、无建议、
  只读块、未标记 autofix_safe 的规则如 structure/consistency）一律 `apply_supported=false`，
  只给建议、绝不写回。
- **同一 w:t 多处修复（保守跳过）**：逐条在累积副本上重新定位；任一重定位后
  逻辑位置原文校验 `decoded[startCp,endCp) == issue.original` 不符，或命中 delText/
  自闭合空 w:t、`>`/`<` 边界异常、`xmlUnescape(raw) != decoded`，即**保守跳过**
  （计入 `skipped`），绝不盲写。多修同一 w:t 时后者可能因前者已改写而跳过，属预期。
- **拒绝写回的文档**：加密包、含 `vbaProject.bin`（宏）、数字签名
  (`signature`/`xmldsig`)、缺 `word/document.xml`。

## 3. 标准合规（谨慎表述）

- 公文结构规则（STRUCT.*）仅按 **GB/T 9704-2012 方向**给出提示，**具体条款未核验**，
  explanation 只作事实描述，绝不伪称"违反国标第 X 条"。

## 4. BLOCKED（无对应环境，不伪造数值/通过）

- **ARM64 飞腾 D2000 / aarch64 实测**：BLOCKED（无设备）。本仓库所有性能与功能结论
  均为 x86_64 实测；ARM 数值留空，待 P6/P7 有设备后补。
- **CSC 模型权重**：BLOCKED（无官方权重包）。全面校审走 NullCscBackend，
  `available()==false`，不产任何模型结果。
- **麒麟 OS / 低版本 glibc 兼容**：BLOCKED（无麒麟系统）。构建按保守参数
  （无 -march=native / AVX2 / DotProd / I8MM），预留 glibc 2.17 下限。
- **GUI 像素级手测**：本机无显示器，仅做离屏(offscreen)冒烟 + 逻辑层自动化；
  像素级点击流待有显示环境时补记。

## 5. 其他

- **网络零依赖**：不请求公网、不上传内容、不埋点、不自动升级系统库。
- **依赖来源**：conda-forge 环境 `proofreader`（cmake/ninja/qt=5.15/libzip/hunspell）；
  无 root，未改动任何系统库。
