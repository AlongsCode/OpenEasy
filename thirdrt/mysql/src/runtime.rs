//! High-level MySQL support library runtime core.
//!
//! Mirrors the original `mysql_static.lib` (`mysql.obj`) semantics faithfully
//! while eliminating x64 pointer truncation, hardcoded struct sizes, buffer
//! overflows, and memory leaks.

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use std::collections::HashSet;
use std::sync::{Arc, Mutex, OnceLock};

use edk::abi::*;
use edk::{host, UIntPtr};

use crate::proto::{MysqlConn, MysqlResult};

// ============================================================================
// 1. Platform-Width Pointer Handles (`SDT_PTR` / `平台正整数型`, x86=4B / x64=8B)
// ============================================================================

struct LiveHandles {
    conns: HashSet<usize>,
    results: HashSet<usize>,
    debug_sqls: Vec<String>,
}

impl LiveHandles {
    fn new() -> Self {
        Self {
            conns: HashSet::new(),
            results: HashSet::new(),
            debug_sqls: Vec::new(),
        }
    }
}

fn live_store() -> &'static Mutex<LiveHandles> {
    static STORE: OnceLock<Mutex<LiveHandles>> = OnceLock::new();
    STORE.get_or_init(|| Mutex::new(LiveHandles::new()))
}

fn alloc_conn_ptr(conn: MysqlConn) -> UIntPtr {
    let raw = Arc::into_raw(Arc::new(Mutex::new(conn))) as usize;
    let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    guard.conns.insert(raw);
    UIntPtr(raw)
}

fn get_conn(handle: UIntPtr) -> Option<Arc<Mutex<MysqlConn>>> {
    let addr = handle.0;
    if addr == 0 {
        return None;
    }
    let guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    if !guard.conns.contains(&addr) {
        return None;
    }
    // SAFETY: `addr` is registered in `live_store().conns` and owned by a live `Arc::into_raw`.
    // Incrementing the strong count while holding `guard` prevents concurrent `close()` from
    // dropping the allocation before our clone is created.
    unsafe {
        let ptr = addr as *const Mutex<MysqlConn>;
        Arc::increment_strong_count(ptr);
        Some(Arc::from_raw(ptr))
    }
}

fn free_conn_ptr(handle: UIntPtr) {
    let addr = handle.0;
    if addr == 0 {
        return;
    }
    let removed = {
        let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
        guard.conns.remove(&addr)
    };
    if removed {
        // SAFETY: `addr` was removed from `live_store().conns` exactly once; reclaim the
        // original `Arc::into_raw` ownership.
        unsafe {
            drop(Arc::from_raw(addr as *const Mutex<MysqlConn>));
        }
    }
}

fn alloc_result_ptr(rs: MysqlResult) -> UIntPtr {
    let raw = Arc::into_raw(Arc::new(Mutex::new(rs))) as usize;
    let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    guard.results.insert(raw);
    UIntPtr(raw)
}

fn get_result(handle: UIntPtr) -> Option<Arc<Mutex<MysqlResult>>> {
    let addr = handle.0;
    if addr == 0 {
        return None;
    }
    let guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    if !guard.results.contains(&addr) {
        return None;
    }
    // SAFETY: `addr` is registered in `live_store().results` and owned by a live `Arc::into_raw`.
    unsafe {
        let ptr = addr as *const Mutex<MysqlResult>;
        Arc::increment_strong_count(ptr);
        Some(Arc::from_raw(ptr))
    }
}

fn free_result_ptr(handle: UIntPtr) {
    let addr = handle.0;
    if addr == 0 {
        return;
    }
    let removed = {
        let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
        guard.results.remove(&addr)
    };
    if removed {
        // SAFETY: `addr` was removed from `live_store().results` exactly once.
        unsafe {
            drop(Arc::from_raw(addr as *const Mutex<MysqlResult>));
        }
    }
}

fn record_debug_sql(sql: &str) {
    let mut guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    if guard.debug_sqls.len() >= 256 {
        guard.debug_sqls.remove(0);
    }
    guard.debug_sqls.push(sql.to_string());
}

pub fn get_debug_sql(index: i32) -> Option<String> {
    if index < 0 {
        return None;
    }
    let guard = live_store().lock().unwrap_or_else(|e| e.into_inner());
    guard.debug_sqls.get(index as usize).cloned()
}

// ============================================================================
// 2. Connection & Basic Query Operations
// ============================================================================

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

// ============================================================================
// 3. SQL Builder Helpers & High-Level Commands
// ============================================================================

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

// ============================================================================
// 4. User & Privilege Management
// ============================================================================

const PRIV_NAMES: [(i32, &str); 13] = [
    (1, "select"),
    (2, "insert"),
    (4, "update"),
    (8, "delete"),
    (16, "index"),
    (32, "alter"),
    (64, "create"),
    (128, "drop"),
    (256, "references"),
    (512, "reload"),
    (1024, "shutdown"),
    (2048, "process"),
    (4096, "file"),
];

const PRIV_COLUMNS: [(i32, &str); 9] = [
    (1, "Select_priv="),
    (2, "Insert_priv="),
    (4, "Update_priv="),
    (8, "Delete_priv="),
    (16, "Index_priv="),
    (32, "Alter_priv="),
    (64, "Create_priv="),
    (128, "Drop_priv="),
    (256, "References_priv="),
];

fn format_grant_privs(perm: i32) -> String {
    if perm == 0 {
        return "USAGE".to_string();
    }
    if (perm & 0x2000) != 0 {
        return "ALL PRIVILEGES".to_string();
    }
    let parts: Vec<&str> = PRIV_NAMES
        .iter()
        .filter(|(bit, _)| (perm & bit) != 0)
        .map(|(_, name)| *name)
        .collect();
    if parts.is_empty() {
        "USAGE".to_string()
    } else {
        parts.join(",")
    }
}

fn format_table_priv_csv(perm: i32) -> String {
    let effective = if (perm & 0x2000) != 0 { 0x1FFF } else { perm };
    let parts: Vec<&str> = PRIV_NAMES
        .iter()
        .filter(|(bit, _)| (effective & bit) != 0)
        .map(|(_, name)| *name)
        .collect();
    parts.join(",")
}

fn format_priv_assignments(perm: i32) -> String {
    let all = (perm & 0x2000) != 0;
    let parts: Vec<String> = PRIV_COLUMNS
        .iter()
        .map(|(bit, col)| {
            let yn = if all || (perm & bit) != 0 { "'Y'" } else { "'N'" };
            format!("{col}{yn}")
        })
        .collect();
    parts.join(",")
}

fn search_user_locked(conn: &mut MysqlConn, user: &str, host: &str) -> bool {
    let host_eff = if host.is_empty() { "%" } else { host };
    let sql = format!("select * from mysql.user where host='{host_eff}' and user='{user}'");
    if !conn.query(sql.as_bytes()) {
        return false;
    }
    conn.take_result().is_some_and(|rs| rs.num_rows() > 0)
}

