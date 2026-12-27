# `edk-rs` — Rust 支持库 SDK

只依赖 Rust `std` 与本工作区 crate（无外部 crates.io 依赖）的易语言支持库 SDK，同一份源码可构建动态 `.fne` 与静态 `_static.lib` / `lib*_static.a`，支持 Windows x86/x64 与跨平台静态库目标。

## 目录结构

- `crates/edk-abi/`：`no_std` C ABI 定义，与 `edk/include/edk/abi.hpp` 逐字节对齐，含编译期尺寸与偏移校验。
- `crates/edk-macros/`：过程宏 crate，提供 `#[edk_cmd(...)]`。
- `crates/edk/`：高层封装（`host`、`marshal`、`props`、`gui`、纯 Win32 FFI 的 `ui`、`edk_library!` 等）。
- `tools/isolate_staticlib.py`：Rust 静态库内部符号隔离脚本（自动随 `fne-scaffold` 打包到生成工程的 `sdk/rust/tools/`）。
- `examples/demo_rs/`：动态 `.fne` / 静态 `_static.lib` 及 Win32 控件（`RustBadge`、`RustEditBox`）示例。

## 要点

- **命令宏 `#[edk_cmd]`**：自动推导 `i32`/`i64`/`f64`/`bool`/`&str`/`String`/`&[u8]`/`Bytes`/`DateTime`/`IntPtr`/`Option<T>`/`ByRef`/`ArrayRef`/`Variadic`/`Vec<T>`/`Result<T, E>` 的元数据标志，外层包裹 `catch_unwind`，将 panic 或 `Err` 转交 `NRS_RUNTIME_ERR`。
- **动静态双模**：默认 `cdylib` 仅导出无修饰 `GetNewInf`；`--features static-lib` 省略 `GetNewInf` 并关闭 `NL_GET_CMD_FUNC_NAMES` 符号表（便于裁剪未引用命令名），按 `symbol` 导出命令、`<stem>_ProcessNotifyLib` 及由 `edk_unit_interface!` 生成的控件 `GetInterface` 符号（x86 `_<stem>_GetInterface_<EgName>@4` / x64 `<stem>_GetInterface_<EgName>`）。
- **Win32 控件封装（`edk::ui`）**：直接调 Win32/ComCtl32 FFI。`WindowHandleBase` 在 x86 `+0x1C` 镜像 `HWND` 以兼容旧版 32 位 `CWnd::m_hWnd` 读取；`UnitRegistry` 优先走宿主 `NotifySys(1007)`，无宿主支持时回退自有包装；`attach_child_reflection` 优先直连容器反射（`WM_EDK_QUERY_REFLECT`），否则挂引用计数父窗口反射子类。参考 `examples/demo_rs/src/rust_edit.rs`。
- **异步命令**：声明 `CommandState::ASYNC | CommandState::FALLIBLE`，调用 [`edk::host::AsyncTask::new`](crates/edk/src/host.rs) 并将任务 ID 写入 64 位返回值（宿主无异步表时返回 0）。每个路径在释放锁后调用一次 `complete_bool` / `complete_i64` / `fail`，可用 `is_done` 检测取消。参考 `thirdrt/Exmlrpc/src/client.rs` 与 `thirdrt/downlib/src/task.rs`。
- **多 Rust 静态库链接**：链接多个独立 Rust `staticlib` 会出现 `std` / `panic_unwind` 符号重复；`tools/isolate_staticlib.py`（依赖 Python 3 与 `rustup component add llvm-tools`）会将内部符号隔离为 `__edk_<库名>_` 前缀并仅保留公开命令、通知和组件 `GetInterface` 符号，`fne-scaffold` 与 `demo_rs/build.ps1` 均会自动调用。

## 示例

```rust
use edk::{edk_cmd, edk_const_text, edk_library};
use edk::abi::Lang;

#[edk_cmd(name = "两数相加", eg = "add", category = 1, explain = "返回两数之和", symbol = "my_lib_fnAdd")]
pub fn add(#[arg("数值甲", "第一个整数")] a: i32, #[arg("数值乙", "第二个整数")] b: i32) -> i32 {
    a.wrapping_add(b)
}

#[edk_cmd(name = "安全除法", eg = "checked_div", category = 1, symbol = "my_lib_fnCheckedDiv")]
pub fn checked_div(a: i32, b: i32) -> Result<i32, String> {
    if b == 0 { Err("除数不能为零".into()) } else { Ok(a / b) }
}

edk_library! {
    stem: my_lib,
    name: "我的Rust支持库",
    guid: "{12345678-90AB-CDEF-1234-567890ABCDEF}",
    version: (1, 0, 0),
    language: Lang::UTF8,
    explain: "UTF-8 Rust 支持库",
    author: "OpenEasyCore",
    categories: ["基础命令"],
    commands: [add_edk_cmd, checked_div_edk_cmd],
    constants: [edk_const_text!("版本", "VERSION", "1.0.0", "库版本")],
    data_types: [],
}
```

## 构建与测试

```powershell
cargo test --manifest-path edk/rust/Cargo.toml
powershell -ExecutionPolicy Bypass -File edk\rust\examples\demo_rs\build.ps1
```

`demo_rs/build.ps1` 同时测试并构建 x86 与 x64 的 `demo_rs.fne` 和 `demo_rs_static.lib`（`+crt-static`），输出在 `examples/demo_rs/out/{x86,x64}`。静态链接时随 `NL_GET_DEPENDENT_LIBS` 链接系统库：`user32.lib gdi32.lib comctl32.lib ws2_32.lib userenv.lib bcrypt.lib ntdll.lib synchronization.lib advapi32.lib`。
