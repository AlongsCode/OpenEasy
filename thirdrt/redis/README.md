# redis（Redis支持库）

跨平台纯 Rust 异步 Redis 支持库（EDK + `edk::tokio_rt` + `rustls`），支持 Win32 / Win64 / Linux x64 / Android。

## 核心特性

- **纯 Rust RESP2/RESP3 异步协议引擎**：零额外重型依赖，支持明文 `redis://`、TLS `rediss://`、`host:port` 简写、ACL 认证与 `SELECT` 选库、断线自动重连连接池、单 RTT `Pipeline` 与集群 `MOVED`/`ASK` 重定向基础。
- **`@异步` / `@可错误` 协程**：`异步连接`、`异步置文本`、`异步取文本`、`异步发布`、`异步执行JSON` 全部基于 `edk::tokio_rt::spawn_async_fallible` 实现 panic-safe 非阻塞桥接。
- **零样板结构体直存（`ArgState::RECEIVE_STRUCT_DESC`）**：`置结构` / `取到结构` 支持静态反射描述表 v1/v2 与 `@Redis前缀` 自动键前缀拼接。
- **启动期免注册 `@订阅频道`（`AttrSchema` v2 `hook_cmd_slot`）**：编译器自动将标注 `@订阅频道` 的同步或 `@异步` 子程序注册到隐藏槽位 54（`_Redis钩子注册`），调用 `启动自动订阅()` 后自动区分 `SUBSCRIBE` / `PSUBSCRIBE` 并回调目标子程序。

## 测试与构建

```powershell
cargo test --manifest-path thirdrt/redis/Cargo.toml -- --test-threads=1
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\redis -Name redis -Target i686-pc-windows-msvc -OutDir thirdrt\redis\out\win32
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\redis -Name redis -Target x86_64-pc-windows-msvc -OutDir thirdrt\redis\out\win64
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\redis -Name redis -Target x86_64-unknown-linux-gnu -OutDir thirdrt\redis\out\linux-x64-glibc
```