fn check_priv_record_locked(
    conn: &mut MysqlConn,
    priv_table: &str,
    db: Option<&str>,
    table_name: Option<&str>,
    user: &str,
    host: &str,
) -> bool {
    let mut sql = format!("select * from {priv_table} where host='{host}' and user='{user}'");
    if let Some(d) = db {
        sql.push_str(&format!(" and db='{d}'"));
    }
    if let Some(t) = table_name {
        sql.push_str(&format!(" and table_name='{t}'"));
    }
    if !conn.query(sql.as_bytes()) {
        return false;
    }
    conn.take_result().is_some_and(|rs| rs.num_rows() > 0)
}

pub fn search_user(handle: UIntPtr, user: &str, host: &str) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    search_user_locked(&mut conn, user, host)
}

pub fn show_user(handle: UIntPtr) -> bool {
    query(handle, "select * from mysql.user")
}

pub fn create_user(
    handle: UIntPtr,
    host: &str,
    user: &str,
    password: &str,
    db: &str,
    table: &str,
    perm: i32,
) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    if search_user_locked(&mut conn, user, host) {
        return false;
    }
    let host_eff = if host.is_empty() { "%" } else { host };
    let privs = format_grant_privs(perm);
    let target = if db.is_empty() || db == "*" {
        "*.*".to_string()
    } else if table.is_empty() || table == "*" {
        format!("{db}.*")
    } else {
        format!("{db}.{table}")
    };

    if conn.is_mysql_8_plus() {
        let create_sql = if password.is_empty() {
            format!("CREATE USER '{user}'@'{host_eff}'")
        } else {
            format!("CREATE USER '{user}'@'{host_eff}' IDENTIFIED BY '{password}'")
        };
        record_debug_sql(&create_sql);
        if !conn.query(create_sql.as_bytes()) {
            return false;
        }
        let grant_sql = format!("GRANT {privs} ON {target} TO '{user}'@'{host_eff}'");
        record_debug_sql(&grant_sql);
        conn.query(grant_sql.as_bytes())
    } else {
        let mut sql = format!("GRANT {privs} ON {target} TO '{user}'@'{host_eff}'");
        if !password.is_empty() {
            sql.push_str(&format!(" IDENTIFIED BY '{password}'"));
        }
        record_debug_sql(&sql);
        conn.query(sql.as_bytes())
    }
}

pub fn delete_user(handle: UIntPtr, user: &str, host: &str) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    if !search_user_locked(&mut conn, user, host) {
        return false;
    }
    let host_eff = if host.is_empty() { "%" } else { host };
    if conn.is_mysql_8_plus() {
        let sql = format!("DROP USER '{user}'@'{host_eff}'");
        record_debug_sql(&sql);
        if conn.query(sql.as_bytes()) {
            return true;
        }
    }
    for tbl in [
        "mysql.user",
        "mysql.db",
        "mysql.tables_priv",
        "mysql.columns_priv",
    ] {
        let sql = format!("delete from {tbl} where host='{host_eff}' and user='{user}'");
        record_debug_sql(&sql);
        if !conn.query(sql.as_bytes()) {
            return false;
        }
    }
    true
}

pub fn change_user(
    handle: UIntPtr,
    user: &str,
    host: &str,
    db: &str,
    table: &str,
    perm: i32,
) -> bool {
    let Some(conn_arc) = get_conn(handle) else {
        return false;
    };
    let mut conn = conn_arc.lock().unwrap_or_else(|e| e.into_inner());
    let host_eff = if host.is_empty() { "%" } else { host };

    let sql = if db.is_empty() || db == "*" {
        let assigns = format_priv_assignments(perm);
        format!("update mysql.user set {assigns} where host='{host_eff}' and user='{user}'")
    } else if table.is_empty() || table == "*" {
        let assigns = format_priv_assignments(perm);
        if check_priv_record_locked(&mut conn, "mysql.db", Some(db), None, user, host_eff) {
            format!(
                "update mysql.db set {assigns}, db='{db}', host='{host_eff}' where host='{host_eff}' and user='{user}' and db='{db}'"
            )
        } else {
            format!(
                "insert into mysql.db set {assigns}, user='{user}', host='{host_eff}', db='{db}'"
            )
        }
    } else {
        let csv = format_table_priv_csv(perm);
        if check_priv_record_locked(
            &mut conn,
            "mysql.tables_priv",
            None,
            Some(table),
            user,
            host_eff,
        ) {
            format!(
                "UPDATE mysql.tables_priv SET Table_priv='{csv}' where host='{host_eff}' and user='{user}' and db='{db}' and table_name='{table}'"
            )
        } else {
            format!(
                "insert into mysql.tables_priv set Table_priv='{csv}', user='{user}', host='{host_eff}', db='{db}', table_name='{table}'"
            )
        }
    };
    record_debug_sql(&sql);
    conn.query(sql.as_bytes())
}

// ============================================================================
// 5. Table DDL Structs (`FieldInfoAbi` / `TableAlterAbi`) & Field Types
// ============================================================================

/// Exact packed Easy Language ABI layout of DataType 0 (`字段信息类型` / `field_info`).
/// Matches `easycl`'s 1-byte packed `<{ ... }>` struct ABI on both x86 (40B) and x64 (60B).
#[repr(C, packed)]
#[derive(Copy, Clone)]
pub struct FieldInfoAbi {
    pub kind: i32,
    pub field_name: *const c_char,
    pub field_type: i32,
    pub allow_null: Bool,
    pub field_default: *const c_char,
    pub increment: Bool,
    pub type_append: i32,
    pub content_append: *const c_char,
    pub primary_key: *const c_char,
    pub index: *const c_char,
}

/// Exact packed Easy Language ABI layout of DataType 1 (`表更改信息类型` / `table_alter`).
#[repr(C, packed)]
#[derive(Copy, Clone)]
pub struct TableAlterAbi {
    pub field_name: *const c_char,
    pub field_info: *const c_char,
    pub index: *const c_char,
    pub primary: *const c_char,
}

#[derive(Clone, Debug)]
pub struct FieldSpec {
    pub kind: i32,
    pub field_name: String,
    pub field_type: i32,
    pub allow_null: bool,
    pub field_default: String,
    pub increment: bool,
    pub type_append: i32,
    pub content_append: String,
    pub primary_key: String,
    pub index: String,
}

#[derive(Clone, Debug)]
pub struct TableAlterSpec {
    pub field_name: String,
    pub field_info: String,
    pub index: String,
    pub primary: String,
}

unsafe fn cstr_to_string(p: *const c_char) -> String {
    if p.is_null() {
        String::new()
    } else {
        CStr::from_ptr(p).to_string_lossy().into_owned()
    }
}

