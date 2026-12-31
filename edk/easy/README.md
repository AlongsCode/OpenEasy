# `edk/easy` — 纯易语言（`e26`）官方支持库 SDK（OpenEasy 第 4 套官方 EDK）

面向 **EasyCL / ERT / MiniERT** 的纯 `e26` 易语言支持库开发套件，与 **C++23（`edk/include/`）**、**Rust（`edk/rust/`）** 和 **Java / Kotlin（`edk/java/`）** 并列为 OpenEasy 四大官方 EDK：

| 官方 EDK | 目录 | 语言 | 典型定位 |
| --- | --- | --- | --- |
| C++23 EDK | `edk/include/` | C++20/23 | 系统原生封装、Win32/POSIX 底层库、头文件零样板反射 |
| Rust EDK | `edk/rust/` | Rust | 内存安全现代网络/异步/加密/数据库核心支持库 |
| Java / Kotlin EDK | `edk/java/` | Java / Kotlin | Android 生态 AAR / Maven / Gradle 桥接支持库 |
| **EasyLanguage (`e26`) EDK** | **`edk/easy/`** | **纯 `e26` 易语言** | **零 C++/Rust 门槛、100% 中文易语言编写跨架构支持库（动态 `.fne`/`.dll`/`.so` 与 `--static-lib` 静态归档同源构建）** |

---

## 核心理念：零 `置入代码`，全架构同源编译

传统易语言写底层回调或指针桥接时往往依赖 x86 硬编码机器码（`置入代码`），导致一旦切换 **Win64 (x64)**、**Linux x64** 或 **Android ARM64 (MiniERT)** 便彻底失效。

`edk/easy/` 全程 **零 `置入代码`**，仅依赖现代 `e26` 与 `ert` 内置跨架构原语，同一份源码即可经 LLVM 后端编译到全部目标平台：

- **指针宽度整数**：`平台整数型`（`intptr_t`）与 `平台正整数型`（`uintptr_t`），32 位自动为 4 字节、64 位自动为 8 字节。
- **C-ABI 结构体对齐**：`.属性 对齐长度, 1`（对应 `#pragma pack(1)`）与 `.属性 对齐长度, 自然`（对应目标平台 C ABI 自然对齐）。
- **编译期 ABI 尺寸**：`取数据类型标准尺寸 (“EDK_MDATA_INF”)` 编译期静态折叠为精确 `sizeof`（32 位 = `12`，64 位 = `20`）。
- **跨架构调用约定**：`.属性 调用约定, 系统调用`（对应 `EDK_ABI_STDCALL`：Win32 x86 为 `__stdcall`，x64/Linux/Android 为标准 C ABI）与 `.属性 调用约定, C调用`（对应 `EDK_ABI_CDECL`）。
- **类型安全间接调用与内存封送**：`调用子程序`（分发 `PfnNotifySys`）、`取子程序地址`、`读自内存`、`写到内存`、`取变量地址`、`取变量数据地址`。

---

## 目录结构

```text
edk/easy/
├── README.md                           # 本说明文档
├── edk_easy.eproj                      # e26 易模块工程清单（target: WinModule）
├── src/
│   ├── edk_abi_consts.const.ez         # EDK ABI 常量表（与 abi.hpp / MiniERT 逐值一致）
│   ├── edk_abi_types.type.ez           # 跨位宽 C-ABI 结构体（EDK_MDATA_INF / ARG / CMD / LIB_INFO）
│   └── edk_host.ez                     # 宿主通知、宿主堆内存、UTF-8 文本克隆与参数/返回值封送助手
└── examples/
    └── demo_easy_lib/                  # 完整可运行的纯 e26 支持库示例
        ├── demo_easy_lib.eproj         # WinDll 工程清单（动态与 --static-lib 同源）
        ├── build.ps1                   # 一键构建 edk_easy.ec + 多架构动态/静态产物
        └── src/
            ├── demo_abi.const.ez       # 示例自包含 ABI 常量
            ├── demo_abi.type.ez        # 示例自包含 ABI 结构体
            └── demo_easy_lib.ez        # 导出 GetNewInf / ProcessNotifyLib / 命令实现
```

---

## C-ABI 布局不变量（逐字节对齐 `edk/include/edk/abi.hpp` & `MiniERT`）

| 结构体 | 对齐属性 | 32 位尺寸（x86 / armv7a） | 64 位尺寸（x64 / arm64） | 关键字段偏移 |
| --- | --- | --- | --- | --- |
| `EDK_MDATA_INF` | `@对齐长度, 1` | **12 字节** | **20 字节** | `数据类型` (`m_dtDataType`)：32 位 `+8` / 64 位 `+16` |
| `EDK_ARG_INFO` | `@对齐长度, 自然` | **24 字节** | **40 字节** | `参数状态` (`m_dwState`)：32 位 `+0x14` / 64 位 `+0x20` |
| `EDK_CMD_INFO` | `@对齐长度, 自然` | **36 字节** | **56 字节** | `命令状态` (`m_wState`)：32 位 `+0x0E` / 64 位 `+0x1A` |
| `EDK_LIB_INFO` | `@对齐长度, 自然` | **144 字节** | **264 字节** | `库通知回调指针` (`m_pfnNotify`)：32 位 `+0x78` / 64 位 `+0xD8` |
| `EDK_LIB_CONST_INFO` | `@对齐长度, 自然` | **32 字节** | **48 字节** | `数值` (`m_dbValue`) 自然 8 字节对齐 |
| `EDK_MDATA` | `@对齐长度, 自然` | **8 字节** | **16 字节** | `数据指针` + `数据尺寸` |

