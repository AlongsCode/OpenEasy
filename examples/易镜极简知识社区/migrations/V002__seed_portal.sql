INSERT OR IGNORE INTO users (username, password_hash, role, created_at) VALUES
    ('demo', 'openeasy-portal-salt:123456', 'admin', '2026-12-30 12:00:00');

INSERT INTO posts (title, category, summary, content, author, views, created_at) VALUES
    ('欢迎来到易镜极简知识社区（OpenEasy v0.3.0）', 'announcement', '纯 Easy 语言编写的全栈 Web 后端，零依赖单二进制启动，内置离线 OpenAPI 与 Prometheus 监控。', '本示例工程完整展示了如何用 OpenEasy v0.3.0 现代后端支持库（internet v3.2 + esql v1.1 + eobs + es3 + emq + Exmlrpc）构建生产级 Web 应用。\n\n你可以直接在页面中筛选搜索、注册登录、发布或删除文章、离线签发 S3 直传预签名 URL，也可以点击右上角查看离线 OpenAPI 调试文档 (/docs) 与 Prometheus 监控指标 (/metrics)。', 'Along', 328, '2026-12-30 10:00:00'),
    ('使用 esql SQL查询构造器告别手拼 SQL 注入风险', 'database', '支持可选条件自动跳过、模糊检索、范围筛选、防注入白名单排序与分页，一套代码兼容 SQLite / MySQL / PostgreSQL。', '在后台管理与社区列表页中，动态多条件筛选是最常见的需求。\n\nesql v1.1 提供的 SQL查询构造器 可以把前端传入的 keyword、category、sort、page 等参数安全绑定为参数化查询，同时一键产出对应的 COUNT 统计 SQL，并自动识别当前数据库方言。', 'Alice', 214, '2026-12-30 10:30:00'),
    ('对象存储 es3：前端直传预签名 URL 最佳实践', 'storage', '通过本地纯 Rust AWS SigV4 签名，秒级生成 MinIO / 阿里云 OSS / 腾讯云 COS 临时上传下载链接。', '大文件上传不应长期占用应用服务器带宽。\n\n后端只需调用 对象存储客户端.生成预签名上传URL() 下发临时 PUT 链接，浏览器即可直接将文件上传至 MinIO 或各大云厂商对象存储，服务端轻量且可水平扩展。', 'Bob', 189, '2026-12-30 11:00:00'),
    ('基于 eobs 与 emq 打造可观测、可削峰的分布式后端', 'architecture', '结构化 JSON 日志自动附带 trace_id，耗时与请求量直接对接 Prometheus；异步事件通过 @消费队列 交给 NATS JetStream。', '当业务流量增长后，HTTP 请求处理流程只需完成核心写库并返回响应，索引构建、邮件通知、审计统计等耗时动作可以通过 emq 发布到 NATS JetStream，由标注 @消费队列 的异步子程序可靠消费并自动 ACK/NAK。', 'Along', 156, '2026-12-30 11:20:00');
