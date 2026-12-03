# 0.8.0 模型版发布

当前模型版产物位于 `dist/release-0.8.0/`，包含两个实验性纠错模型及配套通用上下文模型、匹配的 ONNX Runtime CPU 动态库与许可。另提供独立模型包，SHA256SUMS 核对各产物。用户校审时无需 Python、CUDA 或联网。模型来源、质量与操作见 [MODEL_INTEGRATION.md](MODEL_INTEGRATION.md)、[UPGRADE_0.8.0.md](UPGRADE_0.8.0.md)。

默认 release 构建启用 ONNX 探测；`rules-release` / `PROOF_WITH_ONNX=OFF` 保留纯规则版本。发布模型版时用 `PROOF_MODEL_PACK_DIR` 的分号列表指定随附目录；三个模型目录需同级，以便主模型找到配套上下文包。

Qt、libzip、Hunspell 等继续复用兼容的运行库。可通过 `PROOF_RUNTIME_PREFIX` 指定已有环境；包内 ORT 由自身库路径加载，不需要系统预装 ORT。当前为本机验证，未完成干净系统 deb 安装或 ARM/麒麟真机验收。下方保留历史打包说明。

---

# 0.2.0 发布验证补充（2026-11-16）

新版产物位于 `dist/release-0.2.0/`，附 SHA256SUMS、使用手册和已知限制。
本机 CPack 可生成 deb 与 tar.gz；未在干净系统执行 deb 安装。

本构建复用 conda 开发环境的运行库。tar.gz 不内置 Qt/libzip；本机未指定运行库前缀时，直接启动实测缺少 `libzip.so.5`。系统已安装 ABI 匹配的依赖时可直接运行；否则可使用现有环境：

```bash
PROOF_RUNTIME_PREFIX=/path/to/conda/envs/proofreader ./bin/proofreader-launch.sh doctor
PROOF_RUNTIME_PREFIX=/path/to/conda/envs/proofreader ./bin/proofreader-launch.sh gui
```

启动器也识别已激活环境的 `CONDA_PREFIX`，仅为子进程设置库路径与对应 Qt 插件路径，不改系统库。该方式仍需用户预备匹配的离线运行库，不等同于自包含安装包。要正式部署麒麟/D2000，须在目标环境原生构建并完成安装、GUI 和动态依赖验收。

---

以下为原阶段打包说明：

# proofreader 打包与部署手册（PACKAGING）

> 版本: 0.1.0（规则版 MVP） · 平台: x86_64 已实测，aarch64/ARM64 BLOCKED
> 离线承诺: 安装、启动、校审、导出**全程不联网**。本手册不要求安装 Python/PyTorch，
> 不要求管理员升级系统 glibc。

---

## 1. 产物清单

| 文件 | 架构 | 说明 |
|---|---|---|
| `proofreader_0.1.0_x86_64_portable.tar.gz` | x86_64 | 便携包（复用系统 Qt，体积小），含启动脚本 + 运行库扫描工具 |
| `proofreader_0.1.0_amd64.deb` | x86_64 | deb 包，声明明确系统依赖 |
| `proofreader_0.1.0_aarch64_portable.tar.gz` | aarch64 | **BLOCKED**（无 D2000 麒麟真机，不交叉伪造） |
| `proofreader_0.1.0_arm64.deb` | aarch64 | **BLOCKED**（同上） |
| `SHA256SUMS` | — | 上述产物的 SHA256 校验和 |

> 模型包 `proofreader-model-csc-small_*.tar.gz` 与规则包 `proofreader-rules_*.zip`
> 在本 MVP 中**不随主包发布**（模型权重 BLOCKED，见 §9）。规则已内置于
> `share/proofreader/rules/builtin_rules.json`（package_version 1.1.0）。

**包体积门禁**（规则版，可复用系统 Qt）:
- 目标 **< 150 MB**；以 `du -h` / `ls -l` 实测为准并记录于此。
- 当前 x86_64 portable 包实测大小见 §10（构建后回填）。

---

## 2. 离线依赖清单

便携包 / deb **复用目标机已装的同 ABI 动态库**，不捆绑 Qt 等运行时。部署机需自备：

