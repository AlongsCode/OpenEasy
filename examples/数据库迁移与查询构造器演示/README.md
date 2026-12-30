# `esql` v1.1 版本化迁移、ORM、慢 SQL 与动态查询构造器例程

演示如何使用 `esql`（统一数据库支持库 v1.1）完成从建表迁移到安全分页查询、ACID 事务与慢 SQL 监控的全流程。默认使用零依赖 `sqlite::memory:`，通过 `DATABASE_URL` 环境变量即可切换到 MySQL 或 PostgreSQL。

## 目录结构

- `migrations/V001__create_articles.sql`：建表与索引迁移脚本
- `migrations/V002__seed_articles.sql`：初始化测试数据迁移脚本
- `src/types.type.ez`：带 `@数据表` / `@主键` / `@自增` / `@非空` 属性的 ORM 结构体
- `src/main.ez`：迁移执行、已应用记录校验、ORM 插入与读取、`SQL查询构造器` 三方言对比、事务回滚与慢 SQL 日志采集

## 编译与运行

```powershell
# 在例程目录内编译输出可执行文件（或在易镜 IDE 中直接打开 .eproj 按 F5 运行）
bin\easycl\easycl.exe compile examples\数据库迁移与查询构造器演示\数据库迁移与查询构造器演示.eproj --x64 --static -o examples\数据库迁移与查询构造器演示\esql_demo.exe
examples\数据库迁移与查询构造器演示\esql_demo.exe

# 若将可执行文件输出到其他目录，可通过 APP_ROOT 指定例程根目录
$env:APP_ROOT="examples\数据库迁移与查询构造器演示"; out\esql_demo.exe

# 切换到本地 SQLite 文件或 PostgreSQL / MySQL
$env:DATABASE_URL="sqlite://./demo.db"; examples\数据库迁移与查询构造器演示\esql_demo.exe
```