unsafe fn read_field_spec(ptr: *const FieldInfoAbi) -> Option<FieldSpec> {
    if ptr.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(ptr);
    Some(FieldSpec {
        kind: raw.kind,
        field_name: cstr_to_string(raw.field_name),
        field_type: raw.field_type,
        allow_null: raw.allow_null != 0,
        field_default: cstr_to_string(raw.field_default),
        increment: raw.increment != 0,
        type_append: raw.type_append,
        content_append: cstr_to_string(raw.content_append),
        primary_key: cstr_to_string(raw.primary_key),
        index: cstr_to_string(raw.index),
    })
}

unsafe fn read_table_alter_spec(ptr: *const TableAlterAbi) -> Option<TableAlterSpec> {
    if ptr.is_null() {
        return None;
    }
    let raw = ptr::read_unaligned(ptr);
    Some(TableAlterSpec {
        field_name: cstr_to_string(raw.field_name),
        field_info: cstr_to_string(raw.field_info),
        index: cstr_to_string(raw.index),
        primary: cstr_to_string(raw.primary),
    })
}

/// Maps Easy Language MySQL field type constant to SQL type name (`field_type_text`).
pub fn field_type_text(code: i32) -> Option<&'static str> {
    match code {
        0 => Some("decimal"),
        101 => Some("tinyint"),
        102 => Some("bool"),
        2 => Some("smallint"),
        3 => Some("int"),
        4 => Some("float"),
        5 => Some("double"),
        7 => Some("timestamp"),
        8 => Some("bigint"),
        9 => Some("mediumint"),
        10 => Some("date"),
        11 => Some("time"),
        12 => Some("datetime"),
        13 => Some("year"),
        25201 => Some("tinyblob"),
        25202 => Some("tinytext"),
        25203 => Some("text"),
        25204 => Some("blob"),
        25205 => Some("mediumblob"),
        25206 => Some("mediumtext"),
        25207 => Some("longblob"),
        25208 => Some("longtext"),
        253 => Some("varchar"),
        25401 => Some("enum"),
        25402 => Some("set"),
        25403 => Some("char"),
        _ => None,
    }
}

/// Maps MySQL wire `enum_field_types` to Easy Language constant (`MysqlTypeToCustomType`).
pub fn mysql_type_to_custom_type(col_type: u8) -> i32 {
    match col_type {
        0 | 246 => 0,     // DECIMAL / NEWDECIMAL
        1 => 101,         // TINY
        2 => 2,           // SHORT
        3 => 3,           // LONG
        4 => 4,           // FLOAT
        5 => 5,           // DOUBLE
        7 | 17 => 7,      // TIMESTAMP / TIMESTAMP2
        8 => 8,           // LONGLONG
        9 => 9,           // INT24
        10 | 14 => 10,    // DATE / NEWDATE
        11 | 19 => 11,    // TIME / TIME2
        12 | 18 => 12,    // DATETIME / DATETIME2
        13 => 13,         // YEAR
        247 => 25401,     // ENUM
        248 => 25402,     // SET
        249 => 25201,     // TINY_BLOB
        250 => 25205,     // MEDIUM_BLOB
        251 => 25207,     // LONG_BLOB
        252 => 25204,     // BLOB
        253 | 15 => 253,  // VAR_STRING / VARCHAR
        254 => 25403,     // STRING
        _ => 6,
    }
}

fn check_field_type_flag(type_name: &str, flag: i32) -> bool {
    const NUMERIC: &[&str] = &[
        "tinyint",
        "smallint",
        "mediumint",
        "int",
        "bigint",
        "real",
        "double",
        "float",
        "decimal",
        "numeric",
    ];
    match flag {
        16 => type_name.eq_ignore_ascii_case("enum") || type_name.eq_ignore_ascii_case("set"),
        8 => type_name.eq_ignore_ascii_case("char") || type_name.eq_ignore_ascii_case("varchar"),
        1 => {
            NUMERIC.iter().any(|t| type_name.eq_ignore_ascii_case(t))
                || type_name.eq_ignore_ascii_case("char")
                || type_name.eq_ignore_ascii_case("varchar")
        }
        2 | 4 => NUMERIC.iter().any(|t| type_name.eq_ignore_ascii_case(t)),
        _ => false,
    }
}

pub fn build_table_fields_sql(specs: &[FieldSpec]) -> Option<String> {
    let mut clauses: Vec<String> = Vec::new();
    let mut has_auto_inc = false;

    for spec in specs {
        if spec.kind == 2 {
            // #字段附加类型
            if !spec.primary_key.is_empty() {
                clauses.push(format!("PRIMARY KEY ({})", spec.primary_key));
            }
            if !spec.index.is_empty() {
                if spec.content_append.is_empty() {
                    clauses.push(format!("INDEX ({})", spec.index));
                } else {
                    clauses.push(format!("INDEX {} ({})", spec.content_append, spec.index));
                }
            }
        } else {
            // #字段基本类型 (1)
            let type_name = field_type_text(spec.field_type)?;
            let mut col = format!("{} {}", spec.field_name, type_name);

            if check_field_type_flag(type_name, 16) {
                col.push('(');
                col.push_str(&spec.content_append);
                col.push(')');
            } else if check_field_type_flag(type_name, 1)
                && (spec.type_append & 1) != 0
                && !spec.content_append.is_empty()
            {
                col.push('(');
                col.push_str(&spec.content_append);
                col.push(')');
            }

            if check_field_type_flag(type_name, 2) && (spec.type_append & 2) != 0 {
                col.push_str(" UNSIGNED");
            }
            if check_field_type_flag(type_name, 4) && (spec.type_append & 4) != 0 {
                col.push_str(" ZEROFILL");
            }
            if check_field_type_flag(type_name, 8) && (spec.type_append & 8) != 0 {
                col.push_str(" BINARY");
            }
            if !spec.allow_null {
                col.push_str(" NOT NULL");
            }
            if !has_auto_inc && spec.increment && !check_field_type_flag(type_name, 16) {
                col.push_str(" AUTO_INCREMENT");
                has_auto_inc = true;
            }
            if !spec.field_default.is_empty() {
                col.push_str(&format!(" DEFAULT '{}'", spec.field_default));
            }
            clauses.push(col);
        }
    }

    Some(clauses.join(", "))
}

pub fn build_change_table_sql(
    table: &str,
    alter: &TableAlterSpec,
    field: Option<&FieldSpec>,
    alter_type: i32,
) -> Option<String> {
    match alter_type {
        1 => {
            // #增加字段
            let mut f = field?.clone();
            f.kind = 1;
            let col_def = build_table_fields_sql(&[f])?;
            Some(format!("ALTER TABLE {table} ADD {col_def}"))
        }
        2 => {
            // #修改字段
            let mut f = field?.clone();
            f.kind = 1;
            let col_def = build_table_fields_sql(&[f])?;
            Some(format!(
                "ALTER TABLE {table} CHANGE {} {col_def}",
                alter.field_name
            ))
        }
        3 => Some(format!("ALTER TABLE {table} DROP {}", alter.field_name)),
        4 => Some(format!(
            "ALTER TABLE {table} ADD INDEX {} ({})",
            alter.index, alter.field_info
        )),
        5 => Some(format!("ALTER TABLE {table} DROP INDEX {}", alter.index)),
        6 => {
            if alter.primary.is_empty() {
                None
            } else {
                Some(format!(
                    "ALTER TABLE {table} ADD PRIMARY KEY ({})",
                    alter.primary
                ))
            }
        }
        7 => Some(format!("ALTER TABLE {table} DROP PRIMARY KEY")),
        _ => None,
    }
}

