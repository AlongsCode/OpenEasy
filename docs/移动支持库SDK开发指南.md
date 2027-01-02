# OpenEasy 移动支持库 SDK 开发指南

> **实验性目标声明**：本指南面向 OpenEasy 移动端原生目标 —— **`安卓原生程序 (实验性)`**（`AndroidApp` · Jetpack Compose + Kotlin + Rust `MiniERT` JNI）、**`鸿蒙原生程序 (实验性)`**（`HarmonyApp` · HarmonyOS NEXT 严格模式 ArkUI + `@openeasy/mobile-rt` + Rust `MiniERT` N-API）以及跨端目标 **`移动跨端原生程序（安卓 / 鸿蒙）(实验性)`**（`MobileApp`）。
>
> **SDK 起步模板枢纽**：[`mobile_rt/sdk/README.md`](../mobile_rt/sdk/README.md) · [`mobile_rt/sdk/templates/`](../mobile_rt/sdk/templates/)  
> **配套阅读**：[移动原生开发手册](移动原生开发手册.md) · [移动原生运行时设计](移动原生运行时设计.md) · [易语言（Easy）语法结构标准](Easy语言语法结构标准.md) · [模块发布与社区包管理指南](模块发布与社区包管理指南.md)

---

## 目录

1. [扩展体系总览与选型决策树](#1-扩展体系总览与选型决策树)
2. [路径一：三方 `.aar` / `.har` 零反射自动薄封装（推荐 80% 移动三方 SDK）](#2-路径一三方-aar--har-零反射自动薄封装推荐-80-移动三方-sdk)
3. [路径二：跨平台原生 EDK `.so` 支持库（经 `MiniERT` 运行期动态加载）](#3-路径二跨平台原生-edk-so-支持库经-miniert-运行期动态加载)
4. [路径三：纯中文 Easy 移动端模块（零原生代码门槛）](#4-路径三纯中文-easy-移动端模块零原生代码门槛)
5. [路径四：移动 OS 原生插件（Kotlin Compose / 鸿蒙 `@kit.*` 严格 ArkTS）](#5-路径四移动-os-原生插件kotlin-compose--鸿蒙-kit-严格-arkts)

---

## 1. 扩展体系总览与选型决策树

### 1.1 四条官方移动扩展路径概览

为了让社区开发者能够以最低成本对接既有移动生态、复用全平台原生算力并共建易镜中文支持库，OpenEasy Mobile 提供 **四条官方扩展路径**：

| 扩展路径 | 对应 SDK 模板 / 规范 | 开发语言 | 典型适用场景 | 性能与运行特征 |
| --- | --- | --- | --- | --- |
| **路径一：三方 `.aar` / `.har` 零反射薄封装** *(推荐 80% 移动三方 SDK)* | [`mobile_rt/sdk/templates/aar-har-binding-starter/`](../mobile_rt/sdk/templates/aar-har-binding-starter/) | `openeasy-bindgen` 自动生成（无需手写胶水） | 接入现有 Android `.aar`/`.jar` 或 HarmonyOS `.har`/`.ets`（支付、地图、推送、图表、工具库等） | 编译期静态绑定、**零反射**（0 `Class.forName` / 0 `Method.invoke`）、严格类型校验 |
| **路径二：跨平台原生 EDK `.so` 支持库** | [`mobile_rt/sdk/templates/edk-native-plugin-starter/`](../mobile_rt/sdk/templates/edk-native-plugin-starter/) · [`mobile_rt/edk_bridge/`](../mobile_rt/edk_bridge/) · `edk/easy/` | Rust / C / C++ / 纯 Easy（`edk/easy/`） | 高性能算力、密码学、协议编解码、数据库、AI 推理，或与桌面端 Windows/Linux 共用同一份支持库代码 | 标准 OpenEasy EDK C-ABI、16 KB 页对齐、经 `MiniERT` 动态 `dlopen` 装载且零内存泄漏 |
| **路径三：纯中文 Easy 移动端模块** | [`mobile_rt/sdk/templates/easy-mobile-module-starter/`](../mobile_rt/sdk/templates/easy-mobile-module-starter/) | 纯中文 Easy（`*.ez`） | 零原生代码门槛封装业务算法、校验器、格式化器、领域状态工具 | 通过 `sourceDir` 多文件自动发现，在安卓与鸿蒙 **100% 同构编译复用** |
| **路径四：移动 OS 原生插件** | [`mobile_rt/spec/mobile_stdlib.json`](../mobile_rt/spec/mobile_stdlib.json) | Android Kotlin Compose + HarmonyOS `@kit.*` 严格 ArkTS | 强绑定移动操作系统硬件权限、相机/图像管线、低功耗蓝牙、传感器与原生毛玻璃 UI 浮层 | 严守零冗余边界，双端 1:1 命名与语义一致，由 `verify_core.mjs` + Gradle 单测校验 |

### 1.2 选型决策树

```mermaid
flowchart TD
    Start["我要为 OpenEasy 移动端扩展能力"] --> Q1{"是否已有现成的 Android .aar\n或 HarmonyOS .har 三方 SDK？"}
    Q1 -->|是| P1["路径一：openeasy-bindgen\n三方 .aar / .har 零反射薄封装\n（覆盖约 80% 移动生态接入）"]
    Q1 -->|否| Q2{"是否需要 C/C++/Rust 原生性能\n或与 Windows/Linux 共享同一份库？"}
    Q2 -->|是| P2["路径二：跨平台原生 EDK .so\n实现标准 EDK C-ABI\n经 MiniERT 运行期动态加载"]
    Q2 -->|否| Q3{"是否强绑定移动 OS 硬件/权限/\n相机/BLE/系统原生 UI 管线？"}
    Q3 -->|是| P4["路径四：移动 OS 原生插件\nKotlin Compose + 鸿蒙 @kit.* 严格 ArkTS\n注册至 mobile_stdlib.json"]
    Q3 -->|否| P3["路径三：纯中文 Easy 移动模块\n零原生代码编写 *.ez + .e.d.txt\n双端 100% 同构自动发现"]
```

### 1.3 与仓库现有 4 套官方 EDK 体系的关系

OpenEasy 仓库在 `edk/` 下现已正式提供 **4 套官方 EDK（支持库开发套件）**，移动原生运行时 `MiniERT` 在二进制 ABI 层面与它们保持逐字节对齐：

| 官方 EDK | 仓库路径与参考文档 | 定位与核心特性 |
| --- | --- | --- |
| **C++23 EDK** | [`edk/include/`](../edk/include/) · [`edk/README.md`](../edk/README.md) · [`edk/include/edk/abi.hpp`](../edk/include/edk/abi.hpp) | 桌面与全平台 C++ 支持库标准 ABI 定义，支持动态 `.fne` 与静态库同源构建 |
| **Rust EDK** | [`edk/rust/`](../edk/rust/) · [`edk/rust/README.md`](../edk/rust/README.md) · [`edk/rust/crates/edk-abi/src/lib.rs`](../edk/rust/crates/edk-abi/src/lib.rs) | 面向 `thirdrt/*` 与社区 Rust 原生库的零依赖 ABI crate 与声明宏，跨桌面与移动端 `MiniERT` |
| **Java EDK** | [`edk/java/`](../edk/java/) · [`edk/java/README.md`](../edk/java/README.md) | 面向 Java / Kotlin Android 支持库与 JVM 桥接的声明式封装规范 |
| **纯 Easy 易语言 EDK（E-EDK）** | **`edk/easy/`** | 新增的纯 Easy 易语言原生支持库 SDK：**零 `置入代码`**，通过 `平台整数型` + `调用子程序` 实现跨 32/64 位架构 ABI 兼容，可同时兼容**桌面端 ERT** 与**移动端 `MiniERT`** |

> **如何区分 `edk/easy/`（纯 Easy 原生 EDK）与路径三（纯中文 Easy 移动端模块）**：
> - 若希望用纯 Easy 易语言源码编写符合标准 EDK C-ABI 的**原生二进制支持库**（零 `置入代码`，借助 `平台整数型` 与 `调用子程序` 跨架构对接宿主回调），并同时在**桌面端 ERT 与移动端 `MiniERT`** 中复用，请直接使用官方易语言 EDK **`edk/easy/`**。
> - 若仅面向移动端应用（**`安卓原生程序 (实验性)`** 与 **`鸿蒙原生程序 (实验性)`**）封装纯业务规则、格式化器与领域工具，并希望由 `openeasy-mobilec` 通过 `sourceDir` 自动发现且直接编译为 Kotlin / 严格模式 ArkTS，则优先采用**路径三**（[`easy-mobile-module-starter`](../mobile_rt/sdk/templates/easy-mobile-module-starter/)），并可结合[《模块发布与社区包管理指南》](模块发布与社区包管理指南.md)进行版本化分发。

---

## 2. 路径一：三方 `.aar` / `.har` 零反射自动薄封装（推荐 80% 移动三方 SDK）

当你要接入已有的 Android `.aar` / `.jar` 或 HarmonyOS `.har` / `.ets` 第三方库时，**不要手写反射胶水**，也不要把它们强行搬进核心运行时；直接使用 `openeasy-bindgen` 自动抽取公开类与方法签名，一键产出零反射薄封装。

### 2.1 `openeasy-bindgen` 完整 CLI 参数手册

构建工具：

```powershell
cargo build --manifest-path mobile_rt/bindgen/Cargo.toml
```

#### Android `.aar` / `.jar` 模式

```powershell
openeasy-bindgen aar <path/to/lib.aar> `
  --out <输出目录> `
  [--name <库标识别名>] `
  [--package <生成的Kotlin薄封装包名>] `
  [--filter <Java/Kotlin包名前缀过滤>] `
  [--max-classes <最大导出类数量>]
```

#### HarmonyOS `.har` / `.ets` 目录模式

```powershell
openeasy-bindgen har <path/to/har_archive_or_dir> `
  --out <输出目录> `
  [--name <库标识别名>] `
  [--package <OHPM包名或导入模块标识>] `
  [--filter <模块或类前缀过滤>] `
  [--max-classes <最大导出类数量>]
```

| 参数 | 短选项 | 默认值 | 说明 |
| --- | :---: | --- | --- |
| `--out <dir>` | `-o` | 必填 | 绑定产物输出目录（自动创建） |
| `--name <alias>` | — | 从文件名推断 | 生成文件名前缀与 `.ebind.json` 的 `name`（例如 `androidx_math` → `AndroidxMathThinBinding.kt`） |
| `--package <pkg>` | `-p` | Android 默认 `com.openeasy.mobile.bindings`；HarmonyOS 自动读 `oh-package.json5` | Android 侧指定生成的 `*ThinBinding.kt` 所属 Kotlin 包名；HarmonyOS 侧指定原始 `.har` 的模块导入标识（如 `@vendor/kit`） |
| `--filter <prefix>` | — | 不过滤 | 仅提取指定包前缀下的公开类（强烈建议对大型 `.aar` 使用，如 `--filter androidx.core.math`） |
| `--max-classes <N>` | — | 不限制 | 限制最多导出的公开类数量，避免生成冗余封装 |

#### 一键模板脚本（`bind.ps1`）

[`mobile_rt/sdk/templates/aar-har-binding-starter/bind.ps1`](../mobile_rt/sdk/templates/aar-har-binding-starter/bind.ps1) 自动定位 `PATH` 或 `mobile_rt/bindgen/` 中的 `openeasy-bindgen` 并打印产物清单：

```powershell
# 1. 提取 Android 第三方 .aar（例如 androidx.core 的 MathUtils）
.\mobile_rt\sdk\templates\aar-har-binding-starter\bind.ps1 `
  -Mode aar `
  -InputPath path\to\core-1.15.0.aar `
  -Filter androidx.core.math `
  -Package com.openeasy.mobile.bindings `
  -Name androidx_math `
  -OutDir .\bindings

# 2. 提取 HarmonyOS 第三方 .har 或模块目录
.\mobile_rt\sdk\templates\aar-har-binding-starter\bind.ps1 `
  -Mode har `
  -InputPath path\to\vendor-kit-har `
  -Package "@vendor/kit" `
  -Name vendor_kit `
  -MaxClasses 30 `
  -OutDir .\bindings
```

### 2.2 生成的 3 个产物详解

每次运行 `openeasy-bindgen` 都会在 `--out` 目录下精确生成 3 个配套文件：

#### 1. `<name>.ebind.json`（机器可读绑定清单，遵循 [`ebind_schema.json`](../mobile_rt/spec/ebind_schema.json)）

由 `openeasy-mobilec` 在编译期读取，用于做类/方法存在性校验、重载参数匹配、平台归属编译检查与代码生成：

```json
{
  "schemaVersion": "1.0",
  "name": "androidx_math",
  "packageName": "androidx.core",
  "bindingPackage": "com.openeasy.mobile.bindings",
  "bindingObjectName": "AndroidxMathThinBinding",
  "platform": "android",
  "summary": { "classCount": 1, "methodCount": 17 },
  "classes": [
    {
      "name": "MathUtils",
      "qualifiedName": "androidx.core.math.MathUtils",
      "kind": "class",
      "methods": [
        {
          "name": "clamp",
          "openEasyName": "MathUtils_clamp",
          "isStatic": true,
          "isConstructor": false,
          "params": [
            { "name": "arg0", "type": "整数型", "canonicalType": "int", "nativeType": "I" },
            { "name": "arg1", "type": "整数型", "canonicalType": "int", "nativeType": "I" },
            { "name": "arg2", "type": "整数型", "canonicalType": "int", "nativeType": "I" }
          ],
          "returnType": "整数型",
          "nativeSignature": "(III)I",
          "directCallPath": "androidx.core.math.MathUtils.clamp"
        }
      ]
    }
  ]
}
```

#### 2. `<PascalName>ThinBinding.kt` / `<PascalName>ThinBinding.ets`（零反射薄封装源码）

以下节选自真实范例 [`mobile_rt/examples/外部库直调演示/bindings/AndroidxMathThinBinding.kt`](../mobile_rt/examples/外部库直调演示/bindings/AndroidxMathThinBinding.kt)，每个方法都直接静态委托给原库，**没有任何反射调用**：

```kotlin
package com.openeasy.mobile.bindings

object AndroidxMathThinBinding {
    @JvmStatic
    fun MathUtils_clamp(arg0: Int, arg1: Int, arg2: Int): Int =
        androidx.core.math.MathUtils.clamp(arg0, arg1, arg2)

    object MathUtils {
        @JvmStatic
        fun clamp(arg0: Int, arg1: Int, arg2: Int): Int =
            androidx.core.math.MathUtils.clamp(arg0, arg1, arg2)
    }
}
```

HarmonyOS 侧生成的 `*ThinBinding.ets` 同样全程遵循严格模式 ArkTS（0 `any`、0 `unknown`、0 `var`），导出 `<Class>Binding` 供生成的 `GeneratedMobileApp.ets` 直接静态 `import`。

#### 3. `<name>.e.d.txt`（中文 IDE 声明存根）

以易镜纯文本声明格式列出所有提取出的类、方法、中文类型参数与返回值，供易镜 IDE 补全与文档提示使用。

### 2.3 在 `*.eproj` 与 `*.win.ez` 中调用及跨平台条件编译守卫实战

完整集成范例请直接查阅 [`mobile_rt/examples/外部库直调演示/`](../mobile_rt/examples/外部库直调演示/)。接入支持两种互补方式：

- **工程级声明**（`*.eproj` 的 `externalBindings`）：

```json
"externalBindings": [
  {
    "alias": "安卓数学库",
    "manifest": "bindings/androidx_math.ebind.json",
    "platform": "android"
  }
]
```

- **文件级声明**（`src/主页面.win.ez` 文件头 `.引用外部库`，路径相对当前源文件）：

```e
.版本 2
.移动程序 外部库直调演示, com.openeasy.mobile.binddemo
.程序集 窗口程序集_主页面
.引用支持库 移动核心
.引用支持库 移动界面
.引用外部库 安卓数学库, “../bindings/androidx_math.ebind.json”

@状态 原始输入值, 整数型, 135
@状态 限幅结果, 整数型, 100

.子程序 执行外部限幅计算
' 必须使用条件编译隔离单平台 .aar / .har 绑定调用！
.条件判断开始 (安卓)
    ' 支持 <别名>.<openEasyName>(...) 或 <别名>.<类名>.<方法名>(...) 两种写法
    限幅结果 ＝ 安卓数学库.MathUtils_clamp (原始输入值, 0, 100)
.条件默认
    ' 鸿蒙端调用 .har 绑定或使用双端通用核心库命令
    限幅结果 ＝ EMath.夹紧 (原始输入值, 0, 100)
.条件判断结束
```

> **编译期平台能力检查**：若 `.ebind.json` 标记为 `"platform": "android"`，却未包裹在 `.条件判断开始 (安卓)`（或兼容的 `#如果 平台 ＝ 安卓`）块内，`openeasy-mobilec check --target both` 会立即拒绝编译并指出精确行号与修复建议。

### 2.4 原生工程打包集成

- **Android（`安卓原生程序 (实验性)`）**：将 `<Name>ThinBinding.kt` 放入与 `--package` 匹配的源码目录（如 `src/main/java/com/openeasy/mobile/bindings/`），并在模块 `build.gradle.kts` 保留目标 `.aar` 依赖即可。
- **HarmonyOS（`鸿蒙原生程序 (实验性)`）**：在 `oh-package.json5` 引入目标 `.har` 依赖，将 `<Name>ThinBinding.ets` 放置于生成的 `GeneratedMobileApp.ets` 对应的模块路径，并通过 `node mobile_rt/harmony/tests/verify_generated_ets.mjs` 验证严格 ArkTS 卫生。

---

## 3. 路径二：跨平台原生 EDK `.so` 支持库（经 `MiniERT` 运行期动态加载）

如果你要编写高性能底层算法（如密码学、图像处理、协议编解码、嵌入式存储、推理引擎），或者希望**一份 Rust / C++ / 纯 Easy（`edk/easy/`）支持库源码同时服务 Windows、Linux、`安卓原生程序 (实验性)` 与 `鸿蒙原生程序 (实验性)`**，请走原生 EDK `.so` 路径。

### 3.1 EDK C-ABI 内存与布局硬规范

移动端 `MiniERT`（[`mobile_rt/miniert/src/abi.rs`](../mobile_rt/miniert/src/abi.rs) · [`mobile_rt/miniert/src/edk_loader/mod.rs`](../mobile_rt/miniert/src/edk_loader/mod.rs)）与仓库标准 EDK（`edk/include/edk/abi.hpp` · `edk/rust/crates/edk-abi/src/lib.rs` · `edk/easy/`）保持**逐字节一致**。任何动态 EDK `.so` 都必须满足以下硬性规范：

#### 1. `MDataInf` 结构体紧凑布局（`#[repr(C, packed(1))]`）

| 架构位宽 | `size_of::<MDataValue>()` | `size_of::<MDataInf>()` | `offset_of!(MDataInf, dt_data_type)` | 注意事项 |
| --- | :---: | :---: | :---: | --- |
| **64 位**（`arm64-v8a` / `x86_64` / `aarch64-ohos`） | **16 B** | **20 B** | **+16** | `packed(1)` 结构读写必须使用 `ptr::read_unaligned` / `ptr::write_unaligned` |
| **32 位**（`armeabi-v7a` / `x86`） | **8 B** | **12 B** | **+8** | 强烈建议在 `lib.rs` 中写入 `const _` 编译期 `size_of` / `offset_of!` 静态断言 |

#### 2. 标准数据类型与版本常量

| 常量名 | 精确数值 | 含义 |
| --- | --- | --- |
| `LIB_FORMAT_VER` | `2026_0101` | OpenEasy 现代支持库描述表格式版本 |
| `LANG_UTF8` | `5` | 现代全平台 UTF-8 文本编码标识 |
| `OS_ALL` | `0xF000_0000` | 跨平台支持位掩码 |
| `SDT_NULL` | `0` | 空返回值 |
| `SDT_TEXT` | `0x8000_0004` (`make_sdt(4, 0)`) | 以 `\0` 结尾的 UTF-8 C 字符串指针（由宿主堆分配） |
| `SDT_BIN` | `0x8000_0005` (`make_sdt(5, 0)`) | 字节集指针：前 8 字节头 `[1u32, payload_len_u32]` + 载荷字节（由宿主堆分配） |

#### 3. 必须导出的 C 符号与生命周期通知协议

支持库必须导出以下 `#[no_mangle] pub extern "C"` 符号：
- **`GetNewInf() -> *const EdkLibDescriptor`**：返回静态描述表（包含 `format_ver`、`name`、`guid`、`major_ver`/`minor_ver`、`os_flags`、`lang_id`、`notify_lib` 函数指针、`cmd_count`、`cmds` 命令表数组指针）。
- **`NotifyLib(msg: i32, param1: usize, param2: usize) -> usize`**：接收宿主生命周期通知。
- **`PfnExecuteCmd(ret_data: *mut MDataInf, arg_count: i32, arg_inf: *mut MDataInf)`**：命令执行入口。

| 方向 | 通知码常量 | 精确数值 | 契约说明 |
| --- | --- | :---: | --- |
| 宿主 → 库 | `NL_SYS_NOTIFY_FUNCTION` | **`1`** | `param1` 传入宿主 `PfnNotifySys` 回调指针；若 `param1 == 0` 必须返回 `NR_ERR`（`!0usize`），否则原子保存并返回 `NR_OK`（`0`） |
| 宿主 → 库 | `NL_FREE_LIB_DATA` | **`6`** | 卸载 `.so`（`dlclose`）前触发，释放库内全局状态并清空保存的 `PfnNotifySys` |
| 库 → 宿主 | `NRS_MALLOC` | **`2024`** | 从宿主受追踪分配器申请 `param1` 字节**零初始化**堆内存 |
| 库 → 宿主 | `NRS_MFREE` | **`2025`** | 释放通过 `NRS_MALLOC` / `NRS_MREALLOC` 分配的内存（`param1` 为指针） |
| 库 → 宿主 | `NRS_MREALLOC` | **`2026`** | 扩容/重分配宿主堆内存（`param1` 旧指针，`param2` 新大小） |
| 库 → 宿主 | `NRS_FREE_ARY` | **`2023`** | 释放数组缓冲区（`param1` 数据类型，`param2` 数组指针） |
| 库 → 宿主 | `NRS_RUNTIME_ERR` | **`2027`** | 上报以 `\0` 结尾的 UTF-8 运行时错误文本（`param1` 为 C 字符串指针） |
| 库 → 宿主 | `NAS_GET_LANG_ID` | **`1004`** | 查询当前运行时字符串编码 ID（`MiniERT` 固定返回 `LANG_UTF8 = 5`） |

> **内存所有权规则**：所有通过 `ret_data` 返回给宿主的 `SDT_TEXT` 或 `SDT_BIN` 缓冲区，**必须 100% 通过 `PfnNotifySys(NRS_MALLOC, ...)` 申请**，严禁返回 libc `malloc`、Rust `Box::into_raw` 或栈上指针！若命令中途出错，插件必须立刻调用 `PfnNotifySys(NRS_MFREE, ptr, 0)` 释放已申请的临时缓冲，再通过 `NRS_RUNTIME_ERR(2027)` 上报错误。

### 3.2 从 `edk-native-plugin-starter` 零依赖开发与 16 KB 对齐交叉编译

仓库已提供**零第三方依赖、零 `openeasy-miniert` 编译期耦合**的独立 Rust 模板：[`mobile_rt/sdk/templates/edk-native-plugin-starter/`](../mobile_rt/sdk/templates/edk-native-plugin-starter/)。

```text
edk-native-plugin-starter/
├── Cargo.toml         # 独立 [workspace]，crate-type = ["cdylib", "rlib"]，[dependencies] 为空
├── src/lib.rs         # 自包含 ABI 定义 + 编译期布局断言 + GetNewInf / NotifyLib / edk_cmd_echo_upper + 模拟宿主单测
├── build-android.ps1  # Android NDK r27d arm64-v8a & x86_64 16KB 页对齐交叉编译脚本
└── README.md
```

> 若需参考包含 `SDT_BIN`、`NRS_MREALLOC(2026)` 多次扩容、`NRS_FREE_ARY(2023)` 与 `NAS_GET_LANG_ID(1004)` 的多命令进阶范例，请同步查阅 [`mobile_rt/edk_bridge/crates/edk-sample-fne/`](../mobile_rt/edk_bridge/crates/edk-sample-fne/) 与宿主测试 [`mobile_rt/edk_bridge/crates/edk-mobile-host/`](../mobile_rt/edk_bridge/crates/edk-mobile-host/)。

#### 第 1 步：本机零告警检查与模拟宿主单测

模板 `src/lib.rs` 内置了模拟 `MiniERT` 宿主分配器（追踪 `NRS_MALLOC` / `NRS_MFREE` 配对数）的单元测试：

```powershell
Push-Location mobile_rt\sdk\templates\edk-native-plugin-starter
$env:RUSTFLAGS = "-D warnings"
cargo check
cargo test
Pop-Location
```

#### 第 2 步：交叉编译 16 KB 页对齐 Android `.so`（`arm64-v8a` & `x86_64`）

```powershell
# 首次需安装 Rust Android 编译目标
rustup target add aarch64-linux-android x86_64-linux-android

# 编译 arm64-v8a 与 x86_64 动态库（内置 -C link-arg=-Wl,-z,max-page-size=16384）
Push-Location mobile_rt\sdk\templates\edk-native-plugin-starter
.\build-android.ps1 -NdkRoot $env:ANDROID_NDK_HOME -ApiLevel 28
Pop-Location
```

脚本会自动产出以下产物，并通过 `llvm-nm -D --defined-only` 验证导出符号包含 `GetNewInf`、`NotifyLib` 与 `edk_cmd_*`：
- `out/android/arm64-v8a/libopeneasy_edk_plugin_starter.so`
- `out/android/x86_64/libopeneasy_edk_plugin_starter.so`

#### 第 3 步：HarmonyOS NEXT 交叉编译指引

配置 HarmonyOS NDK clang 链接器后，在同一份零依赖 Rust 源码上执行：

```powershell
cargo build --release --target aarch64-unknown-linux-ohos
```

即可输出同等 EDK C-ABI 的鸿蒙 `.so`，放入鸿蒙工程 `libs/arm64-v8a/` 供 `MiniErtNapi` 动态装载。

### 3.3 运行期动态加载调用与千次压测零泄漏验收标准

#### 打包部署要点

- **Android**：将编译好的 `.so` 复制到应用模块的 `src/main/jniLibs/arm64-v8a/` 与 `src/main/jniLibs/x86_64/`，并在应用 `build.gradle.kts` 中开启：
  ```kotlin
  packaging { jniLibs { useLegacyPackaging = true } }
  ```
  使 Android 安装时将 `.so` 提取到 `context.applicationInfo.nativeLibraryDir`，供运行期 `dlopen`。
- **HarmonyOS**：将 `.so` 放入 `libs/arm64-v8a/`，并确保 `EntryAbility` 启动时已调用 `MiniErtNapi.绑定原生模块(...)`。

#### 运行期中文调用代码

无需重新编译 `libopeneasy_miniert.so`，应用在运行期即可动态加载、调用与卸载任意符合 EDK ABI 的社区 `.so`：

```e
.子程序 运行原生EDK插件
    .参数 库文件完整路径, 文本型
    .局部变量 加载响应, 文本型
    .局部变量 句柄, 长整数型
    .局部变量 调用响应, 文本型
    .局部变量 输出文本, 文本型
    .局部变量 剩余库数, 整数型

    ' 1. dlopen + GetNewInf + NotifyLib(NL_SYS_NOTIFY_FUNCTION) 自动握手
    加载响应 ＝ MiniErtNative.加载EDK支持库 (库文件完整路径)
    句柄 ＝ EJson.解析 (加载响应).取整数 (“handle”, 0)

    如果真 (句柄 > 0)
        ' 2. 支持按注册名 ("echo_upper")、中文显示名 ("回显大写") 或导出符号 ("edk_cmd_echo_upper") 调用
        调用响应 ＝ MiniErtNative.调用EDK文本命令 (句柄, “echo_upper”, [“Hello 易镜 2026”])
        输出文本 ＝ EJson.解析 (调用响应).取文本 (“text”, “”)

        ' 3. 发送 NL_FREE_LIB_DATA(6) 并 dlclose 安全卸载
        MiniErtNative.卸载EDK支持库 (句柄)
        剩余库数 ＝ MiniErtNative.已加载EDK库数 ()
    如果真结束
```

#### 千次压测零泄漏验收标准

任何准备向社区发布的原生 EDK `.so` 插件，发布前必须满足以下 **4 条硬性验收指标**（参考 `mobile_rt/miniert/src/edk_loader/mod.rs`、`mobile_rt/edk_bridge/` 与 `mobile_rt/android/demo-app/.../MainActivity.kt`）：

1. **单次调用零增量**：解析 `MiniErtNative.调用EDK文本命令(...)` 返回的 JSON，断言 `ok == true`、`active_blocks_delta == 0`、`active_bytes_delta == 0`。
2. **千次连续压测零泄漏**：在循环中连续执行 **1,000 次**跨 ABI 字符串/字节集命令调用（包含中文多字节 UTF-8、空串、长文本与非法参数错误路径），比对循环前后 `MiniErtNative.取内存统计()` 的 `active_blocks` 与 `active_bytes` 差值**严格等于 `0`**。
3. **异常路径零泄漏**：传入错误参数个数或错误 `DataType` 时，插件须通过 `NRS_RUNTIME_ERR(2027)` 返回友好错误且不崩溃、不泄漏已申请的宿主堆块。
4. **生命周期洁净卸载**：调用 `MiniErtNative.卸载EDK支持库(句柄)` 返回 `真`，插件收到 `NL_FREE_LIB_DATA(6)` 并清空全局回调，`MiniErtNative.已加载EDK库数()` 正确递减归零；同时在无原生 `.so` 的主机 JVM 单测环境中（参考 [`MiniErtEdkBridgeTest.kt`](../mobile_rt/android/core/src/test/java/com/openeasy/mobile/core/MiniErtEdkBridgeTest.kt)）安全降级不抛 `UnsatisfiedLinkError`。

---

## 4. 路径三：纯中文 Easy 移动端模块（零原生代码门槛）

如果你只想把业务规则、数据格式化、参数校验、状态评分等逻辑抽离为可跨项目复用的支持模块，**不需要写一行 Kotlin、ArkTS 或 Rust**——直接编写纯中文 Easy 模块（`*.ez` + `.e.d.txt`）即可在 **`安卓原生程序 (实验性)`** 与 **`鸿蒙原生程序 (实验性)`** 间 100% 同构复用。

### 4.1 工作原理：`sourceDir` 自动多文件发现

`openeasy-mobilec` 加载 `*.eproj` 时，会自动递归扫描 `sourceDir`（默认 `src/`）下的所有附加 `*.ez` 文件（按相对 POSIX 路径确定性排序），将其 `.子程序` 合并进工程 AST 并统一做静态类型检查与双端原生代码发射。

### 4.2 从 `easy-mobile-module-starter` 创建纯中文模块

官方起步模板位于 [`mobile_rt/sdk/templates/easy-mobile-module-starter/`](../mobile_rt/sdk/templates/easy-mobile-module-starter/)：

```text
easy-mobile-module-starter/
├── README.md                 # 模块接入与使用说明
├── 格式工具模块.e.d.txt        # 易镜 IDE 补全与接口声明存根
└── src/
    └── 格式工具模块.ez        # 纯中文 100% 双端同构业务子程序
```

#### 源码实现示例（`src/格式工具模块.ez`）

```e
.版本 2
.程序集 格式工具模块
.引用支持库 移动核心

.子程序 格式化分数等级, 文本型
    .参数 原始分数, 整数型
    .局部变量 规范分, 整数型
    规范分 ＝ EMath.取整 (EMath.夹紧 (到双精度 (原始分数), 0.0, 100.0))
    如果 (规范分 >= 90)
        返回 (“A · 优秀（” + 到文本 (规范分) + “ 分）”)
    否则如果 (规范分 >= 80)
        返回 (“B · 良好（” + 到文本 (规范分) + “ 分）”)
    否则如果 (规范分 >= 60)
        返回 (“C · 合格（” + 到文本 (规范分) + “ 分）”)
    否则
        返回 (“D · 需加强（” + 到文本 (规范分) + “ 分）”)
    如果结束
```

#### 配套声明存根（`格式工具模块.e.d.txt`）

随包提供 `.e.d.txt` 声明存根，供易镜 IDE 代码提示、悬停文档与社区包索引读取：

```text
.版本 2
.模块声明 格式工具模块, "com.example.openeasy.format", "安卓|鸿蒙", "1.0.0"
; 源码文件: src/格式工具模块.ez
; 适用目标: 安卓原生程序 (实验性) | 鸿蒙原生程序 (实验性)

.子程序 格式化分数等级, 文本型, 公开, "将分数夹紧至 0..100 并格式化为 A/B/C/D 等级标签"
    .参数 原始分数, 整数型, , "待评级的原始整数分数"
```

### 4.3 工程接入与纯中文模块 4 条规范

将 `src/格式工具模块.ez` 复制到业务工程的 `src/`（或 `src/modules/`）下，在 `src/主页面.win.ez` 中即可直接调用 `格式化分数等级 (88)`，随后执行 `openeasy-mobilec check <工程.eproj> --target both` 即可完成双端检查。

**编写高质量纯中文模块的 4 条规范**：
1. **优先调用双端同构核心库**：`EMath`、`EText`、`EBytes`（通用命令）、`EDateTime`、`EJson`、`MiniErtNative` 均双端 1:1 一致。
2. **单端命令必须加条件编译守卫**：若模块内调用了单端独占命令或单平台 `.aar`/`.har` 绑定，必须包裹在 `.条件判断开始 (安卓)` / `.条件判断 (鸿蒙)` / `.条件判断结束` 内。
3. **保持无副作用纯逻辑**：复用模块只暴露 `.子程序`，避免擅自声明顶层 `@状态` 污染宿主页面状态空间。
4. **配套语义化版本与文档**：按[《模块发布与社区包管理指南》](模块发布与社区包管理指南.md)维护版本号、`.e.d.txt` 与双端测试用例。

---

## 5. 路径四：移动 OS 原生插件（Kotlin Compose / 鸿蒙 `@kit.*` 严格 ArkTS）

仅当你需要扩展**强绑定移动操作系统硬件、系统权限、多媒体/相机管线、低功耗蓝牙、传感器或原生毛玻璃 UI 组件**时，才应走路径四（即扩展 `:stdlib` ↔ `@openeasy/mobile-rt/stdlib` 或 `:ui` ↔ `@openeasy/mobile-rt/ui`）。

> **避免重复实现约束**：以下 8 类全平台能力（`internet`、`esql`、`sqlite3`、`eonnx`、`eproto`、`es3`、`emq`、`eobs`）已由仓库 `thirdrt/*` 经 `MiniERT` 原生 EDK 覆盖，**严禁在路径四中用 Kotlin / ArkTS 重复实现第二套轮子**。

### 5.1 双端目录结构与 1:1 一致性规范

| 维度 | Android 侧（`安卓原生程序 (实验性)`） | HarmonyOS 侧（`鸿蒙原生程序 (实验性)`） |
| --- | --- | --- |
| 源码目录 | `mobile_rt/android/stdlib/src/main/java/com/openeasy/mobile/stdlib/` | `mobile_rt/harmony/src/main/ets/stdlib/` |
| 导出入口 | Kotlin 包 `com.openeasy.mobile.stdlib` | 必须在 [`mobile_rt/harmony/Index.ets`](../mobile_rt/harmony/Index.ets) 显式 `export` |
| 系统能力 API | AndroidX / Android SDK（需要 `Context` 的方法可在 `emit_kotlin.rs` 自动注入） | HarmonyOS NEXT API 12+ `@kit.*`（如 `@kit.AbilityKit`、`@kit.ConnectivityKit`、`@kit.ArkUI`） |
| 可测试性设计 | JUnit 单元测试位于 `mobile_rt/android/stdlib/src/test/` | 参照 `EPermission.ets` / `EBluetooth.ets`，将 `@kit.*` 系统调用封装为**可插拔适配器接口**，使纯算法与约定可在 Node 24 下零设备运行 |
| 命名与语义一致 | 中文类名与方法名（如 `E权限.是否已授权`、`E蓝牙.取信号等级文本`） | **必须与 Android 1:1 同名同语义**；如因 OS 特性存在单端独占方法（如 `取安卓权限名` vs `取鸿蒙权限名`），须在 `mobile_stdlib.json` 明确标注单端 `platforms` |

### 5.2 HarmonyOS NEXT 严格模式 ArkTS 7 条强制约束

HarmonyOS NEXT 编译器与仓库校验脚本 [`verify_generated_ets.mjs`](../mobile_rt/harmony/tests/verify_generated_ets.mjs) / [`verify_core.mjs`](../mobile_rt/harmony/tests/verify_core.mjs) 对所有 `.ets` 文件强制执行以下约束：

1. **0 `any`、0 `unknown`**：所有属性、形参、局部变量、回调函数与返回值必须具有显式静态类型。
2. **0 `var`**：一律使用 `const` 或 `let`。
3. **0 `for..in`**：遍历数组或集合请使用标准索引 `for (let i: number = 0; i < arr.length; i++)` 或 `for..of`。
4. **显式 `build(): void`**：所有 `@Component` 自定义组件必须显式声明 `build(): void` 返回类型。
5. **0 硬编码主题色值**：所有 UI 组件必须通过 `@Prop 主题: E主题色板 = 取当前主题色板()` 消费 Pulsr 语义色板（浅瓷白 / 暖炭黑），禁止出现 `#F2F1EE`、`#0E0E10` 等十六进制颜色字面量。
6. **导出表全匹配**：页面或 `openeasy-mobilec` 从 `@openeasy/mobile-rt` 导入的每个符号都必须在 `mobile_rt/harmony/Index.ets` 中有对应导出。
7. **结构对称与无副作用**：所有 `{}` / `()` / `[]` 与模板字符串严格配对，不在模块顶层假设必定存在真实设备上下文。

### 5.3 元数据注册与编译器联动

完成双端代码编写后，按以下顺序注册元数据：

1. **注册到 [`mobile_rt/spec/mobile_stdlib.json`](../mobile_rt/spec/mobile_stdlib.json)**：
   - 在 `modules[]` 中新增模块条目，声明 `id`、`displayName`、`androidModule: ":stdlib"`、`harmonySubpath: "@openeasy/mobile-rt/stdlib"`、`types[]` 与 `commands[]`。
   - 对每条命令准确标注 `platforms`（双端同构填 `["android", "harmony"]`；单端独占填 `["android"]` 或 `["harmony"]`，`openeasy-mobilec check` 将自动为独占命令执行编译期平台检查）。
2. **如新增 DSL 声明式 UI 组件**（可选）：
   - 同步更新 `mobile_rt/compiler/src/ast.rs`（容器/叶子/浮层登记）、`checker.rs`（属性与回调检查）、`emit_kotlin.rs`、`emit_arkts.rs` 与 `mobile_rt/spec/mobile_dsl_grammar.md`。
3. **补充双端测试**：
   - Android：在 `mobile_rt/android/stdlib/src/test/` 新增 JUnit 单元测试。
   - HarmonyOS：在 `mobile_rt/harmony/tests/verify_core.mjs` 中补充算法同构校验与双端 API 符号对账。

### 5.4 发布前验收清单

提交 PR 或发布社区原生插件前，请依次执行以下命令并确认全部通过：

```powershell
# 1. HarmonyOS 核心与标准库运行时自检（Node 24+，含严格 ArkTS 卫生与双端符号/色板对账）
node mobile_rt/harmony/tests/verify_core.mjs

# 2. 若新增或改动了页面发射代码，验证生成的 .ets 页面卫生与导出匹配
node mobile_rt/harmony/tests/verify_generated_ets.mjs <路径/GeneratedMobileApp.ets>

# 3. 完整 5 阶段回归检查（Rust -D warnings + 示例编译 + Bindgen + 鸿蒙静态检查 + Android 单测与 APK 构建）
.\mobile_rt\scripts\verify_mobile_rt.ps1

# 4. （可选，连接安卓真机/模拟器时）实机安装、UI 树验证、8/8 自检与 logcat 零崩溃验收
.\mobile_rt\scripts\test_android_device.ps1
```

| 验收项 | 通过标准 |
| --- | --- |
| Rust 编译器 / Bindgen / MiniERT / EDK Bridge | `RUSTFLAGS="-D warnings"` 下 `cargo test` 零告警、100% 通过 |
| 跨端平台能力编译检查 | 单端独占 API 未加条件编译时被 `openeasy-mobilec check` 精准拦截；加条件分支后双端编译通过 |
| HarmonyOS 严格 ArkTS 卫生 | `verify_core.mjs` 与 `verify_generated_ets.mjs` 全部通过（0 `any`/`unknown`/`var`/`for..in`/硬编码色值） |
| Android 单元测试与打包 | `:core:testDebugUnitTest`、`:stdlib:testDebugUnitTest` 与全部 Debug APK 组装成功 |
| 稳定性与边界标注 | 文档、模板与清单中均明确标注 **`安卓原生程序 (实验性)`** / **`鸿蒙原生程序 (实验性)`** 且严守零冗余边界 |
