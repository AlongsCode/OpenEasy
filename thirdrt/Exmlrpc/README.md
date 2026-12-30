# Exmlrpc（远程服务支持库）

Rust/EDK + Tokio 实现，同时支持 ERPC 2.0（默认）与 ERPC 1.0（`EMSG` 协议），内置声明式 `@eRPC服务` / `@eRPC方法` / `@eRPC中间件` / `@eRPC事件`（兼容历史 `@RPC*` 写法）；52 号槽为 `协程连接`（支持 `@异步` / `.尝试`），53/54 号槽提供 `启动TLS` / `配置TLS`（支持 TLS 1.3 与 mTLS 双向认证）。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --lib -- --test-threads=1`
