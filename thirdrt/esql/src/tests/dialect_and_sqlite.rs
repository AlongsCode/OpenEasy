use core::ffi::c_void;
use core::ptr;
use std::sync::atomic::Ordering;

use edk::abi::*;

use crate::{commands, pool};

use super::mock_host::{
    mk_i32_arg, mk_text_arg, mock_notify_sys, wait_task, HOST_TEST_LOCK, MOCK_NEXT_TID,
};

// ----------------------------------------------------------------------------
// DSN Dialect Parsing & Invalid DSN Graceful Errors
// ----------------------------------------------------------------------------

#[test]
fn dsn_dialect_parsing_and_invalid_dsn_errors() {
    use crate::dialect::{parse_dsn, Dialect};

    let p1 = parse_dsn("sqlite::memory:").unwrap();
    assert_eq!(p1.dialect, Dialect::Sqlite);
    assert!(p1.sqlite_in_memory);

    let p2 = parse_dsn("sqlite://C:\\data\\app.db").unwrap();
    assert_eq!(p2.dialect, Dialect::Sqlite);
    assert!(!p2.sqlite_in_memory);

    let p3 = parse_dsn("mysql://root:pwd@127.0.0.1:3306/demo").unwrap();
    assert_eq!(p3.dialect, Dialect::MySql);

    let p4 = parse_dsn("postgres://pg:pwd@localhost:5432/demo").unwrap();
    assert_eq!(p4.dialect, Dialect::Postgres);

    let p5 = parse_dsn("postgresql://pg:pwd@localhost:5432/demo").unwrap();
    assert_eq!(p5.dialect, Dialect::Postgres);

    assert!(parse_dsn("").is_err());
    assert!(parse_dsn("oracle://localhost/xe").is_err());

    let pool = pool::SqlPoolInner::new();
    assert!(!pool.connect_sync("unknown://host/db", 5, 1000));
    assert!(!pool.is_connected());
    assert_eq!(pool.driver_name(), "");
    assert!(pool.last_error().contains("不支持的数据库连接串协议"));
}

// ----------------------------------------------------------------------------
// Placeholder Rewriter (? <-> $1,$2 Skipping String Literals & Comments)
// ----------------------------------------------------------------------------

#[test]
fn placeholder_rewriter_skips_literals_identifiers_and_comments() {
    use crate::dialect::{rewrite_placeholders, Dialect};
    use crate::value::SqlValue;

    let sql = "SELECT '?' AS q, 'it''s?' AS e, \"col?name\" FROM users -- ?\n/* ? ? */ WHERE name = ? AND tag = $$?$$ AND age > ?";
    let params = vec![SqlValue::Text("Alice".into()), SqlValue::Int(18)];

    let (pg_sql, pg_params) = rewrite_placeholders(sql, Dialect::Postgres, &params).unwrap();
    assert_eq!(
        pg_sql,
        "SELECT '?' AS q, 'it''s?' AS e, \"col?name\" FROM users -- ?\n/* ? ? */ WHERE name = $1 AND tag = $$?$$ AND age > $2"
    );
    assert_eq!(pg_params, params);

    // Reverse rewrite ($2, $1 -> ?, ?) for SQLite/MySQL with parameter reordering
    let pg_native = "SELECT * FROM users WHERE age = $2 AND name = $1 AND note != '$1'";
    let (sq_sql, sq_params) = rewrite_placeholders(pg_native, Dialect::Sqlite, &params).unwrap();
    assert_eq!(
        sq_sql,
        "SELECT * FROM users WHERE age = ? AND name = ? AND note != '$1'"
    );
    assert_eq!(
        sq_params,
        vec![SqlValue::Int(18), SqlValue::Text("Alice".into())]
    );

    // MySQL backslash-escaped quote inside single-quoted string
    let mysql_sql = r"SELECT 'a\'?' AS s WHERE x = ?";
    let (my_sql, _) =
        rewrite_placeholders(mysql_sql, Dialect::MySql, &[SqlValue::Int(7)]).unwrap();
    assert_eq!(my_sql, mysql_sql);
}

