# ert（ERT / Win32 核心运行时）

基于仓库共用的 Rust EDK（`../edk/rust/`），同源构建三种变体：
- 默认 `ert`（跨平台公共运行时：`ert.fne` / `ert_static.lib` / `libert_static.a`）
- `win32-provider`（Win32 基础支持库：`win32.fne` / `win32_static.lib`，注册表见 `../thirdrt/win32/`）
- 无默认特性 `--no-default-features`（仅 `easy_migrate` 转换旧 `.e` 工程用的 x86 `krnln.fne`）

构建与架构详见 [ERT.md](ERT.md)。

## 目录结构

- `commands.tsv`：命令注册清单（编号、名、原符号、生成符号、源位置、所属类型）。`build/commands.rs` 据此按 feature 生成有序 `COMMANDS` 表、类型成员槽位以及 `ert_`/`win32_` 导出符号。
- `src/commands/`：按功能/类型分组的命令定义与入口（`ert_*.rs` 仅含跨平台命令，`win32_*.rs` 仅含 Win32 专属命令）。
- `src/types/`：数据类型与 Win32 组件实现（ERT 仅编译 `ert/types.rs` 引用的 4 个跨平台类型）。
- `src/runtime/`：运行时核心（程序上下文、内存/通知、EDB、文件/锁、JSON/yyjson、异步协程、定时器、图像编解码、拼音、Win32 UI 宿主与通用工具）。
- `native/com_variant/`：Windows COM / Variant C++20 静态桥接库（仅非 ERT Windows 构建）。
- `source_debug/`：Linux 源码调试运行时。

## 构建

```powershell
.\build.ps1 -Ert -Target x86_64-pc-windows-msvc        # ERT（Win64；Win32 用 i686-pc-windows-msvc）
.\build.ps1 -Ert -Target x86_64-unknown-linux-gnu      # Linux x64 静态库
.\build.ps1 -Win32Provider -Target x86_64-pc-windows-msvc
.\build.ps1 -Legacy -Target i686-pc-windows-msvc       # 旧工程迁移专用 x86 krnln.fne
```

Windows 目标统一通过 `build.ps1` 开启 `+crt-static`；JSON 解析编入 `../easycl/third_party/yyjson`。

## 路径、文件锁与原生窗口服务

- **运行目录**：正式运行返回可执行文件目录；Windows IDE 源码调试已保存工程时，`EASY_IDE_DEBUG_SOURCE` 将用户运行目录（`取运行目录`、`NRS_GET_EXE_PATH_STR`、`NAS_GET_PATH(UserExeDir)`）、进程当前目录（`SetCurrentDirectoryW`）以及默认 DLL 搜索目录（`SetDllDirectoryW` 与默认 `dll_search_path`）一并指向工程目录，执行文件名与 `SystemDir` 仍指实际程序。
- **Unix 文件锁与时间**：Linux/macOS 使用 OFD 文件描述级锁隔离同进程句柄（缺 OFD 支持的内核/文件系统会打开失败）；本地时间走 `localtime_r`（`src/runtime/unix.c`），交叉编译通过 `CC_<target>` / `AR_<target>` 指定工具。
- **原生窗口服务（通知 1050）**：Windows 通过 `edk/gui.hpp` 或 `edk::gui` 查询 Win32 薄封装（示例见 `examples/gui.rs`，回归见 `tests/gui_basic_test.cpp`）；Linux 当前返回空。
