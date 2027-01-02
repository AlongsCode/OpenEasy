//! Connection, result set navigation, SQL builders, and database/table/transaction commands.

use edk::UIntPtr;

use crate::proto::MysqlConn;

use super::handles::{
    alloc_conn_ptr, alloc_result_ptr, free_conn_ptr, free_result_ptr, get_conn, get_result,
    record_debug_sql,
};

pub fn connect(
    host: Option<&str>,
    user: Option<&str>,
    password: Option<&str>,
    database: Option<&str>,
    port: Option<i32>,
) -> UIntPtr {
    let host_str = host.unwrap_or("");
    let default_user;
    let user_str = match user {
        Some(u) if !u.is_empty() => u,
        _ => {
            default_user = std::env::var("USERNAME")
                .or_else(|_| std::env::var("USER"))
                .unwrap_or_else(|_| "root".to_string());
            default_user.as_str()
        }
    };
    let pass_str = password.unwrap_or("");
    let db_opt = database.filter(|d| !d.is_empty());
    let port_u16 = match port {
        Some(p) if p > 0 && p <= 65535 => p as u16,
        _ => 3306,
    };

    match MysqlConn::connect(host_str, port_u16, user_str, pass_str, db_opt) {
        Ok(conn) => alloc_conn_ptr(conn),
        Err(_) => UIntPtr(0),
    }
}

pub fn close(handle: UIntPtr) {
    free_conn_ptr(handle);
}

pub fn query(handle: UIntPtr, sql: &str) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    record_debug_sql(sql);
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    conn.query(sql.as_bytes())
}

pub fn store_result(handle: UIntPtr) -> UIntPtr {
    let Some(conn_arc) = get_conn(handle) else {
        return UIntPtr(0);
    };
    let rs = {
        let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
        conn.take_result()
    };
    match rs {
        Some(r) => alloc_result_ptr(r),
        None => UIntPtr(0),
    }
}

pub fn free_result(res_handle: UIntPtr) {
    free_result_ptr(res_handle);
}

pub fn num_rows(res_handle: UIntPtr) -> i64 {
    let Some(rs_arc) = get_result(res_handle) else {
        return 0;
    };
    let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.num_rows() as i64
}

pub fn row_tell(res_handle: UIntPtr) -> i64 {
    let Some(rs_arc) = get_result(res_handle) else {
        return 0;
    };
    let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.cursor as i64
}

pub fn row_up(res_handle: UIntPtr) -> i64 {
    let Some(rs_arc) = get_result(res_handle) else {
        return 0;
    };
    let mut rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.prev_row()
}

pub fn row_next(res_handle: UIntPtr) -> bool {
    let Some(rs_arc) = get_result(res_handle) else {
        return false;
    };
    let mut rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.next_row()
}

pub fn row_seek(res_handle: UIntPtr, pos: i64) -> bool {
    if pos < 0 {
        return false;
    }
    let Some(rs_arc) = get_result(res_handle) else {
        return false;
    };
    let mut rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.seek_row(pos as u64)
}

pub fn row_head(res_handle: UIntPtr) -> bool {
    let Some(rs_arc) = get_result(res_handle) else {
        return false;
    };
    let mut rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.seek_head();
    true
}

pub fn row_cauda(res_handle: UIntPtr) -> bool {
    let Some(rs_arc) = get_result(res_handle) else {
        return false;
    };
    let mut rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.seek_tail();
    true
}

pub fn num_fields(res_handle: UIntPtr) -> i32 {
    let Some(rs_arc) = get_result(res_handle) else {
        return 0;
    };
    let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.num_fields() as i32
}

pub fn field_name(res_handle: UIntPtr, idx: i32) -> Option<String> {
    if idx < 0 {
        return None;
    }
    let rs_arc = get_result(res_handle)?;
    let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.fields.get(idx as usize).map(|f| f.name.clone())
}

pub fn field_index(res_handle: UIntPtr, name: &str) -> Option<i32> {
    let rs_arc = get_result(res_handle)?;
    let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    rs.find_field(name).map(|i| i as i32)
}

/// Returns the field's `name_length` (`field->name_length`, offset +36 in MySQL 5.0 `MYSQL_FIELD`),
/// matching original `e_mysql_fetch_field_len` and its description ("取得指定字段的名称宽度，出错返回-1").
pub fn fetch_field_len(res_handle: UIntPtr, idx: i32) -> i32 {
    if idx < 0 {
        return -1;
    }
    let Some(rs_arc) = get_result(res_handle) else {
        return -1;
    };
    let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
    match rs.fields.get(idx as usize) {
        Some(f) => f.name.len() as i32,
        None => -1,
    }
}

pub fn get_server_info(handle: UIntPtr) -> Option<String> {
    let conn_arc = get_conn(handle)?;
    let conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    Some(conn.server_version.clone())
}

pub fn get_client_info() -> &'static str {
    "8.0.0-edk-rs"
}

pub fn get_error(handle: UIntPtr) -> Option<String> {
    let conn_arc = get_conn(handle)?;
    let conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    if conn.last_error.is_empty() {
        None
    } else {
        Some(conn.last_error.clone())
    }
}

pub fn select_database(handle: UIntPtr, db: &str) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    conn.select_db(db)
}

pub fn shutdown(handle: UIntPtr) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    conn.shutdown()
}

