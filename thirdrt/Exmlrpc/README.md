# Exmlrpc（远程服务支持库）

Rust/EDK + Tokio 实现，同时支持 ERPC 2.0（默认）与 ERPC 1.0（`EMSG` 协议），52 号槽新增 `协程连接`（支持 `@异步` / `.尝试`）。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --lib --locked -- --test-threads=1`