// ============================================================================
// 6. Easy Language / OLE Automation DateTime Conversion
// ============================================================================

const MIN_OLE_DATE: f64 = -657434.0;
const MAX_OLE_DATE: f64 = 2958465.0;

const CUM_MONTH_DAYS: [i32; 13] = [0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365];

fn is_leap_year(year: i32) -> bool {
    (year % 4 == 0) && (year % 100 != 0 || year % 400 == 0)
}

/// Converts `(year, month, day, hour, minute, second)` into OLE Automation `DATE` (`f64`),
/// matching `DateFromTime` in original `mysql.cpp`.
pub fn date_from_ymd_hms(
    year: i32,
    month: i32,
    day: i32,
    hour: i32,
    minute: i32,
    second: i32,
) -> Option<f64> {
    if !(0..=9999).contains(&year) || !(1..=12).contains(&month) {
        return None;
    }
    let leap = is_leap_year(year);
    let max_day = CUM_MONTH_DAYS[month as usize]
        - CUM_MONTH_DAYS[(month - 1) as usize]
        + if leap && month == 2 { 1 } else { 0 };
    if day < 1 || day > max_day || !(0..=23).contains(&hour) || !(0..=59).contains(&minute) || !(0..=59).contains(&second) {
        return None;
    }

    let mut total_days = year * 365 + year / 4 - year / 100 + year / 400
        + CUM_MONTH_DAYS[(month - 1) as usize]
        + day;
    if leap && month <= 2 {
        total_days -= 1;
    }
    let date_part = total_days - 693959;
    let mut time_part = ((hour * 3600 + minute * 60 + second) as f64) / 86400.0;
    if date_part < 0 {
        time_part = -time_part;
    }
    Some(date_part as f64 + time_part)
}

/// Converts OLE Automation `DATE` (`f64`) into `(year, month, day, hour, minute, second)`,
/// matching `TimeFromDate` in original `mysql.cpp`.
pub fn ymd_hms_from_date(date: f64) -> Option<(i32, i32, i32, i32, i32, i32)> {
    if !date.is_finite() || !(MIN_OLE_DATE..=MAX_OLE_DATE).contains(&date) {
        return None;
    }
    let half_sec = 0.5 / 86400.0;
    let adjusted = if date <= 0.0 {
        date - half_sec
    } else {
        date + half_sec
    };
    let abs_adj = adjusted.abs();
    let days_abs = (adjusted as i64) + 693959;
    let secs_in_day = ((abs_adj - abs_adj.floor()) * 86400.0) as i32;

    let mut is_4_year_leap = true;
    let n400_years = (days_abs / 146097) as i32;
    let mut rem = (days_abs % 146097) as i32;
    let n400_centuries = (rem - 1) / 36524;
    let n4_years;
    let n4_day;
    let n4_year;
    if n400_centuries != 0 {
        let century_rem = (rem - 1) % 36524;
        rem = century_rem + 1;
        n4_years = rem / 1461;
        if n4_years == 0 {
            is_4_year_leap = false;
            n4_year = century_rem / 365;
            n4_day = century_rem % 365;
        } else {
            let r4 = rem % 1461;
            n4_year = (r4 - 1) / 365;
            n4_day = if n4_year != 0 { (r4 - 1) % 365 } else { r4 };
        }
    } else {
        n4_years = rem / 1461;
        let r4 = rem % 1461;
        n4_year = (r4 - 1) / 365;
        n4_day = if n4_year != 0 { (r4 - 1) % 365 } else { r4 };
    }

    let year = n400_years * 400 + n400_centuries * 100 + n4_years * 4 + n4_year;
    let (month, day) = if n4_year == 0 && is_4_year_leap {
        if n4_day == 59 {
            (2, 29)
        } else {
            let doy = if n4_day >= 60 { n4_day } else { n4_day + 1 };
            let mut m = (doy >> 5) + 1;
            while m < 12 && doy > CUM_MONTH_DAYS[m as usize] {
                m += 1;
            }
            (m, doy - CUM_MONTH_DAYS[(m - 1) as usize])
        }
    } else {
        let doy = n4_day + 1;
        let mut m = (doy >> 5) + 1;
        while m < 12 && doy > CUM_MONTH_DAYS[m as usize] {
            m += 1;
        }
        (m, doy - CUM_MONTH_DAYS[(m - 1) as usize])
    };

    let hour = (secs_in_day / 3600).clamp(0, 23);
    let minute = ((secs_in_day / 60) % 60).clamp(0, 59);
    let second = (secs_in_day % 60).clamp(0, 59);
    Some((year, month, day, hour, minute, second))
}

/// Parses a MySQL DATETIME/TIMESTAMP/DATE/TIME/YEAR text value into OLE `DATE`.
pub fn parse_mysql_date_field(col_type: u8, text: &str) -> Option<f64> {
    let trimmed = text.trim();
    match col_type {
        7 | 12 | 17 | 18 => {
            // TIMESTAMP / DATETIME: "YYYY-MM-DD HH:MM:SS[.fff]" or legacy "YYYYMMDDHHMMSS"
            if trimmed.contains('-') {
                parse_ymd_hms_str(trimmed)
            } else if trimmed.len() >= 14 && trimmed.bytes().all(|b| b.is_ascii_digit()) {
                let y = trimmed[0..4].parse().ok()?;
                let m = trimmed[4..6].parse().ok()?;
                let d = trimmed[6..8].parse().ok()?;
                let hh = trimmed[8..10].parse().ok()?;
                let mm = trimmed[10..12].parse().ok()?;
                let ss = trimmed[12..14].parse().ok()?;
                Some(date_from_ymd_hms(y, m, d, hh, mm, ss).unwrap_or(MIN_OLE_DATE))
            } else {
                Some(0.0)
            }
        }
        10 | 14 => {
            // DATE: "YYYY-MM-DD"
            let full = format!("{trimmed} 0:0:0");
            parse_ymd_hms_str(&full)
        }
        11 | 19 => {
            // TIME: "HH:MM:SS[.fff]" -> "2000-1-1 HH:MM:SS"
            let full = format!("2000-1-1 {trimmed}");
            parse_ymd_hms_str(&full)
        }
        13 => {
            // YEAR: "YYYY" -> "YYYY-1-1 0:0:0"
            let y_part = trimmed.get(..4).unwrap_or(trimmed);
            let full = format!("{y_part}-1-1 0:0:0");
            parse_ymd_hms_str(&full)
        }
        _ => None,
    }
}

