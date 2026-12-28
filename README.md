<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="branding/mark-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="branding/mark.svg">
    <img alt="OpenEasy" src="branding/mark.svg" width="96">
  </picture>
</p>

<h1 align="center">OpenEasy · 易镜</h1>

<p align="center">
  跨平台易语言兼容编译器、核心运行时与易镜（EasyLens）IDE 工具链
</p>

<p align="center">
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/badge/license-GPLv3%20%2F%20MPL--2.0%20%2F%20Apache--2.0-0E6B4C"></a>
  <img alt="Platforms" src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20Android-2563EB">
  <a href="https://github.com/AlongsCode/OpenEasy-Releases"><img alt="Beta Releases" src="https://img.shields.io/badge/releases-OpenEasy--Releases-7C3AED"></a>
</p>

<p align="center">
  <a href="#项目概览">项目概览</a> ·
  <a href="#新特性演示beta-021">新特性演示</a> ·
  <a href="#易语言-26e26标准与新语法文档">e26 标准</a> ·
  <a href="#平台与编译目标">平台与目标</a> ·
  <a href="#仓库结构">仓库结构</a> ·
  <a href="#支持库生态">支持库生态</a> ·
  <a href="#从源码构建">从源码构建</a> ·
  <a href="#开源协议与品牌说明">开源协议</a> ·
  <a href="CONTRIBUTING.md">参与开发</a> ·
  <a href="https://github.com/AlongsCode/OpenEasy-Releases">内测发行</a> ·
  <a href="CHANGELOG.md">更新日志</a>
</p>

---

## 项目概览

**OpenEasy** 是一套面向现代平台的易语言兼容开发工具链（配套 IDE 为**易镜 / EasyLens**），支持在 **Windows（x86 / x64）**、**Linux（x64 glibc）** 与 **Android（ARM64 / x86_64）** 上开发、调试与构建中文程序。

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/ide-code-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/ide-code-light.png">
    <img alt="易镜 IDE（EasyLens）结构化代码编辑器与工作台" src="docs/images/ide-code-dark.png" width="100%">
  </picture>
</p>

<details>
<summary>点击查看浅色主题与 EasyLibView 支持库查看器实机截图</summary>

#### 易镜 IDE（浅色主题）
![易镜 IDE 浅色主题代码页](docs/images/ide-code-light.png)

#### EasyLibView 支持库与模块查看器
![EasyLibView 支持库查看器，展示 Easy Runtime 元数据、三平台支持与 PE64 导入导出表](docs/images/libview.png)

</details>

整套工具链由以下核心模块组成：

