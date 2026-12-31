# eobs（可观测性支持库）

跨平台纯 Rust 可观测性支持库（Structured Logging + Trace Context + Prometheus Metrics），支持 Win32 / Win64 / Linux x64 / Android。

## 核心特性

- **结构化滚动日志（`日志记录器`）**：
  - 线程安全 `Arc` 句柄，支持跨线程复制与并发写入。
  - 有界通道（bounded channel）后台异步写盘线程，支持 `刷新()` 同步写入磁盘与 `关闭()` / `FREE_LIB_DATA` 排空后退出。
  - 支持 `json`（单行 NDJSON，适配 ELK / Loki）与 `text` 人类可读格式；支持中英文日志级别（`debug`/`调试`、`info`/`信息`、`warn`/`警告`、`error`/`错误`）。
  - 自动按天 + 按单文件大小（MB）滚动切分（`<prefix>-YYYY-MM-DD.log`、`.1.log` ...）并自动清理超出 `保留文件数` 的历史日志。
  - 线程级追踪上下文（`生成追踪ID` / `置追踪ID` / `取追踪ID` / `清除追踪ID`），自动为当前线程所有日志注入 `"trace_id"` 字段。
- **无锁 Prometheus 指标注册表（`指标注册表`）**：
  - 基于 `DashMap` + 原子浮点/原子计数实现的并发安全 `Counter`、`Gauge`、`Histogram`（默认提供标准 HTTP 延迟分桶 `[0.005, 0.01, 0.025, 0.05, 0.1, 0.25, 0.5, 1.0, 2.5, 5.0, 10.0]`）。
  - 任意标签集合自动按字典序规范化与 Prometheus 0.0.4 转义。
  - `导出Prometheus文本()` 严格输出 Prometheus 0.0.4 规范文本，可直接挂载到 `HTTP服务器` 的 `/metrics` 端点；`导出JSON()` 返回原生 `JSON` 结构化快照。

## 测试与构建

```powershell
cargo test --manifest-path thirdrt/eobs/Cargo.toml -- --test-threads=1
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\eobs -Name eobs -Target i686-pc-windows-msvc -OutDir thirdrt\eobs\out\win32
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\eobs -Name eobs -Target x86_64-pc-windows-msvc -OutDir thirdrt\eobs\out\win64
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\eobs -Name eobs -Target x86_64-unknown-linux-gnu -OutDir thirdrt\eobs\out\linux-x64-glibc
```