> 可随时调用 `EDK_校验ABI布局 ()` 在当前目标架构上校验 `EDK_MDATA_INF`、`EDK_ARG_INFO`、`EDK_CMD_INFO` 与 `EDK_LIB_INFO` 的真实 `取数据类型标准尺寸`。

---

## 公开助手 API 速查（`src/edk_host.ez`）

| 子程序 | 签名 | 说明 |
| --- | --- | --- |
| `EDK_初始化宿主` | `(宿主通知地址: 平台整数型)` | 在 `ProcessNotifyLib` 收到 `#EDK_NL_SYS_NOTIFY_FUNCTION (1)` 时登记 `PfnNotifySys` |
| `EDK_取宿主通知地址` | `() -> 平台整数型` | 读取已登记的宿主 `PfnNotifySys` 指针 |
| `EDK_通知宿主` | `(消息号: 整数型, 参数1: 平台整数型, 参数2: 平台整数型) -> 平台整数型` | 通过跨平台 `调用子程序` 分发宿主通知 |
| `EDK_申请内存` | `(字节数: 平台整数型) -> 平台整数型` | 宿主堆分配（`NRS_MALLOC = 2024`） |
| `EDK_重分配内存` | `(旧指针: 平台整数型, 新字节数: 平台整数型) -> 平台整数型` | 宿主堆重分配（`NRS_MREALLOC = 2026`） |
| `EDK_释放内存` | `(指针: 平台整数型)` | 宿主堆释放（`NRS_MFREE = 2025`） |
| `EDK_取宿主编码` | `() -> 整数型` | 查询宿主语言编码（`NAS_GET_LANG_ID = 1004`，`5=UTF-8`、`1=GBK`） |
| `EDK_取运行形态` | `() -> 整数型` | 查询运行形态（`NRS_GET_PRG_TYPE = 2030`） |
| `EDK_报告运行错误` | `(错误文本: 文本型)` | 上报 UTF-8 运行时错误（`NRS_RUNTIME_ERR = 2027`） |
| `EDK_克隆UTF8文本到宿主堆` | `(内容: 文本型) -> 平台整数型` | 通过 `NRS_MALLOC` 分配 `len + 1` 并写入 UTF-8 字节与 `\0` |
| `EDK_写返回整数` / `长整数` / `逻辑` / `文本` | `(返回值指针: 平台整数型, 值)` | 向 `pRetData` 写入对应 `SDT_*` 返回值槽位 |
| `EDK_读参数整数` / `长整数` / `文本` | `(参数表指针: 平台整数型, 索引: 整数型)` | 按 0 基索引读取 `pArgInf[索引]`，自动兼容值传递与参考传递（`DT_IS_VAR`） |
| `EDK_取MDATA槽位尺寸` | `() -> 整数型` | 返回 `取数据类型标准尺寸 (“EDK_MDATA_INF”)`（32 位 `12` / 64 位 `20`） |
| `EDK_校验ABI布局` | `() -> 逻辑型` | 校验核心 ABI 结构体尺寸是否与目标架构逐字节对齐 |

---

## 构建与使用方式

### 1. 编译 `edk_easy` 易模块（供其他 `e26` 支持库工程引用）

```powershell
# 校验语法与语义
.\bin\easycl\easycl.exe check .\edk\easy\edk_easy.eproj

# 编译为可复用的 .ec 易模块
.\bin\easycl\easycl.exe compile .\edk\easy\edk_easy.eproj -o .\out\edk_easy.ec

# 或按目标架构编译为静态归档（Windows x86 / x64 / Linux x64 / Android ARM64）
.\bin\easycl\easycl.exe compile .\edk\easy\edk_easy.eproj --static-lib -o .\out\edk_easy_x86.lib
.\bin\easycl\easycl.exe compile .\edk\easy\edk_easy.eproj --x64 --static-lib -o .\out\edk_easy_x64.lib
.\bin\easycl\easycl.exe compile .\edk\easy\edk_easy.eproj --linux-x64 --static-lib -o .\out\libedk_easy.a
```

在自己的纯 `e26` 支持库工程（`*.eproj`）中直接引用 `edk_easy.ec`：

```json
{
  "standard": "e26",
  "name": "my_easy_lib",
  "version": "1.0.0.0",
  "target": "WinDll",
  "sourceDir": "src",
  "libraries": [{ "stem": "ert", "minVersion": "1.0" }],
  "modules": [{ "path": "edk_easy.ec", "alias": "edk_easy" }]
}
```

### 2. 一键构建纯 `e26` 示例支持库（`examples/demo_easy_lib/`）

```powershell
# 同时构建 edk_easy.ec 与 x86 / x64 动态 (.dll / .fne) + 静态 (_static.lib)
powershell -ExecutionPolicy Bypass -File .\edk\easy\examples\demo_easy_lib\build.ps1

# 单独构建 Linux x64 静态归档 (libdemo_easy_lib_static.a)
powershell -ExecutionPolicy Bypass -File .\edk\easy\examples\demo_easy_lib\build.ps1 -Arch linux-x64

# 构建 Android ARM64 (MiniERT 目标，需配置 ANDROID_NDK_HOME)
powershell -ExecutionPolicy Bypass -File .\edk\easy\examples\demo_easy_lib\build.ps1 -Arch android-arm64
```

也可以直接用 `easycl.exe` 编译 `demo_easy_lib.eproj`：

```powershell
.\bin\easycl\easycl.exe compile .\edk\easy\examples\demo_easy_lib\demo_easy_lib.eproj --x64 -o .\out\demo_easy_lib.dll
.\bin\easycl\easycl.exe compile .\edk\easy\examples\demo_easy_lib\demo_easy_lib.eproj --x64 --static-lib -o .\out\demo_easy_lib_static.lib
```
