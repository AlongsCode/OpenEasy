# OpenEasy Mobile 社区扩展 SDK 与起步模板（`mobile_rt/sdk/`）

> **实验性目标声明**：移动端原生编译目标 **`安卓原生程序 (实验性)`**（`target: "AndroidApp"`，Jetpack Compose + Rust `MiniERT`）与 **`鸿蒙原生程序 (实验性)`**（`target: "HarmonyApp"`，HarmonyOS NEXT 严格模式 ArkUI + `@openeasy/mobile-rt` + Rust `MiniERT`）以及跨端目标 **`移动跨端原生程序（安卓 / 鸿蒙）(实验性)`**（`target: "MobileApp"`）当前均处于实验阶段。核心运行时持续完善中，欢迎社区通过本 SDK 共同建设原生移动生态。

本目录是 **OpenEasy Mobile 社区开发者 SDK 枢纽**，所有模板严格遵循 OpenEasy 统一 **Easy 纯 UTF-8 文本工程标准**（`*.eproj` + `*.win.ez` + `*.ui.ez`，清单统一写入 `"standard": "easy"`）：

- **零 WebView**：直接编译为原生 Android Jetpack Compose（Kotlin）与 HarmonyOS NEXT 严格模式 ArkUI（ArkTS）。
- **零反射**：外部 `.aar` / `.har` 绑定与原生 EDK `.so` 支持库全部采用静态强类型或标准 C-ABI 调度。
- **零硬编码色值**：界面样式统一消费毛玻璃主题令牌（浅瓷白 / 暖炭黑双主题自动响应）。

---

## 一、四层社区扩展架构（4 Community Extension Tiers）

OpenEasy Mobile 为社区开发者提供四层渐进式扩展通道，按业务需求择层接入、避免重复实现：

| 层级 | 扩展形态 | 适用场景 | 对应模板 / 规范 |
| :-: | --- | --- | --- |
| **Tier 1** | **纯中文 Easy 移动逻辑模块**（`*.ez`） | 无需编写 Kotlin、ArkTS 或 Rust，使用纯中文子程序与 `EMath`/`EText`/`EBytes`/`EDateTime`/`EJson` 编写业务工具模块，放入 `src/` 自动发现并在安卓与鸿蒙 **100% 同构复用** | [`templates/easy-mobile-module-starter/`](templates/easy-mobile-module-starter/) |
| **Tier 2** | **外部 `.aar` / `.har` 零反射薄封装**（`openeasy-bindgen`） | 直接复用现有 Android `.aar`/`.jar` 与 HarmonyOS `.har`/`.ets` 第三方生态库；自动提取 `.ebind.json` 清单、`*ThinBinding.{kt,ets}` 零反射封装与 `.e.d.txt` 声明存根，支持 `.引用外部库` 与 `eproj.externalBindings` | [`templates/aar-har-binding-starter/`](templates/aar-har-binding-starter/) |
| **Tier 3** | **跨平台原生 EDK `.so` 插件**（`MiniERT` 动态宿主） | 面向高性能算法、密码学、音视频或 C/Rust 既有库；实现零依赖标准 OpenEasy EDK C-ABI（`GetNewInf`、`NotifyLib`、`PfnExecuteCmd` 与宿主堆回调 `NRS_MALLOC(2024)` / `NRS_MFREE(2025)`），运行时经 `MiniErtNative.加载EDK支持库(...)` 动态装载（含 16 KB ELF 页对齐） | [`templates/edk-native-plugin-starter/`](templates/edk-native-plugin-starter/) |
| **Tier 4** | **Android / HarmonyOS OS 原生插件**（`:stdlib` ↔ `@openeasy/mobile-rt/stdlib`） | 仅用于强绑定移动操作系统硬件权限、相机/媒体管线、蓝牙 BLE、传感器与系统原生浮层的扩展；遵守零重复造轮子边界（HTTP `internet`、数据库 `esql`/`sqlite3`、AI `eonnx`、Protobuf `eproto`、S3 `es3`、MQ `emq`、可观测性 `eobs` 一律经 Tier 3 `MiniERT` EDK 复用） | [`../spec/mobile_stdlib.json`](../spec/mobile_stdlib.json) |

---

## 二、目录结构

```text
mobile_rt/sdk/
├── README.md                                  # 本指南（社区 SDK 总索引）
└── templates/
    ├── android-app-starter/                   # 安卓原生程序 (实验性) 起步工程
    │   ├── 示例安卓应用.eproj                  # Easy 工程清单（target: AndroidApp）
    │   └── src/
    │       ├── 主页面.win.ez                   # 页面状态、主题切换与 MiniERT 握手逻辑
    │       └── 主页面.ui.ez                    # 毛玻璃声明式界面（@后端: mobile）
    ├── harmony-app-starter/                   # 鸿蒙原生程序 (实验性) 起步工程
    │   ├── 示例鸿蒙应用.eproj                  # Easy 工程清单（target: HarmonyApp）
    │   └── src/
    │       ├── 主页面.win.ez                   # 页面状态、主题切换与 @openeasy/mobile-rt 对接
    │       └── 主页面.ui.ez                    # 毛玻璃声明式界面（@后端: mobile）
    ├── easy-mobile-module-starter/            # Tier 1：纯中文 Easy 跨端复用模块模板
    │   ├── README.md
    │   ├── 格式工具模块.e.d.txt                # IDE 补全与接口声明存根
    │   └── src/
    │       └── 格式工具模块.ez                 # 100% 双端同构纯中文工具子程序
    ├── edk-native-plugin-starter/             # Tier 3：零依赖跨平台 Rust EDK .so 插件模板
    │   ├── Cargo.toml                         # 独立 cdylib + rlib 工程（零第三方依赖）
    │   ├── src/lib.rs                         # GetNewInf / NotifyLib / edk_cmd_echo_upper + 单测
    │   ├── build-android.ps1                  # Android NDK arm64-v8a / x86_64 16KB 对齐交叉编译
    │   └── README.md
    └── aar-har-binding-starter/               # Tier 2：外部 .aar / .har 一键薄封装生成模板
        ├── bind.ps1                           # openeasy-bindgen 一键封装脚本
        └── README.md                          # .引用外部库 与 eproj.externalBindings 使用指南
```

