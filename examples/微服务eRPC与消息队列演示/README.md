# `Exmlrpc`（eRPC 2.0 + TLS）与 `emq`（NATS/JetStream）微服务双引擎例程

演示现代 OpenEasy 后端如何组合使用两套分布式通信引擎：

1. **同步/协程内部 RPC（`Exmlrpc`）**：使用与 gRPC 对齐的新版 `@eRPC服务` / `@eRPC方法` / `@eRPC中间件` / `@eRPC事件` 属性，演示本机回环协程调用、`@可错误` 异常跨网传播，以及 TLS 1.3 / mTLS 启动与客户端配置写法。
2. **异步事件解耦（`emq`）**：使用声明式 `@消费队列` / `@消费组` / `@消费流` 钩子自动注册消费者（默认零依赖验证启动期钩子收集，配置 `NATS_URL` 后可直接联调真实 NATS + JetStream 持久化流）。

## 编译与运行

```powershell
# 零外部依赖直接运行（执行真实 eRPC 回环调用 + 验证 @消费队列 启动期钩子）
bin\easycl\easycl.exe compile examples\微服务eRPC与消息队列演示\微服务eRPC与消息队列演示.eproj --x64 --static -o out\microservices_demo.exe
out\microservices_demo.exe

# 可选：启动带 JetStream 的本地 NATS Server 联调真实持久化消费
docker run -d --name demo-nats -p 4222:4222 nats:2.10 -js
$env:NATS_URL="nats://127.0.0.1:4222"; out\microservices_demo.exe
```
