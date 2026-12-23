# ESSLayer（保密通讯支持库）

Rust/EDK + Tokio 实现，兼容原版 ESSLayer 协议（RSA 握手 + DES/RC4 会话加密 + MD5 校验 + 防重放序号）与原命令槽，新增 `协程连接`（支持 `@异步` / `.尝试`）。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --locked -- --test-threads=1`
