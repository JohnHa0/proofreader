# 打包、自动发版与跨平台部署手册（PACKAGING）

本系统支持通过 **GitHub Actions 公开仓库全自动构建发布** 或 **本地脚本一键瘦身打包**，输出面向 **`amd64`（`x86_64`）** 与 **`arm64`（`aarch64`）** 双架构的极简体积 `.deb` 安装包及 `.tar.xz` 便携包，全面覆盖 **银河麒麟桌面操作系统 V10 / V10 SP1、Ubuntu 20.04 LTS、Ubuntu 22.04 LTS（及 openKylin）与 Ubuntu 24.04 LTS**。

客户端安装与运行全程本地离线，无需 Python、CUDA 或网络连接。

---

## 1. 安装包选型与实测体积

通过编译期 LTO（`-flto`）、段级死代码消除（`--gc-sections`）、符号表剥离（`strip`）、精简运行时清单（`PROOF_SLIM_INSTALL=ON`）以及 `xz` 高压缩比固实封装，每次发布自动生成两类可无缝互换的包形态：

| 包形态 | 文件名格式（自动注入版本号） | 实测体积（x86_64） | 包含组件与适用场景 |
|---|---|---:|---|
| **极简规则版（`lite`）** | `proofreader-lite_<版本>-<系统基线>_<amd64\|arm64>.deb` | **~829 KB**<br/>（`< 1 MB`） | 含完整桌面 GUI 工作台、高清应用图标、内置 4 标签使用手册、命令行 `proofreader-cli` 及 **21 类公文校审规则**；复用系统 Qt5/libzip/hunspell，秒级下载安装 |
| **双擎标准版（`standard`）** | `proofreader_<版本>-<系统基线>_<amd64\|arm64>.deb` | **~6.5 – 8.1 MB** | 在极简版基础上内置裁剪符号并去重软链接后的 **ONNX Runtime CPU 动态库**，可随时挂载本地 INT8 轻量模型包（`models/`）运行 `Shift+F5` 深度协同校审 |
| **通用免安装便携包** | `proofreader[-lite]_<版本>_ubuntu20.04_<x86_64\|aarch64>_portable.tar.xz` | **~827 KB / ~8.1 MB** | 基于 `glibc 2.31` 最低兼容基线构建，无 `sudo` 权限时解压即用，兼容麒麟 V10 与 Ubuntu 20.04/22.04/24.04 |

> 说明：`proofreader` 与 `proofreader-lite` 在 Debian 控制头中已声明 `Conflicts / Replaces`，后续只需执行 `sudo apt install ./另一个包.deb` 即可自动平滑替换，无需先手动卸载。独立模型权重目录（`models/albert-tiny-csc-int8` 等）与 CPU 架构无关，可按需放置于本地并在“设置与模型”中选用，避免日常代码更新重复下载权重。

---

## 2. 操作系统与架构匹配指南（含银河麒麟 V10）

| 目标操作系统 | 推荐下载基线标识 | 硬件架构选择 | 技术基线说明 |
|---|---|---|---|
| **银河麒麟桌面版 V10 / V10 SP1**<br/>**Ubuntu 20.04 LTS (`focal`)** | **`ubuntu20.04`** | 飞腾 D2000 / 鲲鹏选 **`arm64`**<br/>Intel / AMD / 海光 / 兆芯选 **`amd64`** | 匹配 `glibc ≥ 2.31`、`Qt 5.12.8`、`libzip5`、`libhunspell-1.7-0` |
| **Ubuntu 22.04 LTS (`jammy`)**<br/>**openKylin 1.0 / 2.0、Linux Mint 21** | **`ubuntu22.04`** | **`amd64`** 或 **`arm64`** | 匹配 `glibc ≥ 2.35`、`Qt 5.15.3`、`libzip4` |
| **Ubuntu 24.04 LTS (`noble`)** | **`ubuntu24.04`** | **`amd64`** 或 **`arm64`** | 匹配 `glibc ≥ 2.39` 及 `t64` 新包名体系（`libqt5core5t64`、`libzip4t64`） |

---

## 3. GitHub Actions 全自动打包与自动版本号发布流程

工作流定义位于 [`.github/workflows/ubuntu-release.yml`](../.github/workflows/ubuntu-release.yml)，在 GitHub **公开仓库** 上完全使用官方免费原生 `ubuntu-24.04`（`amd64`）与 `ubuntu-24.04-arm`（`arm64`）节点配合官方 `ubuntu:20.04 / 22.04 / 24.04` 原生容器并行构建（无 QEMU 模拟减速，每次同时跑通全部 13 套 CTest 测试与干净环境 `apt install` 冒烟校验）。

