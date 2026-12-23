# ERT 与 Win32 支持库

默认构建产出跨平台核心 ERT，传统 Win32 控件与 Windows 专属服务拆分至 Win32 支持库（共用本目录 Rust 源码）。

## 产物与构建

在对应位宽的 VS Native Tools 命令行中执行：

```powershell
$target = 'x86_64-pc-windows-msvc' # x86 用 i686-pc-windows-msvc
.\ert\build.ps1 -Ert -Target $target
.\thirdrt\win32\build.ps1 -Target $target
.\ert\tests\verify_ert.ps1 -Extensions
.\ert\build.ps1 -Ert -Target x86_64-unknown-linux-gnu
```

Android 静态运行时（需设置 `ANDROID_NDK_HOME` 或 `-AndroidNdk`）：

```powershell
.\ert\build.ps1 -Ert -Target aarch64-linux-android
.\ert\build.ps1 -Ert -Target x86_64-linux-android
```

| 角色 | GUID | 产物 |
| --- | --- | --- |
| ERT 1.0 | `87258059a3ac402492c639ed2c6c1fa3` | `ert/out/ert/{win32,win64}/ert.{fne,lib}`、`{linux-x64-glibc,android-*}/libert_static.a` |
| Win32 1.0 | `207b557719734aceb6554da832b44d7e` | `thirdrt/win32/out/{win32,win64}/win32.{fne,_static.lib,_static.res}` |

静态 Win32 构建经 `thirdrt/win32/isolate.py` 隔离私有符号并重命名 `GetInterface` 前缀。旧工程迁移用 `ToBeDel/krnln.fne`（GUID `d09f2340818511d396f6aaf844c7e325`，6.0.1），需要时用 `.\ert\build.ps1 -Legacy -Target i686-pc-windows-msvc` 重建。

## 命令归属与启动释放

- `commands.tsv` 与 `build/commands.rs` 决定命令归属：ERT 保留 418 条跨平台命令及字段信息/JSON/错误信息/时钟类型与常量表；Win32 保留其余 384 条 Windows 专属命令（窗口控件、绘图打印、网络控件、COM、媒体、注册表、驱动器与对话框模板）。未归属槽位以 `HIDDEN | ERROR` 空占位。
- 启动顺序：ERT 发出 `SYS_NOTIFY_FUNCTION` 后按 Win32 GUID 调用 `query_window_service` 注册窗口服务（ABI 见 `edk/include/edk/window_service.hpp`），注册成功后再加载窗体数据；单进程同一线程只允许一个活动窗口服务，打印服务通过同线程 `query_printer_service` 获取。
- 关停顺序：ERT 先卸易包、执行用户清理回调、撤销窗口服务（Win32 释放窗体/菜单/图像/隐藏宿主/OLE），最后逆序发送 `FREE_LIB_DATA`。
- 传统扩展库（`eGrid`、`EChartBar`、`ExtMenu`、`iext`）中的历史绝对类型引用（菜单 `0x10003`、字体 `0x10004`、打印机 `0x10021`）由加载器按 Win32 实际库位重定位高 16 位。
