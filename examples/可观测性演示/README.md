# `eobs` 可观测性支持库例程

演示如何使用 `eobs`（可观测性支持库）配合 `internet` 构建结构化日志、请求追踪 `trace_id` 传递与 Prometheus `/metrics` 监控端点。

## 涵盖特性

- `日志记录器`：后台异步刷盘、JSON 格式输出、按天与按体积自动滚动切割、保留上限清理。
- 线程级追踪上下文：`生成追踪ID` / `置追踪ID` / `取追踪ID` / `清除追踪ID`，自动为日志注入 `"trace_id"`。
- `指标注册表`：`Counter`（请求总数）、`Gauge`（活跃协程/连接）、`Histogram`（耗时分桶）以及标准 Prometheus 0.0.4 `导出Prometheus文本()` 与 `导出JSON()`。
- 集成 `HTTP服务器`：暴露 `/ping`、`/health`、`/metrics` 端点并本机自动回环验证。

## 编译与运行

```powershell
# Win64 静态编译
bin\easycl\easycl.exe compile examples\可观测性演示\可观测性演示.eproj --x64 --static -o out\eobs_demo.exe
out\eobs_demo.exe

# 常驻监听模式（用浏览器或 Prometheus 访问 http://127.0.0.1:18081/metrics）
$env:SERVE="1"; out\eobs_demo.exe

# 交叉编译 Linux x64 静态可执行文件
bin\easycl\easycl.exe compile examples\可观测性演示\可观测性演示.eproj --linux-x64 --static -o out\eobs_demo_linux
```
