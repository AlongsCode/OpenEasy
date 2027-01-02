//! MySQL user and privilege management commands.

use edk::UIntPtr;

use crate::proto::MysqlConn;

use super::handles::{get_conn, record_debug_sql};
use super::operations::query;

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
