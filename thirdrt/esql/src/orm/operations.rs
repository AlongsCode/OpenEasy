//! 高层 ORM 实体迁移与 CRUD 查询映射操作（供连接池命令调用）。

use core::ffi::c_void;
use core::mem::size_of;
use core::ptr;

use edk::reflect::StructArgRef;

use crate::dialect::{quote_ident, Dialect};
use crate::pool::SqlPoolInner;
use crate::value::{parse_params_json, SqlValue};

use super::memory::{
    alloc_struct_instance, populate_struct_from_row, read_field_value, release_struct_array,
    write_field_value,
};
use super::schema::{
    build_create_table_ddl, extract_entity_schema, registered_entities, ColumnSchema,
};

/// 遍历全部通过 `_数据库实体注册` 注册的 `@数据表` 实体，执行 `CREATE TABLE IF NOT EXISTS`。
pub fn auto_migrate(pool: &SqlPoolInner) -> i32 {
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接，无法执行自动迁移");
        return -1;
    };
    let entities = registered_entities();
    let mut migrated = 0i32;
    for entity in &entities {
        let ddl = match build_create_table_ddl(entity, dialect) {
            Ok(sql) => sql,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        if let Err(e) = pool.execute_typed_sync(&ddl, &[]) {
            pool.set_last_error(&format!("自动迁移数据表 \"{}\" 失败: {e}", entity.table_name));
            return -1;
        }
        migrated += 1;
    }
    pool.clear_last_error();
    migrated
}

/// 针对单个结构体显式执行 `CREATE TABLE IF NOT EXISTS`。
pub fn create_table_struct(
    pool: &SqlPoolInner,
    sarg: StructArgRef<'_>,
    table_override: Option<&str>,
) -> bool {
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接，无法建表");
        return false;
    };
    let entity = match extract_entity_schema(sarg.desc(), table_override) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    let ddl = match build_create_table_ddl(&entity, dialect) {
        Ok(sql) => sql,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    match pool.execute_typed_sync(&ddl, &[]) {
        Ok(_) => {
            pool.clear_last_error();
            true
        }
        Err(e) => {
            pool.set_last_error(&e);
            false
        }
    }
}