### 3.1 首次推送至 GitHub 公开仓库
```bash
git remote add origin https://github.com/<您的用户名>/<仓库名>.git
git push -u origin main
```
推送到 `main`（或 `master`）分支后，GitHub Actions 会自动触发日常构建，自动生成带日期、构建号与短哈希的快照版本号（如 `0.8.0+git20261216.12.g171067a`），并在 Actions 页面的 **Artifacts** 中产出全架构安装包合集 `proofreader-<版本>-ubuntu-all-arch`。

### 3.2 打标签自动发布正式版（GitHub Releases）
无需手动修改代码中的版本号，直接创建并推送 `v*` 语义化标签：
```bash
git tag v0.8.1
git push origin v0.8.1
```
流水线将自动完成以下动作：
1. [`scripts/resolve_version.sh`](../scripts/resolve_version.sh) 自动识别 Tag 并提取正式版本号 `0.8.1`；
2. 自动将 `0.8.1` 注入二进制 `PROOFREADER_VERSION`（主窗口标题栏、状态栏、`关于` 弹窗、`proofreader-cli --version`、审阅报告头）及 Debian 包控制信息（`0.8.1-1~ubuntu20.04` 等，遵循 `dpkg --compare-versions` 升级序，可直接覆盖日常 `+git` 快照包）；
3. 并行产出 `ubuntu20.04`（麒麟兼容）、`ubuntu22.04`、`ubuntu24.04` × `amd64 / arm64` 全套 `lite` 与 `standard` 安装包及 `SHA256SUMS.txt`；
4. 自动在仓库 **Releases** 页面创建 `公文智能校审系统 v0.8.1` 正式发布页并挂载全部安装包与体积清单。

### 3.3 手动按需触发（Workflow Dispatch）
在 GitHub 仓库 **Actions → Ubuntu Multi-Arch Slim Packages → Run workflow** 中可一键手动触发，支持可选填入自定义版本号及是否同步发布到 Releases。

---

## 4. 安装、桌面图标与卸载说明

### 4.1 `.deb` 安装（推荐用 `apt install` 自动补齐系统运行库）
```bash
# 在有软件源或本地内网源的 Ubuntu / 银河麒麟终端执行：
sudo apt install ./proofreader-lite_0.8.1-ubuntu20.04_arm64.deb

# 或使用 dpkg 安装：
sudo dpkg -i proofreader-lite_0.8.1-ubuntu20.04_arm64.deb
```
安装后系统会自动注册：
- 桌面启动菜单项：`/usr/share/applications/proofreader.desktop`（可在 Ubuntu / 银河麒麟开始菜单搜索“公文智能校审系统”，或右键 `.docx` / `.txt` 选择用本软件打开）；
- 应用图标：`/usr/share/icons/hicolor/128x128/apps/proofreader.png` 及 `64x64` 图标（跨平台多尺寸 `.ico` 源文件位于仓库 `resources/icons/proofreader.ico`）；
- 命令行与图形程序：`/usr/bin/proofreader-gui`、`/usr/bin/proofreader-cli`；
- 规则与词典资源：`/usr/share/proofreader/rules/builtin_rules.json`、`/usr/share/proofreader/dictionaries/terminology.json`。

### 4.2 便携包（`.tar.xz`）免安装运行
```bash
mkdir -p /opt/proofreader
tar -xJf proofreader-lite_0.8.1_ubuntu20.04_aarch64_portable.tar.xz -C /opt/proofreader
/opt/proofreader/bin/proofreader-launch.sh gui
/opt/proofreader/bin/proofreader-scan-deps.sh    # 检查本机动态库完整性
```

### 4.3 校验与卸载
```bash
# SHA-256 完整性校验
sha256sum -c SHA256SUMS.txt --ignore-missing

# 卸载 .deb（保留用户目录下的自定义词典与审阅记录）
sudo apt remove proofreader          # 或 sudo apt remove proofreader-lite
```

---

## 5. 本地命令行一键瘦身打包

在本地开发环境中可随时调用 [`scripts/package_native.sh`](../scripts/package_native.sh) 复现相同的瘦身构建（自动调用 `scripts/resolve_version.sh` 计算版本号）：

```bash
# 构建极简规则版 (< 1 MB)
bash scripts/package_native.sh --variant lite --ubuntu ubuntu24.04

# 构建含 ONNX Runtime 的双擎标准版（可附加 --version 0.8.1 指定正式版本号）
bash scripts/package_native.sh --variant standard --ubuntu ubuntu24.04 --version 0.8.1
```
产物默认输出至 `dist/` 目录并自动生成 `dist/SHA256SUMS`。