// ----------------------------------------------------------------------------
// Parameterized SQL Injection Protection & File-backed SQLite
// ----------------------------------------------------------------------------

#[test]
fn sqlite_parameterized_anti_injection_and_file_persistence() {
    let tmp_db = std::env::temp_dir().join(format!(
        "esql_test_file_{}_{}.db",
        std::process::id(),
        MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed)
    ));
    let _ = std::fs::remove_file(&tmp_db);
    let dsn = format!("sqlite://{}", tmp_db.display());

    let pool = pool::SqlPoolInner::new();
    assert!(pool.connect_sync(&dsn, 4, 5000), "err: {}", pool.last_error());
    assert!(pool.is_connected());
    assert_eq!(pool.driver_name(), "sqlite");
    assert!(pool.ping_sync());

    assert!(
        pool.execute_sync(
            "CREATE TABLE accounts (id INTEGER PRIMARY KEY AUTOINCREMENT, username TEXT NOT NULL, balance INTEGER NOT NULL)",
            None
        ) >= 0
    );
    assert_eq!(
        pool.execute_sync(
            "INSERT INTO accounts (username, balance) VALUES (?, ?)",
            Some(r#"["admin", 9999]"#)
        ),
        1
    );
    assert_eq!(pool.last_insert_id(), 1);
    assert_eq!(
        pool.execute_sync(
            "INSERT INTO accounts (username, balance) VALUES (?, ?)",
            Some(r#"["bob", 100]"#)
        ),
        1
    );
    assert_eq!(pool.last_insert_id(), 2);

    // SQL Injection payload MUST NOT match admin or drop table!
    let inj_json = pool.query_json_sync(
        "SELECT * FROM accounts WHERE username = ?",
        Some(r#"["' OR '1'='1"]"#),
    );
    assert_eq!(inj_json, "[]");

    let drop_payload = r#"["'; DROP TABLE accounts; --", 0]"#;
    assert_eq!(
        pool.execute_sync(
            "INSERT INTO accounts (username, balance) VALUES (?, ?)",
            Some(drop_payload)
        ),
        1
    );
    // Table still intact with 3 rows and exact literal stored!
    assert_eq!(
        pool.query_scalar_int_sync("SELECT COUNT(*) FROM accounts", None, -1),
        3
    );
    assert_eq!(
        pool.query_scalar_text_sync(
            "SELECT username FROM accounts WHERE id = ?",
            Some("[3]"),
            ""
        ),
        "'; DROP TABLE accounts; --"
    );

    let one = pool.query_one_json_sync(
        "SELECT username, balance FROM accounts WHERE username = ?",
        Some(r#"["admin"]"#),
    );
    let one_val: serde_json::Value = serde_json::from_str(&one).unwrap();
    assert_eq!(one_val["username"], "admin");
    assert_eq!(one_val["balance"], 9999);

    // Missing row returns empty string for QueryOneJson & default for scalars
    assert_eq!(
        pool.query_one_json_sync("SELECT * FROM accounts WHERE id = ?", Some("[999]")),
        ""
    );
    assert_eq!(
        pool.query_scalar_text_sync(
            "SELECT username FROM accounts WHERE id = ?",
            Some("[999]"),
            "fallback"
        ),
        "fallback"
    );
    assert_eq!(
        pool.query_scalar_int_sync(
            "SELECT balance FROM accounts WHERE id = ?",
            Some("[999]"),
            -42
        ),
        -42
    );

    pool.close();
    assert!(!pool.is_connected());

    // Re-open file DB and confirm data persisted!
    assert!(pool.connect_sync(&dsn, 2, 5000));
    assert_eq!(
        pool.query_scalar_int_sync("SELECT COUNT(*) FROM accounts", None, 0),
        3
    );
    pool.close();
    let _ = std::fs::remove_file(&tmp_db);
    let _ = std::fs::remove_file(format!("{}-wal", tmp_db.display()));
    let _ = std::fs::remove_file(format!("{}-shm", tmp_db.display()));
}

// ----------------------------------------------------------------------------
// Async Coroutine Commands (@异步 + @可错误) via Raw EDK ABI
// ----------------------------------------------------------------------------

#[test]
fn sqlite_async_fallible_commands_via_edk_abi() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    let mut pool_slot: *mut c_void = ptr::null_mut();
    let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
    let mut pool_self = MDataInf::zeroed();
    pool_self.dt_data_type = DT_IS_VAR | local_type(0);
    pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        // ctor
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
        assert!(!pool_slot.is_null());

        // 异步连接 (slot 4)
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut a_conn = [pool_self, mk_text_arg(&dsn), mk_i32_arg(4), mk_i32_arg(5000)];
        (commands::COMMANDS[4].func)(&mut ret, a_conn.len() as i32, a_conn.as_mut_ptr());
        let tid = { ret.value.int64_val };
        assert!(tid > 0);
        let t = wait_task(tid);
        assert_eq!(t.bool_val, Some(true));
        assert!(t.error.is_none());

        // 异步执行 (slot 11): CREATE TABLE + INSERT
        let ddl = std::ffi::CString::new("CREATE TABLE kv (k TEXT PRIMARY KEY, v INTEGER)").unwrap();
        let mut a_ddl = [pool_self, mk_text_arg(&ddl)];
        (commands::COMMANDS[11].func)(&mut ret, a_ddl.len() as i32, a_ddl.as_mut_ptr());
        let t = wait_task(ret.value.int64_val);
        assert!(t.error.is_none());

        let ins = std::ffi::CString::new("INSERT INTO kv (k, v) VALUES (?, ?)").unwrap();
        let p1 = std::ffi::CString::new(r#"["hello", 42]"#).unwrap();
        let mut a_ins = [pool_self, mk_text_arg(&ins), mk_text_arg(&p1)];
        (commands::COMMANDS[11].func)(&mut ret, a_ins.len() as i32, a_ins.as_mut_ptr());
        let t = wait_task(ret.value.int64_val);
        assert_eq!(t.i64_val, Some(1));

        // 异步查询JSON (slot 14)
        let q = std::ffi::CString::new("SELECT k, v FROM kv WHERE k = ?").unwrap();
        let pq = std::ffi::CString::new(r#"["hello"]"#).unwrap();
        let mut a_q = [pool_self, mk_text_arg(&q), mk_text_arg(&pq)];
        (commands::COMMANDS[14].func)(&mut ret, a_q.len() as i32, a_q.as_mut_ptr());
        let t = wait_task(ret.value.int64_val);
        let arr: serde_json::Value = serde_json::from_str(t.text_val.as_deref().unwrap()).unwrap();
        assert_eq!(arr[0]["k"], "hello");
        assert_eq!(arr[0]["v"], 42);

        // 异步查询单行JSON (slot 16)
        (commands::COMMANDS[16].func)(&mut ret, a_q.len() as i32, a_q.as_mut_ptr());
        let t = wait_task(ret.value.int64_val);
        let obj: serde_json::Value = serde_json::from_str(t.text_val.as_deref().unwrap()).unwrap();
        assert_eq!(obj["v"], 42);

        // 异步执行错误 SQL -> 触发 @可错误 complete_error
        let bad = std::ffi::CString::new("SELECT * FROM no_such_table_xyz").unwrap();
        let mut a_bad = [pool_self, mk_text_arg(&bad)];
        (commands::COMMANDS[11].func)(&mut ret, a_bad.len() as i32, a_bad.as_mut_ptr());
        let t = wait_task(ret.value.int64_val);
        assert!(t.error.is_some());
        assert_ne!(t.error.as_ref().unwrap().0, 0);

        // dtor
        (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
        assert!(pool_slot.is_null());
    }
}
