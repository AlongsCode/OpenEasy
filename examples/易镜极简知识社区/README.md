# 易镜极简知识社区与云盘（全栈网站综合例程）

一个可直接编译运行的现代全栈 Web 应用样板工程，用纯 Easy 语言串联 OpenEasy **v0.3.0** 全套现代后端支持库：

- **`internet` v3.2**：声明式 `@路由前缀` / `@GET` / `@POST` / `@DELETE` / `@中间件`、JWT 登录鉴权、Gzip 压缩、CORS、静态托管现代单页前端、`挂载OpenAPI文档("/docs")` 零外网 CDN 离线接口调试页，以及可选 `启用RedisSession` / `启用Redis限流`。
- **`esql` v1.1**：版本化 SQL 目录迁移（`migrations/` + SHA-256 校验）、安全动态 `SQL查询构造器`（关键词模糊检索 + 分类筛选 + 排序 + 分页 + 计数）、慢 SQL 监控与 `@数据表` 实体定义。
- **`eobs` v1.0**：异步 JSON 滚动日志、请求级 `trace_id` 传递、标准 Prometheus `/metrics` 监控端点。
- **`es3` v1.0**：AWS SigV4 预签名直传/下载 URL 签发（支持 MinIO / 阿里云 OSS / 腾讯云 COS / R2）。
- **`Exmlrpc` v2.2**：内置 `@eRPC服务("portal")` / `@eRPC方法("stats")` 内部统计微服务。
- **`emq` v1.0**：声明式 `@消费队列("portal.post.created")` / `@消费组("portal_indexer")` 异步事件消费者。

## 零外部依赖快速启动（默认 SQLite 模式）

```powershell
# 推荐：直接在易镜 IDE 中打开 易镜极简知识社区.eproj 按 F5 运行；或命令行编译到例程目录：
bin\easycl\easycl.exe compile examples\易镜极简知识社区\易镜极简知识社区.eproj --x64 --static -o examples\易镜极简知识社区\fullstack_portal.exe

# 运行网站（默认监听 http://127.0.0.1:8080，零外部依赖直接打开浏览器即可使用）
examples\易镜极简知识社区\fullstack_portal.exe
```

> 若将编译产物放到其他目录（如 `out\fullstack_portal.exe`），只需指定 `$env:APP_ROOT="examples\易镜极简知识社区"` 即可自动加载 `migrations/` 与 `public/`。

启动后访问：
- 网站首页：`http://127.0.0.1:8080/`（内置体验账号 `demo` / `123456`，也可直接注册新账号）
- 离线 OpenAPI 文档：`http://127.0.0.1:8080/docs` 与 `/openapi.json`
- Prometheus 监控指标：`http://127.0.0.1:8080/metrics`

## 自检模式（CI / 基础验证）

```powershell
$env:SELF_CHECK="1"; ..\..\out\fullstack_portal.exe
```

## 切换生产级中间件集群（可选）

使用同目录的 `docker-compose.yml` 一键拉起 PostgreSQL + Redis + MinIO + NATS JetStream，再通过环境变量切换：

```powershell
docker compose up -d
$env:DATABASE_URL="postgres://portal:portal123@127.0.0.1:5432/portal"
$env:REDIS_URL="redis://127.0.0.1:6379/0"
$env:S3_ENDPOINT="http://127.0.0.1:9000"
$env:S3_ACCESS_KEY="minioadmin"
$env:S3_SECRET_KEY="minioadmin"
$env:S3_BUCKET="portal-files"
$env:NATS_URL="nats://127.0.0.1:4222"
..\..\out\fullstack_portal.exe
```

## 交叉编译 Linux x64 部署包

```powershell
bin\easycl\easycl.exe compile examples\易镜极简知识社区\易镜极简知识社区.eproj --linux-x64 --static -o out\fullstack_portal_linux
```
