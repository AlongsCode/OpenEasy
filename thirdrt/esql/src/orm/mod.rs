//! 静态反射（`ReflectStructDesc` / `ReflectStructArg`）与 `@数据表` 声明式 ORM 映射引擎：
//! - 启动期 `_数据库实体注册` 收集全部 `@数据表` 结构体元数据，驱动 `自动迁移()`
//! - 按方言（SQLite / MySQL / PostgreSQL）生成 `CREATE TABLE IF NOT EXISTS ...` DDL
//! - 零样板 `插入结构`（跳过为 0 的 `@自增` 列并回填新 ID）、`更新结构`（强制 `@主键` WHERE 防全表误更新）、
//!   `查询到结构`、`查询到结构数组`（自动分配一维结构体数组并用 `desc.new_fn()` 构造每行）。

mod memory;
mod operations;
mod schema;

pub use operations::{
    auto_migrate, create_table_struct, insert_struct, query_into_struct, query_into_struct_array,
    update_struct,
};
#[cfg(test)]
pub use schema::clear_entity_registry_for_test;
pub use schema::{
    build_create_table_ddl, extract_entity_schema, register_entity_from_hook, registered_entities,
    ColumnSchema, EntitySchema,
};