---

## 三、环境前置条件

| 工具 / 组件 | 用途 | 说明 |
| --- | --- | --- |
| **Rust 工具链**（`rustc` / `cargo` 1.78+） | 构建 `openeasy-mobilec`、`openeasy-bindgen` 与 EDK `.so` 插件 | Android 交叉编译需安装 `rustup target add aarch64-linux-android x86_64-linux-android` |
| **`openeasy-mobilec`** | Easy 移动工程检查与双端原生代码发射 | 位于 `mobile_rt/compiler/`（`cargo build --manifest-path mobile_rt/compiler/Cargo.toml`） |
| **`openeasy-bindgen`** | 自动解析 `.aar` / `.har` 并生成零反射薄封装 | 位于 `mobile_rt/bindgen/`（`cargo build --manifest-path mobile_rt/bindgen/Cargo.toml`） |
| **Android JDK 17+ / NDK r27d** | 编译安卓 APK 与 16 KB 页对齐 EDK `.so` | 推荐配置环境变量 `ANDROID_NDK_HOME` |
| **Node.js 18+ / DevEco Studio** | 鸿蒙严苛 ArkTS 静态审计与 HAP 打包 | 对接 `@openeasy/mobile-rt`（`mobile_rt/harmony/`） |

---

## 四、快速上手（Quickstart）

### 1. 检查并编译 `安卓原生程序 (实验性)` 起步工程

```powershell
# 查看 Easy 工程元数据
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- inspect `
  mobile_rt/sdk/templates/android-app-starter/示例安卓应用.eproj

# 静态与跨端检查
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- check `
  mobile_rt/sdk/templates/android-app-starter/示例安卓应用.eproj --target android

# 发射 Android Jetpack Compose 原生代码（GeneratedMobileApp.kt）
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- compile `
  mobile_rt/sdk/templates/android-app-starter/示例安卓应用.eproj `
  --target android --out-android mobile_rt/target/sdk_android_out
```

### 2. 检查并编译 `鸿蒙原生程序 (实验性)` 起步工程

```powershell
# 静态检查并生成 HarmonyOS NEXT 严格模式 ArkUI（GeneratedMobileApp.ets）
cargo run --manifest-path mobile_rt/compiler/Cargo.toml -- compile `
  mobile_rt/sdk/templates/harmony-app-starter/示例鸿蒙应用.eproj `
  --target harmony --out-harmony mobile_rt/target/sdk_harmony_out

# 使用鸿蒙静态校验脚本验证（0 any / 0 unknown / 0 var / 0 硬编码色值 / 符号全匹配）
node mobile_rt/harmony/tests/verify_generated_ets.mjs `
  mobile_rt/target/sdk_harmony_out/GeneratedMobileApp.ets
```

### 3. 一键生成外部 `.aar` / `.har` 零反射绑定

```powershell
# Android AAR 示例
.\mobile_rt\sdk\templates\aar-har-binding-starter\bind.ps1 `
  -Mode aar -InputPath path\to\thirdparty.aar `
  -Package com.example.openeasy.bindings -OutDir .\bindings

# HarmonyOS HAR 示例
.\mobile_rt\sdk\templates\aar-har-binding-starter\bind.ps1 `
  -Mode har -InputPath mobile_rt\harmony `
  -Package "@openeasy/mobile-rt" -OutDir .\bindings
```

### 4. 本地测试并交叉编译 EDK `.so` 原生插件

```powershell
# 零告警静态检查与宿主内存路由单元测试（NRS_MALLOC / NRS_MFREE 零泄漏）
Push-Location mobile_rt\sdk\templates\edk-native-plugin-starter
$env:RUSTFLAGS = "-D warnings"
cargo test
# 交叉编译 Android arm64-v8a / x86_64 .so（需配置 ANDROID_NDK_HOME）
.\build-android.ps1
Pop-Location
```

---

## 五、配套规范参考

- 统一 Easy 移动 DSL 与组件映射规范：[`../spec/mobile_dsl_grammar.md`](../spec/mobile_dsl_grammar.md)
- 易镜 IDE 移动工程模板清单（`(实验性)` 声明）：[`../spec/project_templates.json`](../spec/project_templates.json)
- 移动核心支持库与标准库规范：[`../spec/mobile_core.json`](../spec/mobile_core.json) · [`../spec/mobile_stdlib.json`](../spec/mobile_stdlib.json)
- 外部绑定清单 Schema：[`../spec/ebind_schema.json`](../spec/ebind_schema.json)