| 组件 | 最低版本 | 许可证 | 备注 |
|---|---|---|---|
| glibc | ≥ 2.31（实测 2.39） | LGPL-2.1 | 不要求升级；版本不足见 §8 诊断 |
| Qt 5 (Core/Xml[+Widgets]) | 5.15.x | LGPL-3.0 | 复用系统 Qt，ABI 需匹配 |
| libzip | ≥ 1.0（实测 1.12.1） | BSD-3 | DOCX 解包/打包 |
| Hunspell | 1.7.x | MPL-2.0 | 可选拼写（`--dict-dir`） |
| ICU (uc/i18n/data) | 78.x | ICU License | Qt 传递依赖 |
| libstdc++ | 与编译器兼容 | GPL-3.0 (runtime 例外) | — |
| zlib / zstd / bzip2 / openssl / pcre2 / libiconv / glib | 见 `third_party/versions.lock` | 各异 | 传递依赖 |

完整 SHA256 版本锁见 **`third_party/versions.lock`**。第三方许可全文见 **`LICENSES.md`**。

---

## 3. 安装

### 3.1 deb 包（x86_64）
```bash
sudo dpkg -i proofreader_0.1.0_amd64.deb
# 若缺系统依赖:
sudo apt-get install -f          # 仅在有网环境；离线环境需预置依赖 deb
proofreader-cli --version
```
安装位置（`CMAKE_INSTALL_PREFIX=/usr/local`）：
- 二进制: `/usr/local/bin/proofreader-cli`、`proofreader-gui`、`proofreader-launch.sh`、`proofreader-scan-deps.sh`
- 资源:   `/usr/local/share/proofreader/rules/builtin_rules.json`、`.../dictionaries/terminology.json`
- 文档:   `/usr/local/share/proofreader/LICENSES.md`、`.../PACKAGING.md`

### 3.2 便携包（x86_64）
```bash
tar -xzf proofreader_0.1.0_x86_64_portable.tar.gz -C /opt/
/opt/proofreader/bin/proofreader-launch.sh            # 无参打印版本
/opt/proofreader/bin/proofreader-launch.sh check 文档.docx --mode rules
/opt/proofreader/bin/proofreader-scan-deps.sh         # 运行库体检
```
启动脚本自动定位 `share/proofreader` 资源；无显示环境时 GUI 自动回退 `offscreen`。

---

## 4. 卸载

```bash
# deb
sudo dpkg -r proofreader
# 便携包
rm -rf /opt/proofreader
```
卸载**不影响**用户词典（写入用户目录，见下）与用户文档。

---

## 5. 升级

1. 先备份用户词典与已接受的修改记录（如有）。
2. 安装新版 deb / 覆盖解压便携包。
3. `proofreader-cli doctor` 校验运行库与资源完整性。
4. 规则包独立迁移（§6）：新版应用兼容旧规则包需校验 `package_version`。

---

## 6. 迁移规则包 / 专名词典

规则与词典是**独立可迁移**的 JSON 资源，不绑定二进制：

| 资源 | 默认位置 | CLI 覆盖选项 |
|---|---|---|
| 内置规则包 | `share/proofreader/rules/builtin_rules.json` | `--rules <path>` |
| 专名词典 | `share/proofreader/dictionaries/terminology.json` | `--terminology <path>` |
| Hunspell 词典目录 | 系统 `/usr/share/hunspell` | `--dict-dir <path>` |
| 用户词典（私有） | **用户目录**（绝不写系统文件） | `--user-dict <path>` |

迁移步骤：
```bash
# 校验规则包哈希（示例，取 third_party/versions.lock 中记录值）
sha256sum share/proofreader/rules/builtin_rules.json
# 期望: ae3fe09dd94c52951687356fc6f2e53401bc2e741d8755643415d80b2c8fcd10
# 用自定义规则包校审:
proofreader-cli check 文档.docx --mode rules \
  --rules /path/to/rules.json --terminology /path/to/terms.json
```
> 用户词典只写入用户目录，**绝不修改系统文件**，符合离线与只读约束。

---

## 7. SHA256 校验