- **易镜 IDE（`EasyLens`）**：基于上游 [AlGUI](https://github.com/AlongsCode/AlGUI) 构建的跨平台集成开发环境，提供结构化代码页、原版 Win32 窗口设计器、全平台 AlGUI 界面设计器（43 类跨平台组件、双向 JSON/CSS 同步）、三端源码调试器及独立 32/64 位沙盒支持库探测。
- **EasyCL 编译器（`easycl`）**：基于 LLVM 的命令行编译器，支持 Windows 动/静态编译（含 x86 `置入代码` EBP 影子帧 ABI 与 `@边界编码` 自动转换）、Linux x64 ELF 静态构建、Android 原生库 / APK / AAR 构建。
- **ERT 核心运行时（`ert`）**：基于 Rust 实现的纯 UTF-8 跨平台核心运行时，保留 418 条跨平台核心命令及基础数据类型，将传统 Win32 窗口控件与 Windows 专属服务拆分至可选的 `win32` 支持库。
- **文本工程与离线元数据（`easy_lang` / `easy_libmeta`）**：原生 UTF-8 文本工程格式（`*.eproj` + `.ez` 源码 + `.ui.ez` 界面描述），支持 Git 版本控制与多文件 SourceMap；配合离线 `lib.meta.json` 可在不加载原生 `.fne` 的情况下完成补全与语义检查。
- **EDK 支持库开发套件（`edk`）**：提供 C++、Rust、Java / Kotlin 三套支持库 SDK，同一份源码可构建动态 `.fne` 与静态 `_static.lib` / `lib*_static.a`，并支持普通 JAR 导入与 Android AAR 导出。
- **配套工具**：支持库/模块/PE/ELF 查看器（`EasyLibView`）、旧版 `krnln` 工程迁移器（`easy_migrate`）、Android 打包与调试工具（`easy_android`）、支持一键安装便携版 MinGit 的环境配置器（`easy_toolchain`）以及支持自动识别已有安装目录与覆盖升级提示的安装器（`OpenEasySetup`）。

---

## 新特性演示（Beta 0.2.1）

#### 1. 易语言 26（e26）现代语法 · 拼音智能补全 · 同作用域符号同步重命名

无栈协程（`@异步` / `异步`）、结构化并发（`.并发 ... .并发结束`）、零开销错误处理（`@可错误` / `.尝试 / .出错`）、一等 `JSON` 字面量、通用属性系统（`.属性`）、拼音首字母实时补全、修改子程序/变量名自动同步全部引用，以及深浅主题无缝切换：

![e26 现代语法、拼音补全与符号同步重命名演示](docs/images/feature-e26-modern.gif)

#### 2. 内置 Git 版本控制 · 原生并排 / 行内 Diff 对比器 · GitHub / Gitee 一键双推

内置左侧「版本控制」面板与 Myers 字符级高亮 Diff 对比器（支持并排 / 行内切换、单块精准撤回、AI 一键生成提交说明、GitHub OAuth Device Flow + Gitee 令牌登录，以及通过「环境配置」免污染一键安装便携版 MinGit）：

![内置 Git 版本控制与原生并排/行内 Diff 对比器演示](docs/images/feature-git-diff.gif)

#### 3. 设计器右键「A.查看数据类型定义」精准定位支持库树 · `.ui.ez` 实时双向同步

在窗口设计器中右键窗口或任意组件点击 `A.查看数据类型定义`（或按 `F1`），即可自动切换并展开左侧「支持库」树对应数据类型节点（对齐原版易语言手感），同时右侧 `.ui.ez` 纯文本界面源码保持实时双向同步：

![窗体设计器右键定位支持库数据类型与 .ui.ez 实时同步演示](docs/images/feature-designer-locate.gif)

---

## 易语言 26（e26）标准与新语法文档

OpenEasy 正式发布 **易语言 26（e26）** 文本工程与现代语言标准规范，并配套 6 套内置 AI 助手技能（位于 `tools/ai/skills/`，发行包自动同步至 `bin/ai/skills/`）：

| 文档 / 技能 | 核心内容 |
| --- | --- |
| [**易语言 26（e26）语法与工程结构标准**](docs/e26语法结构标准.md) | `*.eproj` 清单、9 类源码后缀、词法与类型体系、严格 4 列 `.子程序` / 5 列 `.程序集变量` / 6 列 `.DLL命令` 声明表、纯文本 `.ui.ez` 界面 DSL 与完整 EBNF 附录 |
| [**易语言 26（e26）现代新语法指南**](docs/e26现代新语法指南.md) | `@异步` 无栈协程、`.并发 (超时)` 结构化并发、`@可错误` / `.尝试 / .出错`、`@定时执行`、一等 `JSON` 与结构体双向映射、`@对齐长度` C ABI 布局、`@边界编码`、19 项条件编译宏与现代运算符糖 |
| [**易语言 26（e26）通用属性系统规范**](docs/e26通用属性系统规范.md) | `.属性` / `@属性` 语法、`0x12 EATR` 二进制节、11 种目标掩码、全部 15 项内置属性 + `internet` 14 项 HTTP 路由属性 + `Exmlrpc` 4 项 RPC 属性清单与 EDK 自定义属性开发指南 |
| [**易镜内置 AI 助手规范与技能库**](tools/ai/AGENTS.md) | 覆盖 `e26-modern-syntax`（现代新语法）、`e26-attributes`（通用属性）、`e-code-editing`、`algui-ui-design`、`win32-form-design`、`e-build-debug` 共 6 套实操技能 |

> **智能安装与覆盖升级**：`OpenEasySetup` 安装器会自动检测环境变量（`OPENEASY_HOME` → `EASYCORE_HOME` → `EASY_TOOLCHAIN_ROOT`）、注册表安装记录与 `PATH` 中的 `EasyLens.exe` / `easycl.exe`，自动定位已有易镜根目录并弹窗提示覆盖升级（保留个人工程、`ecom` 与自定义配置）。

---

## 平台与编译目标

| 目标平台 | 架构 | 产物形态 | 界面方案 | 源码调试 |
|---|---|---|---|---|
| **Windows** | `win32` (x86) / `win64` (x64) | 动态 / 静态 `.exe`、`.dll`、`.ec`、`.epk` | 原生 Win32 窗体 / AlGUI 全平台界面 | 断点、单步、多线程、调用栈、变量改值 |
| **Linux** | `linux-x64-glibc` (glibc 2.28+) | 静态 ELF 可执行文件 / 共享库 | 控制台 / AlGUI（X11 + Skia） | 断点、单步、多线程、调用栈、变量改值 |
| **Android** | `arm64-v8a` / `armeabi-v7a` / `x86_64` (API 28+) | `.so` 原生库、签名 `.apk`、可被 Java/Kotlin 调用的 `.aar` | AlGUI 原生宿主视图 + 软键盘 / 手势 | ADB 断点、单步、多线程、变量树 |

---

## 架构关系

```text
  旧版 .e / .ec ──▶ easy_migrate ──▶ *.eproj / .ez / .ui.ez（UTF-8 文本工程）
                                            │
                       ┌────────────────────┴────────────────────┐
                       ▼                                         ▼
              易镜 IDE（ide_algui）                        EasyCL（easycl）
         （上游界面内核：AlongsCode/AlGUI）              （前端 eobjparse + easy_lang）
                       │                                         │
                       └────────────────────┬────────────────────┘
                                            ▼
                         EDK（C++ / Rust / Java-Kotlin 统一 ABI）
                       ┌────────────────────┼────────────────────┐
                       ▼                    ▼                    ▼
                  ERT 核心库          win32 / algui         55+ 扩展支持库
                    (ert/)          基础与界面支持库           (thirdrt/)
```

---

## 仓库结构

| 目录 | 说明 |
|---|---|
| `easycl/` | LLVM/C++ 命令行编译器、语义检查器与元数据探测工具（`sdkprobe`） |
| `eobjparse/` | `.e` / `.ec` 二进制工程格式解析与写回前端 |
| `easy_lang/` | UTF-8 文本工程格式（`.eproj` / `.ez` / `.ui.ez`）、词法器与 `SourceMap` |
| `easy_libmeta/` | 离线支持库元数据 `lib.meta.json` 读写与目录扫描 |
| `ert/` | Rust 核心运行时（默认构建 `ert`，同源支持 `win32-provider` 与旧迁移用 `krnln`） |
| `edk/` | C++ / Rust / Java-Kotlin 支持库 SDK 与 `fne-scaffold` 脚手架 |
| `ide_algui/` | 易镜 IDE（`app/` 与 `fne_bridge/`）；`ide_algui/algui/` 通过 git submodule 引用上游 [AlGUI](https://github.com/AlongsCode/AlGUI) |
| `thirdrt/` | 55+ 个原生与跨平台扩展支持库源码（按统一目录与清单构建） |
| `tools/` | `libview`（EasyLibView）、`easy_pkg`（支持库包管理 CLI）、`easy_migrate`、`easy_android`、`setup`、`toolchain`、`ai/`（内置 AI 助手规范与 6 套 e26 技能） |
| `examples/` | 覆盖桌面、跨平台界面、异步、Android 与支持库的示例工程 |
| `scripts/` | 统一构建、支持库同步、发行包校验与回归测试脚本 |
| `docs/` | [e26 语法结构标准](docs/e26语法结构标准.md)、[e26 现代新语法指南](docs/e26现代新语法指南.md)、[e26 通用属性系统规范](docs/e26通用属性系统规范.md)、[ERT 运行时说明](docs/ERT.md)、[全平台界面设计器](docs/全平台界面设计器.md)等文档 |
| `branding/` | OpenEasy / 易镜矢量标志（SVG）与图标渲染脚本 |

---

## 支持库生态

仓库 `thirdrt/` 收录了 55 个以上同 ABI 兼容或现代扩展支持库（完整清单见 [scripts/thirdrt.json](scripts/thirdrt.json) 与 [thirdrt/README.md](thirdrt/README.md)）：

- **基础与界面**：`win32`、`algui`、`algui_gauge`、`iext` / `iext2` / `iext3` / `iext5` / `iext6`、`eGrid`、`EChartBar`、`ExtMenu`、`CodeStyleEdit`、`HtmlView`、`Figures`、`ELogoPanel`、`EVectorAFrame`、`winworkspace`、`xplib`、`jedi`、`vclbase`、`edroptarget`、`ewizard`
- **网络与通信**：`internet`、`sock`、`ERawSock`、`ESSLayer`、`Exmlrpc`、`btdownload`、`downlib`、`pop3`、`WNet`、`EInterProcess`
- **数据、编码与文本**：`sqlite3`、`mysql`、`eDB`、`EDataStructure`、`EXMLParser`、`RegEx`、`DeelxRegEx`、`iconv`、`cncnv`、`CnCalendar`、`eCalc`、`dp1`、`eCompress`、`commobj`、`console`、`spec`
- **办公、多媒体与设备**：`eExcel2000`、`eWord2000`、`ePPT2000`（支持 WPS 回退）、`BmpOperate`、`eImgConverter`、`EdirectX`、`OPenGL`、`eMMedia`、`ESpeechEngine`、`twain`、`eAPI`、`EThread`、`shell`、`shellEx`、`script`
- **机器视觉与自动化**：`mvision`（Win32/Win64 机器识图、找图找色、点阵 OCR、键鼠与窗口管理）
- **Android 原生扩展**：`android_system`、`android_storage`、`android_service`、`android_media`（拍照/选图/扫码）、`android_qr`、`android_proto` 等，另有 26 个支持库同步支持 Linux x64 静态链接、20+ 个支持 Android 双架构静态链接

发行目录中的支持库统一采用单库单目录布局：

```text
bin/
├── easycl/easycl.exe
├── EasyLens.exe
├── EasyLibView.exe
├── libs/<库名>/
│   ├── lib.meta.json
│   └── native/{win32,win64,linux-x64-glibc,android-arm64-v8a,android-x86_64}/
└── sysroot/linux-x64-glibc/
```

---

## 从源码构建

### 1. 克隆仓库（含上游 AlGUI 子模块）

```bash
git clone --recursive https://github.com/AlongsCode/OpenEasy.git
cd OpenEasy
```

如果已克隆但未拉取子模块：

```bash
git submodule update --init --recursive
```

### 2. 环境准备

- **Windows（必需）**：Visual Studio 2022 / 2026（含“使用 C++ 的桌面开发”工作负载）、CMake 3.20+、Ninja、Python 3.10+、Rust 工具链（含 `i686-pc-windows-msvc` 与 `x86_64-pc-windows-msvc` 目标）。
- **Linux x64 交叉编译（可选）**：WSL（Ubuntu 24.04 + GCC/Ninja）以及上游 Debian **glibc 2.28** sysroot。  
  > 本源码仓库不提交编译好的 GNU/glibc 二进制文件；如需在 Windows 上交叉构建 Linux 目标，请从 Debian Buster 上游软件包准备 `tools/linux-x64-glibc-sysroot/`（参见 [scripts/linux-gui-sysroot.sh](scripts/linux-gui-sysroot.sh) 与 [scripts/build-linux-cxx.sh](scripts/build-linux-cxx.sh)）。
- **Android 构建（可选）**：Android NDK r26+（设置 `ANDROID_NDK_HOME`）与 Rust `aarch64-linux-android`、`x86_64-linux-android` 目标。

### 3. 一键构建与同步 `bin/`

在 PowerShell 中执行：

```powershell
# 重建编译器、易镜 IDE、ERT/Win32 运行时与支持库并同步至 bin/
.\scripts\sync-bin.ps1 -BuildEasycl -BuildIde -BuildRuntime -BuildThirdrt

# 仅复用已有构建产物同步至 bin/
.\scripts\sync-bin.ps1

# 单独构建指定 Windows 支持库（在对应位宽 VS 开发者终端中执行）
.\scripts\build-thirdrt.ps1 -Platform win64 -Libraries BmpOperate,mvision

# 单独重建 Windows x64 ERT 运行时
.\ert\build.ps1 -Ert -Target x86_64-pc-windows-msvc
```

### 4. 构建 Android 支持库

```powershell
.\scripts\sync-bin.ps1 -BuildAndroidLibraries
.\scripts\build-thirdrt.ps1 -Platform android -Libraries internet,sqlite3 -Jobs 4
```

### 5. 校验与回归

```powershell
.\scripts\sync-edk.ps1 -CheckOnly                                  # 校验 EDK 源码同步状态
python -X utf8 scripts/verify_release.py bin                       # 校验发行目录结构与导出符号
python -X utf8 scripts/test_matrix.py                              # 运行多目标构建矩阵测试
python -X utf8 scripts/test_semantics.py --bin bin --desktop-only  # 运行跨平台语义回归
```

---

## 开源协议与品牌说明

本项目采用**分层开源协议**，完整条款见 [LICENSE](LICENSE)、[NOTICE](NOTICE) 及 [LICENSES/](LICENSES/)：

| 模块 | 协议 | 说明 |
| --- | --- | --- |
| IDE（`ide_algui/app`）、编译器（`easycl` / `eobjparse` / `easy_lang`）、工具链脚本（`tools/`） | **GPL-3.0** | 防止闭源套壳换皮贩卖；**用本工具链编译出的用户程序不受传染，可自由闭源商用** |
| 核心运行时（`ert/`）、官方支持库（`thirdrt/`） | **MPL-2.0** | 允许用户程序静态/动态链接并闭源商用；若修改运行时或支持库本身源码，修改文件须开源回馈 |
| 支持库 SDK（`edk/`） | **Apache-2.0** | 允许开发开源或闭源支持库，分发时须保留 [NOTICE](NOTICE) 声明 |
| 界面引擎子模块（`ide_algui/algui/`） | **MIT** | 沿用上游 [AlGUI](https://github.com/AlongsCode/AlGUI) 许可证 |

> **品牌与图标保留**：开源协议仅涵盖代码版权，不包含商标权。“OpenEasy”、“易镜 / EasyLens”名称及 `branding/` 下的图标视觉资产保留全部权利，二次分发修改版时请更换产品名称与图标。

---

## 上游与依赖

本项目依赖以下上游开源组件：

- **[AlGUI](https://github.com/AlongsCode/AlGUI)**（MIT）：跨平台界面库，作为 git submodule 放在 `ide_algui/algui/`。
- **LLVM / Clang / LLD**（Apache-2.0 with LLVM Exception）：编译器后端与跨平台链接器。
- **GNU C Library (glibc 2.28) / GNU libiconv**（LGPL-2.1）：Linux x64 运行时基线与字符集转换。
- **其他第三方库**：`yyjson`、`SQLite`、`Scintilla`、`stb_image`、`libtorrent`、`memx`、`mimalloc`、`Tokio` 等，各自保留原有许可证，详见 [NOTICE](NOTICE)。

---

## 延伸阅读

- [docs/e26语法结构标准.md](docs/e26语法结构标准.md) —— 易语言 26（e26）工程结构、声明表、`.ui.ez` DSL 与完整 EBNF 语法标准
- [docs/e26现代新语法指南.md](docs/e26现代新语法指南.md) —— 异步协程、结构化并发、错误处理、定时任务、一等 JSON、`@对齐长度` 与条件编译指南
- [docs/e26通用属性系统规范.md](docs/e26通用属性系统规范.md) —— `.属性` / `@属性` 规范、全部内置与官方支持库属性表及 EDK 自定义扩展指南
- [tools/ai/AGENTS.md](tools/ai/AGENTS.md) —— 易镜内置 AI 助手规范与 6 套实操技能（`e26-modern-syntax` / `e26-attributes` 等）
- [CONTRIBUTING.md](CONTRIBUTING.md) —— 分支策略、局部构建、目录边界与 PR 提交流程
- [CHANGELOG.md](CHANGELOG.md) —— Beta 0.0.1 至最新版本的详细更新日志
- [docs/ERT.md](docs/ERT.md) —— ERT 核心运行时、平台宏与旧工程迁移指南
- [docs/全平台界面设计器.md](docs/全平台界面设计器.md) —— 全平台界面组件、JSON/CSS 与插件协议说明
- [edk/README.md](edk/README.md) · [edk/rust/README.md](edk/rust/README.md) · [edk/java/README.md](edk/java/README.md) —— C++ / Rust / Java-Kotlin 支持库开发手册
- [easycl/README.md](easycl/README.md) —— EasyCL 命令行选项与用法