fn parse_ymd_hms_str(s: &str) -> Option<f64> {
    let (date_s, time_s) = s.split_once(' ').unwrap_or((s, "0:0:0"));
    let mut dp = date_s.split('-');
    let y: i32 = dp.next()?.parse().ok()?;
    let m: i32 = dp.next()?.parse().ok()?;
    let d: i32 = dp.next()?.parse().ok()?;
    let time_no_frac = time_s.split('.').next().unwrap_or(time_s);
    let mut tp = time_no_frac.split(':');
    let hh: i32 = tp.next().and_then(|v| v.parse().ok()).unwrap_or(0);
    let mm: i32 = tp.next().and_then(|v| v.parse().ok()).unwrap_or(0);
    let ss: i32 = tp.next().and_then(|v| v.parse().ok()).unwrap_or(0);
    Some(date_from_ymd_hms(y, m, d, hh, mm, ss).unwrap_or(MIN_OLE_DATE))
}

pub fn format_mysql_datetime(date: f64, kind: i32) -> String {
    let Some((y, m, d, hh, mm, ss)) = ymd_hms_from_date(date) else {
        return String::new();
    };
    match kind {
        10 => format!("{y}-{m}-{d}"),
        11 => format!("{hh}:{mm}:{ss}"),
        12 => format!("{y}-{m}-{d} {hh}:{mm}:{ss}"),
        13 => format!("{y}"),
        _ => String::new(),
    }
}

// ============================================================================
// 7. Raw ABI Helpers for the 6 `edk_raw_cmd!` Commands
// ============================================================================

#[derive(Clone, Debug)]
enum FieldSelector {
    Index(i32),
    Name(String),
}

unsafe fn read_slot_copy(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx).map(|r| ptr::read_unaligned(r))
}

unsafe fn read_ptr_slot(slot: MDataInf) -> UIntPtr {
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base_dt = slot.dt_data_type & !DT_IS_VAR;
    let addr = match base_dt {
        SDT_PTR => {
            if is_var {
                if slot.value.p_uintptr.is_null() { 0 } else { *slot.value.p_uintptr }
            } else {
                slot.value.uintptr_val
            }
        }
        SDT_INT_PTR => {
            if is_var {
                if slot.value.p_intptr.is_null() { 0 } else { *slot.value.p_intptr as usize }
            } else {
                slot.value.intptr_val as usize
            }
        }
        SDT_INT => {
            if is_var {
                if slot.value.p_int.is_null() { 0 } else { (*slot.value.p_int as u32) as usize }
            } else {
                (slot.value.int_val as u32) as usize
            }
        }
        SDT_UINT32 => {
            if is_var {
                if slot.value.p_uint.is_null() { 0 } else { *slot.value.p_uint as usize }
            } else {
                slot.value.uint_val as usize
            }
        }
        SDT_INT64 => {
            if is_var {
                if slot.value.p_int64.is_null() { 0 } else { *slot.value.p_int64 as usize }
            } else {
                slot.value.int64_val as usize
            }
        }
        SDT_UINT64 => {
            if is_var {
                if slot.value.p_uint64.is_null() { 0 } else { *slot.value.p_uint64 as usize }
            } else {
                slot.value.uint64_val as usize
            }
        }
        _ => slot.value.uintptr_val,
    };
    UIntPtr(addr)
}