/// 将结构体以参数化 INSERT 插入数据库：跳过 `@忽略列` 与值为 0 的 `@自增` 列，并回填新 ID。
pub fn insert_struct(
    pool: &SqlPoolInner,
    sarg: StructArgRef<'_>,
    table_override: Option<&str>,
) -> i64 {
    if sarg.is_array() {
        pool.set_last_error("插入结构不接受结构体数组，请传入单个结构体");
        return -1;
    }
    let data_ptr = sarg.data_ptr();
    if data_ptr.is_null() {
        pool.set_last_error("插入结构的目标结构体指针为空");
        return -1;
    }
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接");
        return -1;
    };
    let entity = match extract_entity_schema(sarg.desc(), table_override) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };
    let qtbl = match quote_ident(dialect, &entity.table_name) {
        Ok(t) => t,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    let base = data_ptr as *mut u8;
    let mut col_names = Vec::new();
    let mut placeholders = Vec::new();
    let mut values = Vec::new();
    let mut skipped_autoinc: Option<&ColumnSchema> = None;

    for col in &entity.columns {
        if !col.is_mapped() {
            continue;
        }
        let val = unsafe { read_field_value(base, col) };
        if col.is_autoinc && val.is_zero_int() {
            skipped_autoinc = Some(col);
            continue;
        }
        let qcol = match quote_ident(dialect, &col.col_name) {
            Ok(c) => c,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        col_names.push(qcol);
        placeholders.push("?");
        values.push(val);
    }

    let mut sql = if col_names.is_empty() {
        match dialect {
            Dialect::MySql => format!("INSERT INTO {qtbl} () VALUES ()"),
            Dialect::Sqlite | Dialect::Postgres => format!("INSERT INTO {qtbl} DEFAULT VALUES"),
        }
    } else {
        format!(
            "INSERT INTO {qtbl} ({}) VALUES ({})",
            col_names.join(", "),
            placeholders.join(", ")
        )
    };

    // PostgreSQL 通过 RETURNING 取回自增主键 ID
    if dialect == Dialect::Postgres {
        if let Some(ac) = skipped_autoinc {
            if let Ok(qpk) = quote_ident(dialect, &ac.col_name) {
                sql.push_str(&format!(" RETURNING {qpk}"));
                return match pool.query_one_typed_sync(&sql, &values) {
                    Ok(Some(row)) => {
                        let new_id = row
                            .columns
                            .first()
                            .and_then(|(_, v)| v.as_i64())
                            .unwrap_or(0);
                        if new_id > 0 {
                            pool.set_last_insert_id(new_id);
                            unsafe { write_field_value(base, ac, &SqlValue::Int(new_id)) };
                            new_id
                        } else {
                            1
                        }
                    }
                    Ok(None) => 1,
                    Err(e) => {
                        pool.set_last_error(&e);
                        -1
                    }
                };
            }
        }
    }

    match pool.execute_typed_sync(&sql, &values) {
        Ok((affected, insert_id)) => {
            if let Some(ac) = skipped_autoinc {
                if insert_id > 0 {
                    unsafe { write_field_value(base, ac, &SqlValue::Int(insert_id)) };
                }
            }
            if insert_id > 0 {
                insert_id
            } else {
                affected
            }
        }
        Err(e) => {
            pool.set_last_error(&e);
            -1
        }
    }
}

/// 按 `@主键` 生成 `WHERE pk = ?` 参数化 UPDATE，严禁无主键全表误更新。
pub fn update_struct(
    pool: &SqlPoolInner,
    sarg: StructArgRef<'_>,
    table_override: Option<&str>,
) -> i64 {
    if sarg.is_array() {
        pool.set_last_error("更新结构不接受结构体数组，请传入单个结构体");
        return -1;
    }
    let data_ptr = sarg.data_ptr();
    if data_ptr.is_null() {
        pool.set_last_error("更新结构的目标结构体指针为空");
        return -1;
    }
    let Some(dialect) = pool.dialect() else {
        pool.set_last_error("数据库连接池尚未连接");
        return -1;
    };
    let entity = match extract_entity_schema(sarg.desc(), table_override) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    let mut pk_cols: Vec<&ColumnSchema> = entity
        .columns
        .iter()
        .filter(|c| c.is_mapped() && c.is_pk)
        .collect();
    if pk_cols.is_empty() {
        pk_cols = entity
            .columns
            .iter()
            .filter(|c| c.is_mapped() && c.is_autoinc)
            .collect();
    }
    if pk_cols.is_empty() {
        pool.set_last_error("更新结构要求结构体至少包含一个 @主键 成员，防止全表误更新");
        return -1;
    }

    let qtbl = match quote_ident(dialect, &entity.table_name) {
        Ok(t) => t,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    let base = data_ptr as *const u8;
    let mut set_clauses = Vec::new();
    let mut set_values = Vec::new();
    for col in &entity.columns {
        if !col.is_mapped() || pk_cols.iter().any(|p| p.offset == col.offset) {
            continue;
        }
        let qcol = match quote_ident(dialect, &col.col_name) {
            Ok(c) => c,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        set_clauses.push(format!("{qcol} = ?"));
        set_values.push(unsafe { read_field_value(base, col) });
    }
    if set_clauses.is_empty() {
        pool.set_last_error("更新结构没有可更新的非主键列");
        return -1;
    }

    let mut where_clauses = Vec::new();
    let mut where_values = Vec::new();
    for pk in &pk_cols {
        let qpk = match quote_ident(dialect, &pk.col_name) {
            Ok(c) => c,
            Err(e) => {
                pool.set_last_error(&e);
                return -1;
            }
        };
        where_clauses.push(format!("{qpk} = ?"));
        where_values.push(unsafe { read_field_value(base, pk) });
    }

    set_values.extend(where_values);
    let sql = format!(
        "UPDATE {qtbl} SET {} WHERE {}",
        set_clauses.join(", "),
        where_clauses.join(" AND ")
    );

    match pool.execute_typed_sync(&sql, &set_values) {
        Ok((affected, _)) => affected,
        Err(e) => {
            pool.set_last_error(&e);
            -1
        }
    }
}

/// 查询首行并按 `@列名` / 成员名填充到目标结构体。
pub fn query_into_struct(
    pool: &SqlPoolInner,
    sql: &str,
    params_json: Option<&str>,
    sarg: StructArgRef<'_>,
) -> bool {
    if sarg.is_array() {
        pool.set_last_error("查询到结构不接受数组变量，请传入单个结构体变量（或使用 查询到结构数组）");
        return false;
    }
    let params = match parse_params_json(params_json) {
        Ok(p) => p,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    let entity = match extract_entity_schema(sarg.desc(), None) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };
    let row = match pool.query_one_typed_sync(sql, &params) {
        Ok(Some(r)) => r,
        Ok(None) => return false,
        Err(e) => {
            pool.set_last_error(&e);
            return false;
        }
    };

    let mut dst = sarg.data_ptr();
    if dst.is_null() {
        if let Some(slot) = sarg.slot_ptr() {
            dst = unsafe { alloc_struct_instance(sarg.desc(), slot) };
        }
    }
    if dst.is_null() {
        pool.set_last_error("目标结构体变量指针为空且无法分配内存");
        return false;
    }

    unsafe { populate_struct_from_row(dst as *mut u8, &entity, &row) };
    true
}

/// 查询全部行并自动分配易语言一维结构体数组（逐行通过 `desc.new_fn()` 构造并填充），返回行数（失败返回 -1）。
pub fn query_into_struct_array(
    pool: &SqlPoolInner,
    sql: &str,
    params_json: Option<&str>,
    sarg: StructArgRef<'_>,
) -> i32 {
    let Some(slot_ptr) = sarg.slot_ptr() else {
        pool.set_last_error("查询到结构数组必须传入可写的结构体数组变量（参考传参）");
        return -1;
    };
    let params = match parse_params_json(params_json) {
        Ok(p) => p,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };
    let desc = sarg.desc();
    let entity = match extract_entity_schema(desc, None) {
        Ok(e) => e,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };
    let rows = match pool.query_rows_typed_sync(sql, &params) {
        Ok(r) => r,
        Err(e) => {
            pool.set_last_error(&e);
            return -1;
        }
    };

    unsafe {
        let old_arr = ptr::read_unaligned(slot_ptr) as *mut u8;
        if !old_arr.is_null() {
            release_struct_array(desc, old_arr);
            ptr::write_unaligned(slot_ptr, ptr::null_mut());
        }

        let count = rows.len();
        let stride = size_of::<*mut c_void>();
        let Some(payload_bytes) = count.checked_mul(stride) else {
            pool.set_last_error("结构体数组大小溢出");
            return -1;
        };
        let Some(total_bytes) = 8usize.checked_add(payload_bytes) else {
            pool.set_last_error("结构体数组总字节数溢出");
            return -1;
        };
        let new_arr = edk::host::alloc(total_bytes) as *mut u8;
        if new_arr.is_null() {
            pool.set_last_error("结构体数组内存分配失败");
            return -1;
        }
        ptr::write_bytes(new_arr, 0, total_bytes);
        ptr::write_unaligned(new_arr as *mut i32, 1);
        ptr::write_unaligned(new_arr.add(4) as *mut i32, count as i32);

        let elem_base = new_arr.add(8);
        for (i, row) in rows.iter().enumerate() {
            let eslot = elem_base.add(i * stride) as *mut *mut c_void;
            let elem_ptr = alloc_struct_instance(desc, eslot);
            if elem_ptr.is_null() {
                release_struct_array(desc, new_arr);
                pool.set_last_error("结构体数组元素内存分配失败");
                return -1;
            }
            populate_struct_from_row(elem_ptr as *mut u8, &entity, row);
        }

        ptr::write_unaligned(slot_ptr, new_arr as *mut c_void);
    }

    rows.len() as i32
}