pub fn status(handle: UIntPtr) -> Option<String> {
    let conn_arc = get_conn(handle)?;
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    conn.stat()
}

pub fn affected_rows(handle: UIntPtr) -> i64 {
    let Some(conn_arc) = get_conn(handle) else {
        return 0;
    };
    let conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    conn.affected_rows
}

pub fn build_select_sql(table: &str, fields: &str, cond: &str, order: &str) -> String {
    let mut sql = format!("select {fields} from {table}");
    if !cond.is_empty() {
        sql.push_str(" where ");
        sql.push_str(cond);
    }
    if !order.is_empty() {
        sql.push_str(" order by ");
        sql.push_str(order);
    }
    sql
}

pub fn select(handle: UIntPtr, table: &str, fields: &str, cond: &str, order: &str) -> UIntPtr {
    let Some(conn_arc) = get_conn(handle) else {
        return UIntPtr(0);
    };
    let sql = build_select_sql(table, fields, cond, order);
    record_debug_sql(&sql);
    let rs = {
        let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
        if !conn.query(sql.as_bytes()) {
            return UIntPtr(0);
        }
        conn.take_result()
    };
    match rs {
        Some(r) => alloc_result_ptr(r),
        None => UIntPtr(0),
    }
}

pub fn insert(handle: UIntPtr, table: &str, assignments: &str) -> bool {
    let sql = format!("insert into {table} set {assignments}");
    query(handle, &sql)
}

pub fn update(handle: UIntPtr, table: &str, assignments: &str, cond: &str) -> bool {
    let mut sql = format!("update {table} set {assignments}");
    if !cond.is_empty() {
        sql.push_str(" where ");
        sql.push_str(cond);
    }
    query(handle, &sql)
}

pub fn delete(handle: UIntPtr, table: &str, cond: &str) -> bool {
    let mut sql = format!("delete from {table}");
    if !cond.is_empty() {
        sql.push_str(" where ");
        sql.push_str(cond);
    }
    query(handle, &sql)
}

pub fn build_write_bin_sql(
    table: &str,
    field: &str,
    cond: Option<&str>,
    bin: Option<&[u8]>,
) -> String {
    let val = match bin {
        None => "NULL".to_string(),
        Some(b) if b.is_empty() => "''".to_string(),
        Some(b) => {
            let mut s = String::with_capacity(2 + b.len() * 2);
            s.push_str("0x");
            const HEX: &[u8; 16] = b"0123456789abcdef";
            for &byte in b {
                s.push(HEX[(byte >> 4) as usize] as char);
                s.push(HEX[(byte & 0x0F) as usize] as char);
            }
            s
        }
    };
    match cond {
        None | Some("") => format!("insert into {table} set {field} = {val}"),
        Some(c) => format!("update {table} set {field}={val} where {c}"),
    }
}

pub fn write_bin(
    handle: UIntPtr,
    table: &str,
    field: &str,
    cond: Option<&str>,
    bin: Option<&[u8]>,
) -> bool {
    let sql = build_write_bin_sql(table, field, cond, bin);
    query(handle, &sql)
}

pub fn create_db(handle: UIntPtr, db: &str) -> bool {
    let sql = format!("create database {db}");
    query(handle, &sql)
}

pub fn delete_db(handle: UIntPtr, db: &str) -> bool {
    let sql = format!("drop database {db}");
    query(handle, &sql)
}

pub fn search_db(handle: UIntPtr, db: &str) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    if !conn.query(b"show databases") {
        return false;
    }
    let Some(rs) = conn.take_result() else {
        return false;
    };
    let trimmed = db.trim_matches('`');
    rs.rows.iter().any(|row| {
        row.first()
            .and_then(|c| c.as_deref())
            .is_some_and(|v| v == db.as_bytes() || v == trimmed.as_bytes())
    })
}

pub fn show_databases(handle: UIntPtr) -> bool {
    query(handle, "show databases")
}

pub fn drop_table(handle: UIntPtr, table: &str) -> bool {
    let sql = format!("drop table {table}");
    query(handle, &sql)
}

pub fn search_table(handle: UIntPtr, table: &str) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    if !conn.query(b"show tables") {
        return false;
    }
    let Some(rs) = conn.take_result() else {
        return false;
    };
    let trimmed = table.trim_matches('`');
    rs.rows.iter().any(|row| {
        row.first()
            .and_then(|c| c.as_deref())
            .is_some_and(|v| v == table.as_bytes() || v == trimmed.as_bytes())
    })
}

pub fn show_table(handle: UIntPtr) -> bool {
    query(handle, "show tables")
}

pub fn create_index(handle: UIntPtr, table: &str, col_name: &str, index_name: &str) -> bool {
    let sql = format!("create index {index_name} on {table} ({col_name})");
    query(handle, &sql)
}

pub fn drop_index(handle: UIntPtr, table: &str, index_name: &str) -> bool {
    let sql = format!("drop index {index_name} on {table}");
    query(handle, &sql)
}

pub fn begin(handle: UIntPtr) -> bool {
    query(handle, "begin")
}

pub fn commit(handle: UIntPtr) -> bool {
    query(handle, "commit")
}

pub fn rollback(handle: UIntPtr) -> bool {
    query(handle, "rollback")
}