unsafe fn read_field_selector(slot: MDataInf) -> Option<FieldSelector> {
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base_dt = slot.dt_data_type & !DT_IS_VAR;
    match base_dt {
        SDT_TEXT => {
            let p = if is_var {
                if slot.value.pp_text.is_null() {
                    ptr::null()
                } else {
                    *slot.value.pp_text as *const c_char
                }
            } else {
                slot.value.text_ptr as *const c_char
            };
            Some(FieldSelector::Name(cstr_to_string(p)))
        }
        SDT_INT => {
            let v = if is_var {
                if slot.value.p_int.is_null() { 0 } else { *slot.value.p_int }
            } else {
                slot.value.int_val
            };
            Some(FieldSelector::Index(v))
        }
        SDT_BYTE => {
            let v = if is_var {
                if slot.value.p_byte.is_null() { 0 } else { *slot.value.p_byte }
            } else {
                slot.value.byte_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_SHORT => {
            let v = if is_var {
                if slot.value.p_short.is_null() { 0 } else { *slot.value.p_short }
            } else {
                slot.value.short_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_INT64 => {
            let v = if is_var {
                if slot.value.p_int64.is_null() { 0 } else { *slot.value.p_int64 }
            } else {
                slot.value.int64_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_UINT16 => {
            let v = if is_var {
                if slot.value.p_uint16.is_null() { 0 } else { *slot.value.p_uint16 }
            } else {
                slot.value.uint16_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_UINT32 => {
            let v = if is_var {
                if slot.value.p_uint.is_null() { 0 } else { *slot.value.p_uint }
            } else {
                slot.value.uint_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_UINT64 => {
            let v = if is_var {
                if slot.value.p_uint64.is_null() { 0 } else { *slot.value.p_uint64 }
            } else {
                slot.value.uint64_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_FLOAT => {
            let v = if is_var {
                if slot.value.p_float.is_null() { 0.0 } else { *slot.value.p_float }
            } else {
                slot.value.float_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_DOUBLE => {
            let v = if is_var {
                if slot.value.p_double.is_null() { 0.0 } else { *slot.value.p_double }
            } else {
                slot.value.double_val
            };
            Some(FieldSelector::Index(v as i64 as i32))
        }
        SDT_INT_PTR => {
            let v = if is_var {
                if slot.value.p_intptr.is_null() { 0 } else { *slot.value.p_intptr }
            } else {
                slot.value.intptr_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        SDT_PTR => {
            let v = if is_var {
                if slot.value.p_uintptr.is_null() { 0 } else { *slot.value.p_uintptr }
            } else {
                slot.value.uintptr_val
            };
            Some(FieldSelector::Index(v as i32))
        }
        _ => None,
    }
}

fn resolve_col_index(rs: &MysqlResult, sel: &FieldSelector) -> Option<usize> {
    match sel {
        FieldSelector::Index(i) => {
            if *i >= 0 && (*i as usize) < rs.fields.len() {
                Some(*i as usize)
            } else {
                None
            }
        }
        FieldSelector::Name(name) => rs.find_field(name),
    }
}

fn parse_c_i64(s: &str) -> i64 {
    let trimmed = s.trim_start();
    let bytes = trimmed.as_bytes();
    let mut i = 0usize;
    if bytes.get(i).is_some_and(|&b| b == b'+' || b == b'-') {
        i += 1;
    }
    let start_digits = i;
    while bytes.get(i).is_some_and(|b| b.is_ascii_digit()) {
        i += 1;
    }
    if i == start_digits {
        return 0;
    }
    trimmed[..i].parse::<i64>().unwrap_or(0)
}

fn parse_c_f64(s: &str) -> f64 {
    let trimmed = s.trim_start();
    if let Ok(v) = trimmed.parse::<f64>() {
        return v;
    }
    // Fallback: take longest valid float prefix (matches C `atof`).
    let bytes = trimmed.as_bytes();
    let mut end = 0usize;
    while end < bytes.len()
        && matches!(
            bytes[end],
            b'0'..=b'9' | b'+' | b'-' | b'.' | b'e' | b'E'
        )
    {
        end += 1;
    }
    while end > 0 {
        if let Ok(v) = trimmed[..end].parse::<f64>() {
            return v;
        }
        end -= 1;
    }
    0.0
}

unsafe fn set_ret_bool(ret: *mut MDataInf, v: bool) {
    if !ret.is_null() {
        let mut slot = MDataInf::zeroed();
        slot.value.bool_val = if v { 1 } else { 0 };
        slot.dt_data_type = SDT_BOOL;
        ptr::write_unaligned(ret, slot);
    }
}

unsafe fn set_ret_int(ret: *mut MDataInf, v: i32) {
    if !ret.is_null() {
        let mut slot = MDataInf::zeroed();
        slot.value.int_val = v;
        slot.dt_data_type = SDT_INT;
        ptr::write_unaligned(ret, slot);
    }
}

unsafe fn set_ret_text(ret: *mut MDataInf, s: &str) {
    if !ret.is_null() {
        let mut slot = MDataInf::zeroed();
        slot.value.text_ptr = host::clone_text(s);
        slot.dt_data_type = SDT_TEXT;
        ptr::write_unaligned(ret, slot);
    }
}

/// Raw implementation of Cmd 6 `读字段值` (`mysql_elib_mysql_fetch_text`).
pub fn raw_fetch_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1), Some(a2)) = (
            read_slot_copy(args, 0),
            read_slot_copy(args, 1),
            read_slot_copy(args, 2),
        ) else {
            set_ret_bool(ret, false);
            return;
        };

        let res_handle = read_ptr_slot(a0);
        let Some(rs_arc) = get_result(res_handle) else {
            set_ret_bool(ret, false);
            return;
        };
        let Some(sel) = read_field_selector(a1) else {
            set_ret_bool(ret, false);
            return;
        };

        let (col_type, cell_opt) = {
            let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
            let Some(col_idx) = resolve_col_index(&rs, &sel) else {
                set_ret_bool(ret, false);
                return;
            };
            let Some(row) = rs.peek_row() else {
                set_ret_bool(ret, false);
                return;
            };
            let col_type = rs.fields[col_idx].column_type;
            let cell = row.get(col_idx).and_then(|c| c.clone());
            (col_type, cell)
        };

        let out_dt = a2.dt_data_type & !DT_IS_VAR;

        // Free previous text/bin allocation before writing new value.
        if out_dt == SDT_TEXT && !a2.value.pp_text.is_null() {
            host::free(*a2.value.pp_text as *mut c_void);
            *a2.value.pp_text = ptr::null_mut();
        } else if out_dt == SDT_BIN && !a2.value.pp_bin.is_null() {
            host::free(*a2.value.pp_bin as *mut c_void);
            *a2.value.pp_bin = ptr::null_mut();
        }

        match cell_opt {
            None => match out_dt {
                SDT_BYTE => {
                    if !a2.value.p_byte.is_null() {
                        *a2.value.p_byte = 0;
                    }
                }
                SDT_SHORT => {
                    if !a2.value.p_short.is_null() {
                        *a2.value.p_short = 0;
                    }
                }
                SDT_INT => {
                    if !a2.value.p_int.is_null() {
                        *a2.value.p_int = 0;
                    }
                }
                SDT_INT64 => {
                    if !a2.value.p_int64.is_null() {
                        *a2.value.p_int64 = 0;
                    }
                }
                SDT_UINT16 => {
                    if !a2.value.p_uint16.is_null() {
                        *a2.value.p_uint16 = 0;
                    }
                }
                SDT_UINT32 => {
                    if !a2.value.p_uint.is_null() {
                        *a2.value.p_uint = 0;
                    }
                }
                SDT_UINT64 => {
                    if !a2.value.p_uint64.is_null() {
                        *a2.value.p_uint64 = 0;
                    }
                }
                SDT_INT_PTR => {
                    if !a2.value.p_intptr.is_null() {
                        *a2.value.p_intptr = 0;
                    }
                }
                SDT_PTR => {
                    if !a2.value.p_uintptr.is_null() {
                        *a2.value.p_uintptr = 0;
                    }
                }
                SDT_FLOAT => {
                    if !a2.value.p_float.is_null() {
                        *a2.value.p_float = 0.0;
                    }
                }
                SDT_DOUBLE => {
                    if !a2.value.p_double.is_null() {
                        *a2.value.p_double = 0.0;
                    }
                }
                SDT_BOOL => {
                    if !a2.value.p_bool.is_null() {
                        *a2.value.p_bool = 0;
                    }
                }
                SDT_DATE_TIME => {
                    if !a2.value.p_date.is_null() {
                        *a2.value.p_date = MIN_OLE_DATE;
                    }
                }
                SDT_TEXT => {
                    if !a2.value.pp_text.is_null() {
                        *a2.value.pp_text = host::clone_text("");
                    }
                }
                SDT_BIN => {
                    if !a2.value.pp_bin.is_null() {
                        *a2.value.pp_bin = host::clone_bin(&[]);
                    }
                }
                _ => {}
            },
            Some(bytes) => {
                let text = String::from_utf8_lossy(&bytes);
                match out_dt {
                    SDT_BYTE => {
                        if !a2.value.p_byte.is_null() {
                            *a2.value.p_byte = parse_c_i64(&text) as u8;
                        }
                    }
                    SDT_SHORT => {
                        if !a2.value.p_short.is_null() {
                            *a2.value.p_short = parse_c_i64(&text) as i16;
                        }
                    }
                    SDT_INT => {
                        if !a2.value.p_int.is_null() {
                            *a2.value.p_int = parse_c_i64(&text) as i32;
                        }
                    }
                    SDT_INT64 => {
                        if !a2.value.p_int64.is_null() {
                            *a2.value.p_int64 = parse_c_i64(&text);
                        }
                    }
                    SDT_UINT16 => {
                        if !a2.value.p_uint16.is_null() {
                            *a2.value.p_uint16 = parse_c_i64(&text) as u16;
                        }
                    }
                    SDT_UINT32 => {
                        if !a2.value.p_uint.is_null() {
                            *a2.value.p_uint = parse_c_i64(&text) as u32;
                        }
                    }
                    SDT_UINT64 => {
                        if !a2.value.p_uint64.is_null() {
                            *a2.value.p_uint64 = text.trim().parse::<u64>().unwrap_or(0);
                        }
                    }
                    SDT_INT_PTR => {
                        if !a2.value.p_intptr.is_null() {
                            *a2.value.p_intptr = parse_c_i64(&text) as isize;
                        }
                    }
                    SDT_PTR => {
                        if !a2.value.p_uintptr.is_null() {
                            *a2.value.p_uintptr = text.trim().parse::<usize>().unwrap_or(0);
                        }
                    }
                    SDT_FLOAT => {
                        if !a2.value.p_float.is_null() {
                            *a2.value.p_float = parse_c_f64(&text) as f32;
                        }
                    }
                    SDT_DOUBLE => {
                        if !a2.value.p_double.is_null() {
                            *a2.value.p_double = parse_c_f64(&text);
                        }
                    }
                    SDT_BOOL => {
                        if !a2.value.p_bool.is_null() {
                            let truthy = bytes
                                .first()
                                .copied()
                                .is_some_and(|b| b != b'0' && b != 0);
                            *a2.value.p_bool = if truthy { 1 } else { 0 };
                        }
                    }
                    SDT_DATE_TIME => {
                        if !a2.value.p_date.is_null() {
                            if let Some(dt) = parse_mysql_date_field(col_type, &text) {
                                *a2.value.p_date = dt;
                            }
                        }
                    }
                    SDT_TEXT => {
                        if !a2.value.pp_text.is_null() {
                            let nul_pos =
                                bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
                            let raw_slice = &bytes[..nul_pos];
                            let dst = host::alloc(raw_slice.len() + 1) as *mut u8;
                            if !dst.is_null() {
                                if !raw_slice.is_empty() {
                                    ptr::copy_nonoverlapping(
                                        raw_slice.as_ptr(),
                                        dst,
                                        raw_slice.len(),
                                    );
                                }
                                *dst.add(raw_slice.len()) = 0;
                            }
                            *a2.value.pp_text = dst as *mut c_char;
                        }
                    }
                    SDT_BIN => {
                        if !a2.value.pp_bin.is_null() {
                            *a2.value.pp_bin = host::clone_bin(&bytes);
                        }
                    }
                    _ => {}
                }
            }
        }

        set_ret_bool(ret, true);
    }
}

/// Raw implementation of Cmd 22 `取字段属性` (`mysql_elib_mysql_fetch_field_type`).
pub fn raw_fetch_field_type(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1)) = (read_slot_copy(args, 0), read_slot_copy(args, 1)) else {
            set_ret_int(ret, -1);
            return;
        };
        let res_handle = read_ptr_slot(a0);
        let Some(rs_arc) = get_result(res_handle) else {
            set_ret_int(ret, -1);
            return;
        };
        let Some(sel) = read_field_selector(a1) else {
            set_ret_int(ret, -1);
            return;
        };
        let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
        let Some(col_idx) = resolve_col_index(&rs, &sel) else {
            set_ret_int(ret, -1);
            return;
        };
        let custom = mysql_type_to_custom_type(rs.fields[col_idx].column_type);
        set_ret_int(ret, custom);
    }
}

/// Raw implementation of Cmd 47 `字段是否为空` (`mysql_elib_mysql_field_is_null`).
/// Note: matching original semantics, returns `true` if NOT NULL, `false` if NULL or error.
pub fn raw_field_is_null(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1)) = (read_slot_copy(args, 0), read_slot_copy(args, 1)) else {
            set_ret_bool(ret, false);
            return;
        };
        let res_handle = read_ptr_slot(a0);
        let Some(rs_arc) = get_result(res_handle) else {
            set_ret_bool(ret, false);
            return;
        };
        let Some(sel) = read_field_selector(a1) else {
            set_ret_bool(ret, false);
            return;
        };
        let rs = rs_arc.lock().unwrap_or_else(|e| e.into_inner());
        let Some(col_idx) = resolve_col_index(&rs, &sel) else {
            set_ret_bool(ret, false);
            return;
        };
        let Some(row) = rs.peek_row() else {
            set_ret_bool(ret, false);
            return;
        };
        let not_null = row.get(col_idx).is_some_and(|c| c.is_some());
        set_ret_bool(ret, not_null);
    }
}

/// Raw implementation of Cmd 45 `到MYSQL文本` (`mysql_elib_mysql_type`).
pub fn raw_to_mysql_text(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let Some(a0) = read_slot_copy(args, 0) else {
            set_ret_text(ret, "");
            return;
        };
        let is_var = (a0.dt_data_type & DT_IS_VAR) != 0;
        let base_dt = a0.dt_data_type & !DT_IS_VAR;
        match base_dt {
            SDT_BOOL => {
                let b = if is_var {
                    !a0.value.p_bool.is_null() && *a0.value.p_bool != 0
                } else {
                    a0.value.bool_val != 0
                };
                set_ret_text(ret, if b { "1" } else { "0" });
            }
            SDT_DATE_TIME => {
                let d = if is_var {
                    if a0.value.p_date.is_null() {
                        return set_ret_text(ret, "");
                    }
                    *a0.value.p_date
                } else {
                    a0.value.date_val
                };
                let kind = match read_slot_copy(args, 1) {
                    Some(a1) if a1.dt_data_type != SDT_NULL => a1.value.int_val,
                    _ => 12,
                };
                let formatted = format_mysql_datetime(d, kind);
                set_ret_text(ret, &formatted);
            }
            _ => set_ret_text(ret, ""),
        }
    }
}

unsafe fn get_compound_ptr<T>(slot: MDataInf) -> *const T {
    if slot.dt_data_type == SDT_NULL {
        return ptr::null();
    }
    if (slot.dt_data_type & DT_IS_VAR) != 0 {
        if slot.value.pp_compound_data.is_null() {
            ptr::null()
        } else {
            (*slot.value.pp_compound_data) as *const T
        }
    } else {
        slot.value.compound_data as *const T
    }
}

/// Raw implementation of Cmd 29 `创建表` (`mysql_elib_mysql_create_table`).
pub fn raw_create_table(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1), Some(a2)) = (
            read_slot_copy(args, 0),
            read_slot_copy(args, 1),
            read_slot_copy(args, 2),
        ) else {
            set_ret_bool(ret, false);
            return;
        };
        let handle = read_ptr_slot(a0);
        if get_conn(handle).is_none() {
            set_ret_bool(ret, false);
            return;
        }
        let table = cstr_to_string(a1.value.text_ptr);
        let ary_raw = if (a2.dt_data_type & DT_IS_VAR) != 0 {
            if a2.value.pp_ary_data.is_null() {
                ptr::null()
            } else {
                *a2.value.pp_ary_data as *const u8
            }
        } else {
            a2.value.ary_data as *const u8
        };
        if ary_raw.is_null() {
            set_ret_bool(ret, false);
            return;
        }
        let dims = ptr::read_unaligned(ary_raw as *const i32);
        if dims <= 0 || dims > 16 {
            set_ret_bool(ret, false);
            return;
        }
        let mut total: usize = 1;
        for d in 0..(dims as usize) {
            let dim_len = ptr::read_unaligned(ary_raw.add(4 * (1 + d)) as *const i32);
            if dim_len < 0 {
                set_ret_bool(ret, false);
                return;
            }
            total = total.saturating_mul(dim_len as usize);
        }
        let header_bytes = 4 * (1 + dims as usize);
        let ptr_table = ary_raw.add(header_bytes) as *const *const FieldInfoAbi;

        let mut specs = Vec::with_capacity(total);
        for i in 0..total {
            let elem_ptr = ptr::read_unaligned(ptr_table.add(i));
            if let Some(spec) = read_field_spec(elem_ptr) {
                specs.push(spec);
            }
        }

        let Some(fields_sql) = build_table_fields_sql(&specs) else {
            set_ret_bool(ret, false);
            return;
        };
        let sql = format!("create table {table} ({fields_sql})");
        let ok = query(handle, &sql);
        set_ret_bool(ret, ok);
    }
}

/// Raw implementation of Cmd 30 `修改表` (`mysql_elib_mysql_change_table`).
pub fn raw_change_table(ret: *mut MDataInf, args: &[MDataInf]) {
    unsafe {
        let (Some(a0), Some(a1), Some(a2), Some(a3), Some(a4)) = (
            read_slot_copy(args, 0),
            read_slot_copy(args, 1),
            read_slot_copy(args, 2),
            read_slot_copy(args, 3),
            read_slot_copy(args, 4),
        ) else {
            set_ret_bool(ret, false);
            return;
        };
        let handle = read_ptr_slot(a0);
        if get_conn(handle).is_none() {
            set_ret_bool(ret, false);
            return;
        }
        let table = cstr_to_string(a1.value.text_ptr);
        let alter_ptr = get_compound_ptr::<TableAlterAbi>(a2);
        let alter = read_table_alter_spec(alter_ptr).unwrap_or(TableAlterSpec {
            field_name: String::new(),
            field_info: String::new(),
            index: String::new(),
            primary: String::new(),
        });
        let alter_type = a4.value.int_val;
        let field = if alter_type == 1 || alter_type == 2 {
            let field_ptr = get_compound_ptr::<FieldInfoAbi>(a3);
            read_field_spec(field_ptr)
        } else {
            None
        };

        let Some(sql) = build_change_table_sql(&table, &alter, field.as_ref(), alter_type) else {
            set_ret_bool(ret, false);
            return;
        };
        let ok = query(handle, &sql);
        set_ret_bool(ret, ok);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ole_date_roundtrip_matches_original() {
        let cases = [
            (100, 1, 1, 0, 0, 0, -657434.0),
            (1899, 12, 29, 6, 0, 0, -1.25),
            (1899, 12, 30, 0, 0, 0, 0.0),
            (2000, 1, 1, 0, 0, 0, 36526.0),
            (2000, 1, 1, 23, 33, 34, 36526.0 + (23 * 3600 + 33 * 60 + 34) as f64 / 86400.0),
            (2024, 2, 29, 12, 0, 0, 45351.5),
            (2026, 12, 9, 18, 30, 45, date_from_ymd_hms(2026, 12, 9, 18, 30, 45).unwrap()),
        ];
        for (y, m, d, hh, mm, ss, expected) in cases {
            let v = date_from_ymd_hms(y, m, d, hh, mm, ss).unwrap();
            assert!((v - expected).abs() < 1e-9, "date_from_ymd_hms mismatch: {v} vs {expected}");
            let back = ymd_hms_from_date(v).unwrap();
            assert_eq!(back, (y, m, d, hh, mm, ss));
        }
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 10),
            "2026-12-9"
        );
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 11),
            "8:5:3"
        );
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 12),
            "2026-12-9 8:5:3"
        );
        assert_eq!(
            format_mysql_datetime(date_from_ymd_hms(2026, 12, 9, 8, 5, 3).unwrap(), 13),
            "2026"
        );
    }

    #[test]
    fn sql_builders_match_original() {
        assert_eq!(
            build_select_sql("users", "id,name", "id=1", "id DESC"),
            "select id,name from users where id=1 order by id DESC"
        );
        assert_eq!(
            build_write_bin_sql("t", "blob_col", None, Some(&[0xDE, 0xAD, 0x05])),
            "insert into t set blob_col = 0xdead05"
        );
        assert_eq!(
            build_write_bin_sql("t", "blob_col", Some("id=1"), None),
            "update t set blob_col=NULL where id=1"
        );
        assert_eq!(
            build_write_bin_sql("t", "blob_col", Some("id=1"), Some(&[])),
            "update t set blob_col='' where id=1"
        );
    }

    #[test]
    fn create_table_ddl_builder() {
        let specs = vec![
            FieldSpec {
                kind: 1,
                field_name: "id".into(),
                field_type: 3, // int
                allow_null: false,
                field_default: String::new(),
                increment: true,
                type_append: 2, // UNSIGNED
                content_append: String::new(),
                primary_key: String::new(),
                index: String::new(),
            },
            FieldSpec {
                kind: 1,
                field_name: "name".into(),
                field_type: 253, // varchar
                allow_null: true,
                field_default: "guest".into(),
                increment: false,
                type_append: 1, // max len
                content_append: "64".into(),
                primary_key: String::new(),
                index: String::new(),
            },
            FieldSpec {
                kind: 2,
                field_name: String::new(),
                field_type: 0,
                allow_null: false,
                field_default: String::new(),
                increment: false,
                type_append: 0,
                content_append: "idx_name".into(),
                primary_key: "id".into(),
                index: "name".into(),
            },
        ];
        let ddl = build_table_fields_sql(&specs).unwrap();
        assert_eq!(
            ddl,
            "id int UNSIGNED NOT NULL AUTO_INCREMENT, name varchar(64) DEFAULT 'guest', PRIMARY KEY (id), INDEX idx_name (name)"
        );
    }

    #[test]
    fn raw_pointer_handle_lifecycle_and_double_free_safety() {
        use crate::proto::ColumnDef;
        let rs = MysqlResult {
            fields: vec![ColumnDef {
                name: "id".into(),
                org_name: "id".into(),
                table: "t".into(),
                schema: "db".into(),
                charset: 45,
                column_length: 11,
                column_type: 3,
                flags: 0,
                decimals: 0,
            }],
            rows: vec![vec![Some(b"42".to_vec())]],
            cursor: 0,
        };
        let ptr_handle = alloc_result_ptr(rs);
        assert_ne!(ptr_handle.0, 0);
        assert_eq!(num_rows(ptr_handle), 1);
        assert_eq!(num_fields(ptr_handle), 1);
        assert_eq!(field_name(ptr_handle, 0).as_deref(), Some("id"));
        assert_eq!(fetch_field_len(ptr_handle, 0), 2);
        free_result(ptr_handle);
        // Double free and post-free queries are safe no-ops.
        free_result(ptr_handle);
        assert_eq!(num_rows(ptr_handle), 0);
        assert_eq!(fetch_field_len(ptr_handle, 0), -1);
    }
}
