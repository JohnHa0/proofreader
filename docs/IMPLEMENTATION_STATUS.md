# Implementation Status

- Stage: P0
- Platform: x86_64 / Ubuntu 24.04.5 LTS, glibc 2.39 (actual output, see docs/system-profile-x86_64.txt)
- Commit: f1121ae (T0) | ee629a2 (baseline)
- Date: 2026-11-08
- State: PASS

## Completed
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
- [x] .gitignore / CMakePresets.json / config/app.default.json
- [x] README.md

## Build & Tests
- Command: cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DPROOF_WITH_ONNX=OFF -DPROOF_BUILD_TESTS=ON && cmake --build build/release --parallel 4 && ctest --test-dir build/release
- Result: PASS (1/1 ctest, unit.basic 7 断言)
- Note: 构建依赖来自 conda 环境 `proofreader`（conda-forge：cmake 4.4.5 / ninja / qt 5.15 / libzip / hunspell 1.7.6）；需 export PKG_CONFIG_PATH=$CONDA_PREFIX/lib/pkgconfig。系统无 root，未改动系统库。

## Blockers
- ARM64 D2000 runtime test: BLOCKED（无 aarch64/D2000 设备；本机仅 x86_64）
- CSC 模型权重: BLOCKED（无官方权重包，P4/P5 只能做脚手架 + NullCscBackend）
- 麒麟 glibc 兼容: BLOCKED（无麒麟系统，按最低 glibc 2.17 保守参数预留）
- en_US Hunspell 词典: 待 T3 处理（conda 环境未带 hunspell-dicts，需下载 aff/dic）

## Next Actions
1. T1/P1：DOCX/TXT 读取器 + 码点 SourceMap + 8 个 fixtures（Python 生成器）+ `inspect` CLI
2. T2/P2：规则引擎 R01–R06
3. T3：Hunspell R09/R10（含 en_US 词典获取）