发布包附 `SHA256SUMS`：
```bash
sha256sum -c SHA256SUMS          # 在产物目录内执行
# 或单文件:
sha256sum proofreader_0.1.0_x86_64_portable.tar.gz
```
内置资源哈希（离线可复现）记录于 `third_party/versions.lock`：
- `builtin_rules.json` = `ae3fe09d…fcd10`（package_version 1.1.0）
- `terminology.json`  = `7066885e…0c846d`

---

## 8. 常见 glibc / Qt 错误诊断

| 现象 | 可能原因 | 处置 |
|---|---|---|
| `version GLIBC_2.xx not found` | 目标机 glibc 低于构建机 | 在目标机用其 glibc 重新 `build_native.sh`；**不要**升级系统 glibc |
| `error while loading shared libraries: libQt5Core.so.5` | 缺系统 Qt 或 `LD_LIBRARY_PATH` 未设 | 安装系统 Qt5 或用启动脚本；`proofreader-scan-deps.sh` 定位 |
| `libQt5*.so` 版本混装 / ABI 不匹配 | 混用了不同 Qt ABI 的插件 | 统一使用同一 Qt 5.15.x；勿混装插件 |
| `qt.qpa.plugin: Could not load the Qt platform plugin "xcb"` | 缺 XCB 平台插件 | 安装 `qt5` xcb 插件；无显示可 `QT_QPA_PLATFORM=offscreen` |
| `Illegal instruction` | 目标 CPU 不支持所用指令集 | 本项目用**保守编译参数**（无 `-march=native`/AVX2/DotProd/I8MM），不应出现；若出现请在目标机原生重编 |
| `ldd` 出现 `not found` | 缺少某依赖库 | `proofreader-scan-deps.sh` 列出缺失项，补装对应系统包 |
| 中文显示为方块 | 缺中文字体 | 安装 CJK 字体（如 Noto CJK） |
| 输入法不生效 | 缺中文输入法组件 | 安装并配置 IME；不影响离线校审 |

`proofreader-scan-deps.sh` 输出 `file` 架构 + `ldd` 结果，并标记 `not found`。

---

## 9. 模型包（BLOCKED）

- CSC 模型权重与数据集许可未获得（风险 B3），ONNX Runtime 未启用（`PROOF_WITH_ONNX=OFF`）。
- 因此**不发布**模型包，不打包任何下载来源不明或许可不允许的权重。
- 解除条件见 `docs/IMPLEMENTATION_STATUS.md` BLOCKED 登记。

---

## 10. 实测记录（已回填，2026-11-08 本机）

- 平台: x86_64 · Ubuntu 24.04.5 · glibc 2.39 · g++ 13.4.0 · Qt 5.15.15
- 便携包大小: **635,262 字节（≈621 KB）** `dist/proofreader_0.1.0_x86_64_portable.tar.gz`
- deb 大小: **636,270 字节（≈621 KB）** `dist/proofreader_0.1.0_amd64.deb`
- 体积门禁: 两包均 **< 150 MB**（实际仅约 621 KB）
- `file` 校验: CLI = `ELF 64-bit LSB pie executable, x86-64, dynamically linked, interpreter /lib64/ld-linux-x86-64.so.2`；deb = `Debian binary package (format 2.0), data compression gz`
- `ldd` 校验: 全部依赖解析成功，**无 `not found`**（Qt5Core/Xml、libzip、hunspell、icu、zstd、bz2、glib/gthread、pcre2、crypto、iconv、stdc++、libc）
- 离线验证 `verify_offline.sh`: **PASS=6 FAIL=0，RESULT: OK**
- SHA256: 便携 `7f544306…716490`、deb `57a0bff4…3716490`（见 `dist/SHA256SUMS`）
- ARM64 (aarch64/麒麟): **BLOCKED**，无真机，不交叉伪造。

## 0.7.0 补充

新版发布目录 `dist/release-0.7.0/`，含 deb、tar.gz 与 SHA256SUMS。GUI 新增 QtConcurrent 依赖，deb 控制信息已声明 `libqt5concurrent5`；核心规则 CLI 不依赖 QtConcurrent。匹配现有 conda 运行库前缀下已验证 doctor/check 及离屏 GUI 启动，未进行干净系统 deb 安装。使用方式和依赖边界仍按本文件的运行库前缀说明。
