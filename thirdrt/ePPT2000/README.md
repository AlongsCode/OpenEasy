# ePPT2000（PowerPoint 2000 支持库）

基于 `edk/rust/crates/edk` 与 Win32 COM Automation（动态加载 `ole32` / `oleaut32`）的 Rust 实现，保留原版 22 个类型与 48 个命令。仅支持 Windows。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc> -OutDir <dir>`
- 测试：`cargo test --locked`
