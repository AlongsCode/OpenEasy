# 消息队列支持库（`emq`）

跨平台纯 Rust NATS Core + JetStream 异步消息队列支持库（Windows / Linux / Android，动态 `.fne`/`.so` 与静态 `.lib`/`.a` 共用同一套源码构建）。

## 核心特性

1. **纯 Rust 异步 NATS Core 线协议引擎**
   - 完整实现 `INFO` / `CONNECT` / `PING` / `PONG` / `PUB` / `HPUB` / `SUB` / `UNSUB` / `MSG` / `HMSG` / `+OK` / `-ERR`。
   - 支持 `nats://`、`tls://`、`nats+tls://`（标准 STARTTLS 与 `?tls_first=1`），支持 `token`、`user:pass`、自定义 CA PEM（`?ca=...`）与 mTLS（`?cert=...&key=...`）。
   - 独立 Reader/Writer 全双工多路复用 + 断线指数退避自动重连与订阅恢复。
   - 共享通配符收件箱 `_INBOX.<uuid>.*` 实现零 `SUB`/`UNSUB` 往返的请求-回复（支持 503 No Responders 瞬时检测）。
2. **JetStream 持久化队列引擎**
   - `创建流` / `删除流`（`$JS.API.STREAM.CREATE.*` / `$JS.API.STREAM.DELETE.*`）。
   - `持久发布` / `异步持久发布`（返回原生 `JSON` `{stream, seq, duplicate}`，支持 `Nats-Msg-Id` 幂等去重）。
   - `创建消费者`（`ack_policy: "explicit"`, `deliver_policy: "all"`, `max_deliver`）。
   - `拉取消息` / `异步拉取消息`（`$JS.API.CONSUMER.MSG.NEXT.*` 长轮询拉取，返回 `队列消息`）。
   - `队列消息` 显式确认原语：`确认` (`+ACK`)、`拒绝([延迟重投毫秒])` (`-NAK` / `-NAK {"delay":ns}`)、`终止` (`+TERM`)、`续期` (`+WPI`)、`回复`、`取主题`、`取文本`、`取字节集`、`取JSON`、`取消息头JSON`、`取序号`、`是否有效`。
3. **声明式 `@消费队列` 启动期免注册自动消费（AttrSchema v2）**
   - 注册 `@消费队列`（`mq_consumer`，`hook_cmd_slot = 46`，`PASS_OWNER_ATTRS | ALLOW_ASYNC | ALLOW_FALLIBLE`）、`@消费组`（`mq_group`）与 `@消费流`（`mq_stream`）。
   - 调用 `消息队列客户端.启动自动消费 ()` 后自动建立 Core 队列组订阅或 JetStream 持久化拉取循环；支持同步与 `@异步` 子程序，正常返回自动 `+ACK`，`@可错误` 失败自动 `-NAK`。
   - `FREE_LIB_DATA` 卸载时自动停止全部后台消费循环。

## 构建与测试

```powershell
cargo test --manifest-path thirdrt/emq/Cargo.toml -- --test-threads=1
```
