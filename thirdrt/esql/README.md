# 统一数据库支持库（`esql`）

OpenEasy 跨平台统一异步关系型数据库支持库，基于 `SQLx 0.8 + Tokio + Rustls (Ring)` 构建，一套易语言 API 统一支持 **SQLite / MySQL / PostgreSQL**。

## 核心能力

- **统一连接池（`数据库连接池`）**：按连接串前缀自动识别驱动方言：
  - `sqlite::memory:` / `sqlite://path/to/app.db`
  - `mysql://user:pass@host:3306/db`
  - `postgres://user:pass@host:5432/db` / `postgresql://...`
- **参数化防 SQL 注入**：统一传入 JSON 数组参数（如 `["Alice", 20]`），词法级自动转写 `?` ↔ `$1, $2`（严格跳过字符串字面量、标识符与注释）。
- **协程异步支持**：`异步连接`、`异步执行`、`异步查询JSON`、`异步查询单行JSON` 全部声明 `CommandState::ASYNC | CommandState::FALLIBLE`，与核心库 `@异步` / `@可错误` / `.尝试` 无缝衔接。
- **ACID 事务（`数据库事务`）**：支持 `执行`、`查询JSON`、`提交`、`回滚`、`取最后错误`，未提交事务对象析构时自动回滚。
- **零样板 ORM 映射与自动迁移**：
  - 基于 `AttrSchema v2` `hook_cmd_slot`（槽位 34 `_数据库实体注册`）在程序启动期自动收集所有标注 `@数据表` 的自定义数据类型，调用 `自动迁移()` 即可按当前方言自动建表。
  - 成员属性：`@列名`、`@主键`、`@自增`、`@非空`、`@唯一`、`@忽略列`。
  - 基于 `ArgState::RECEIVE_STRUCT_DESC` 实现 `查询到结构`、`查询到结构数组`、`插入结构`（跳过为 0 的 `@自增` 列并回填新 ID）、`更新结构`（强制 `@主键` WHERE 防全表误更新）与 `建表结构`。

## 构建与测试

```powershell
# 运行单元测试与真实 SQLite 端到端测试
cargo test --manifest-path thirdrt/esql/Cargo.toml

# 构建三桌面目标（win32 / win64 / linux-x64-glibc）
.\scripts\build-rust-lib.ps1 -LibDir thirdrt/esql -Name esql -Target i686-pc-windows-msvc
.\scripts\build-rust-lib.ps1 -LibDir thirdrt/esql -Name esql -Target x86_64-pc-windows-msvc
.\scripts\build-rust-lib.ps1 -LibDir thirdrt/esql -Name esql -Target x86_64-unknown-linux-gnu
```
