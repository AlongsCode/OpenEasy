# 统一数据库支持库（`esql`）

OpenEasy 跨平台统一异步关系型数据库支持库，基于 `SQLx 0.8 + Tokio + Rustls (Ring)` 构建，一套易语言 API 统一支持 **SQLite / MySQL / PostgreSQL**。

## 核心能力

- **统一连接池（`数据库连接池`）**：按连接串前缀自动识别驱动方言：
  - `sqlite::memory:` / `sqlite://path/to/app.db`
  - `mysql://user:pass@host:3306/db`
  - `postgres://user:pass@host:5432/db` / `postgresql://...`
- **参数化防 SQL 注入**：统一传入原生 `JSON` 数组（如 `["Alice", 20]`）或 JSON 数组文本，词法级自动转写 `?` ↔ `$1, $2`（严格跳过字符串字面量、标识符与注释）。
- **协程异步支持**：`异步连接`、`异步执行`、`异步查询JSON`、`异步查询单行JSON`、`异步执行迁移目录` 全部声明 `CommandState::ASYNC | CommandState::FALLIBLE`，与核心库 `@异步` / `@可错误` / `.尝试` 无缝衔接。
- **ACID 事务（`数据库事务`）**：支持 `执行`、`查询JSON`、`提交`、`回滚`、`取最后错误`，未提交事务对象析构时自动回滚。
- **零样板 ORM 映射与自动迁移**：
  - 基于 `AttrSchema v2` `hook_cmd_slot`（槽位 34 `_数据库实体注册`）在程序启动期自动收集所有标注 `@数据表` 的自定义数据类型，调用 `自动迁移()` 即可按当前方言自动建表。
  - 成员属性：`@列名`、`@主键`、`@自增`、`@非空`、`@唯一`、`@忽略列`。
  - 基于 `ArgState::RECEIVE_STRUCT_DESC` 实现 `查询到结构`、`查询到结构数组`、`插入结构`（跳过为 0 的 `@自增` 列并回填新 ID）、`更新结构`（强制 `@主键` WHERE 防全表误更新）与 `建表结构`。
- **版本化 SQL 目录迁移（v1.1）**：
  - `执行迁移目录(迁移目录路径, [迁移表名])` / `异步执行迁移目录(迁移目录路径, [迁移表名])`：自动创建跨 SQLite/MySQL/PostgreSQL 兼容的迁移记录表（默认 `_esql_migrations`），扫描 `*.sql` 按版本前缀（如 `V001__init.sql`、`001_init.sql`、`20261230_add_users.sql`）确定性排序，计算 SHA-256 校验和防止篡改已应用脚本，并在事务中词法级安全拆分执行多语句 SQL。
  - `取已应用迁移([迁移表名]) -> JSON`：返回 `{version, name, checksum, applied_at}` 记录数组。
- **慢 SQL 监控（v1.1）**：
  - `置慢SQL阈值(阈值毫秒)`（`<= 0` 关闭，`> 0` 记录耗时 `>= 阈值` 的慢 SQL 到最近 500 条环形缓冲区）、`取慢SQL日志([最大条数]) -> JSON`（返回 `{sql, elapsed_ms, dialect, param_count, timestamp, ok, error}`，仅记录参数个数不泄露敏感参数值）、`清空慢SQL日志()`。
- **安全动态查询构造器（`SQL查询构造器`，v1.1）**：
  - 支持链式与命令式调用：`表名`、`选择列`、`条件`、`可选条件`（自动跳过空文本/0/假/省略，适合多筛选条件后台列表）、`模糊条件`（安全绑定 `"%关键词%"`）、`范围条件`（按需追加 `>= ?` / `<= ?`）、`排序`（严格白名单防 ORDER BY 注入）、`分页`（1 基页码换算 `LIMIT / OFFSET`）、`重置`。
  - `生成SQL([方言])` / `生成计数SQL([方言])` 自动适配 SQLite / MySQL 反引号 / PostgreSQL `$1, $2` 占位符，`取参数JSON() -> JSON` 可直接传入 `连接池.查询JSON` / `异步查询JSON`。

## 构建与测试

```powershell
# 运行单元测试与真实 SQLite 端到端测试
cargo test --manifest-path thirdrt/esql/Cargo.toml

# 构建三桌面目标（win32 / win64 / linux-x64-glibc）
.\scripts\build-rust-lib.ps1 -LibDir thirdrt/esql -Name esql -Target i686-pc-windows-msvc
.\scripts\build-rust-lib.ps1 -LibDir thirdrt/esql -Name esql -Target x86_64-pc-windows-msvc
.\scripts\build-rust-lib.ps1 -LibDir thirdrt/esql -Name esql -Target x86_64-unknown-linux-gnu
```
