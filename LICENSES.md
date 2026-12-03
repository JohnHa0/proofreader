# proofreader — 第三方许可证清单（LICENSES）

> 本文件列出 proofreader **实际依赖**的第三方组件及其
> 许可证与再分发条件。Qt 复用兼容系统库；ONNX 模型版可携带匹配的 ORT 动态库与本地模型包。
> 完整版本 + SHA256 见 `third_party/versions.lock`。

## 重要说明

- **XML 解析使用 Qt5Xml（QXml）**，并非 tinyxml2 / pugixml。故本清单不含
  tinyxml2/pugixml；implement.md 中“XML 库选 tinyxml2 或 pugixml”的建议
  在本实现中改用 Qt 自带 QXml（其许可随 Qt，见下）。
- **ONNX 模型版**启用 `PROOF_WITH_ONNX=ON`，动态链接 ONNX Runtime；本次使用 1.32.0 CPU（MIT）。匹配动态库和发行包提供的许可副本位于 `resources/licenses/onnxruntime/`。纯规则版不依赖它。
- **模型与训练数据**：RBT3 的 HFL 模型卡、MacBERT4CSC 教师及 shibing624/CSC 数据集卡标注 Apache-2.0，各自保留上游条款。ALBERT Tiny 使用 `voidful/albert_chinese_tiny`，其模型卡说明来自 brightmart/albert_zh，未见明确的权重许可字段，因此不由本项目推定为 Apache-2.0。模型包保留上游模型卡和可取得的许可文件。构建工具不会生成虚假的统一 LICENSE。
- 开发期依赖（cmake、gtest/QtTest、python 生成脚本等）仅用于构建/测试，
  **不进入发布产物**，此处不逐一登记。

---

## 运行时第三方组件

| 组件 | 版本 | 许可证 | 再分发要点 |
|---|---|---|---|
| Qt 5 (Core / Xml / Widgets / Concurrent) | 5.15.15 | **LGPL-3.0**（或 GPL-2.0+/3.0+ 若静态链接） | 动态链接 + 允许用户替换 Qt 库即满足 LGPL；随包提供指向 LGPL 的说明与库位置。不修改 Qt 源码。 |
| libzip | 1.12.1 | **BSD-3-Clause**（含 zlib 例外） | 保留版权声明与许可证文本即可。 |
| Hunspell | 1.7.6 | **MPL-2.0** | 文件级 copyleft：修改 hunspell 源文件须以 MPL-2.0 发布该文件；仅链接不受影响。本项目不修改其源码。 |
| ICU (uc / i18n / data) | 78.3 | **ICU License**（unicode.org，BSD 风格） | 保留版权声明；可自由再分发。 |
| zlib (libz) | — | **zlib License** | 保留版权声明与许可文本。 |
| zstd | 1.5.7 | **BSD-3-Clause**（另附 zlib 双许可） | 保留版权声明。 |
| bzip2 | 1.0.8 | **bzip2 License** | 需保留 bzip2 的版权与许可条款；不得将其并入 GPL 项目（本项目为独立二进制，动态链接，合规）。 |
| OpenSSL | 3.6.5 | **Apache-2.0** | 保留许可文本；满足 NOTICE/署名即可。 |
| PCRE2 | 10.47 | **BSD-3-Clause**（PCRE2 变体） | 保留版权声明。 |
| libiconv | 1.18 | **LGPL-3.0** | 动态链接满足 LGPL；允许用户替换。 |
| glib / gthread | 2.90.0 | **LGPL-2.1-or-later** | 动态链接满足 LGPL；允许用户替换。 |
| libstdc++ (GCC C++ runtime) | 16.2.0 | **GPL-3.0 + Runtime Library Exception** | 运行时库例外允许任意链接；无需开源本程序。 |
| glibc | 2.39 | **LGPL-2.1 + GCC 运行时例外** | 系统库，由发行版提供；动态链接合规。 |

---

## 许可证合规要点（针对本发行）

1. **动态链接 LGPL 组件**（Qt / libiconv / glib / glibc / libstdc++）：
   - 不静态链接、不修改这些库；
   - 用户可替换为自编译版本（启动脚本支持 `LD_LIBRARY_PATH` 覆盖）；
   - 本文件 + `third_party/versions.lock` 提供来源与版本，便于用户获取/替换。
2. **BSD / Apache / ICU / zlib 风格**（libzip / zstd / openssl / pcre2 / icu / zlib）：
   - 保留各组件版权声明与许可文本（随系统库或本清单指认）。
3. **MPL-2.0（Hunspell）**：文件级 copyleft，本项目未改动其源码，合规。
4. **bzip2**：独立许可，动态链接，保留其条款，合规。
5. **未捆绑任何下载来源不明或许可不允许的模型权重 / 词典数据**。
6. 内置 `builtin_rules.json` 与 `terminology.json` 为**本项目自研**资源，
   随本仓库许可发布（见 `README.md` / `implement.md`），非第三方。

---

## 待补登记（BLOCKED，解除后补充）

- **ONNX Runtime** — MIT（待 `PROOF_WITH_ONNX=ON` 启用后记录版本与哈希）。
- **CSC 模型权重与训练数据集** — 许可未知（风险 B3），取得合规权重后登记。
- **Hunspell 词典数据**（若随包提供 `en_US.aff/dic` 等）— 词典数据许可随
  其来源（通常为 LGPL / 公共领域），实际随包时登记具体条目。
