use core::ffi::c_void;
use core::ptr;
use std::sync::atomic::Ordering;

use edk::abi::*;

use crate::{commands, dialect, migration, pool, query_builder, runtime};

use super::mock_host::{
    mk_text_arg, mock_notify_sys, take_ret_json, take_ret_text, wait_task, HOST_TEST_LOCK,
    MOCK_NEXT_TID,
};

// ----------------------------------------------------------------------------
// Versioned SQL Migration (Sync, Async, Idempotency & Tamper Check)
// ----------------------------------------------------------------------------

#[test]
fn versioned_sql_migration_apply_idempotent_tamper_and_async_via_edk_abi() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    // Verify cross-dialect migration table DDL (SQLite / MySQL / PostgreSQL)
    let sq_ddl =
        migration::build_create_migrations_table_ddl(dialect::Dialect::Sqlite, "_esql_migrations")
            .unwrap();
    assert!(sq_ddl.contains("CREATE TABLE IF NOT EXISTS \"_esql_migrations\""));
    assert!(sq_ddl.contains("version TEXT PRIMARY KEY"));

    let pg_ddl = migration::build_create_migrations_table_ddl(
        dialect::Dialect::Postgres,
        "_esql_migrations",
    )
    .unwrap();
    assert!(pg_ddl.contains("CREATE TABLE IF NOT EXISTS \"_esql_migrations\""));
    assert!(pg_ddl.contains("version TEXT PRIMARY KEY"));

    let my_ddl =
        migration::build_create_migrations_table_ddl(dialect::Dialect::MySql, "_esql_migrations")
            .unwrap();
    assert!(my_ddl.contains("CREATE TABLE IF NOT EXISTS `_esql_migrations`"));
    assert!(my_ddl.contains("`version` VARCHAR(255) PRIMARY KEY"));
    assert!(my_ddl.contains("ENGINE=InnoDB"));

    // Verify SQL splitter handles quotes, comments, triggers & dollar quotes safely
    let complex_sql = r#"
            -- header comment with ; semicolon
            CREATE TABLE t1 (id INT, note TEXT);
            /* block comment with ; inside */
            INSERT INTO t1 VALUES (1, 'hello; world ''quoted''; -- not comment');
            CREATE TRIGGER tr_t1 AFTER INSERT ON t1
            BEGIN
                UPDATE t1 SET note = 'triggered' WHERE id = NEW.id;
            END;
            -- trailing comment only
        "#;
    let stmts = migration::split_sql_statements(complex_sql, dialect::Dialect::Sqlite);
    assert_eq!(stmts.len(), 3, "unexpected split: {stmts:?}");
    assert!(stmts[2].contains("CREATE TRIGGER"));
    assert!(stmts[2].contains("END"));

    // Create temporary migration directory with V001 & 002 & V10 ordering test
    let mig_dir = std::env::temp_dir().join(format!(
        "esql_mig_test_{}_{}",
        std::process::id(),
        MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed)
    ));
    let _ = std::fs::remove_dir_all(&mig_dir);
    std::fs::create_dir_all(&mig_dir).unwrap();

    let f1 = mig_dir.join("V001__init.sql");
    let f2 = mig_dir.join("002_seed_users.sql");
    std::fs::write(
        &f1,
        "-- initial schema\n\
         CREATE TABLE mig_users (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, note TEXT);\n\
         /* multi-statement inside single migration */\n\
         CREATE INDEX idx_mig_users_name ON mig_users(name);\n",
    )
    .unwrap();
    std::fs::write(
        &f2,
        "INSERT INTO mig_users (name, note) VALUES ('Alice', 'semi;colon -- kept');\n\
         INSERT INTO mig_users (name, note) VALUES ('Bob', 'second;row');\n",
    )
    .unwrap();

    let mut pool_slot: *mut c_void = ptr::null_mut();
    let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
    let mut pool_self = MDataInf::zeroed();
    pool_self.dt_data_type = DT_IS_VAR | local_type(0);
    pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

    let mut ret = MDataInf::zeroed();
    unsafe {
        (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
        let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
        let mut c_args = [pool_self, mk_text_arg(&dsn)];
        (commands::COMMANDS[3].func)(&mut ret, c_args.len() as i32, c_args.as_mut_ptr());
        assert_eq!({ ret.value.bool_val }, 1);

        // Before any migration, 取已应用迁移 (slot 37) returns empty JSON array []
        (commands::COMMANDS[37].func)(&mut ret, 1, &mut pool_self);
        assert_eq!(take_ret_json(&ret), "[]");

        // 1. Apply 2 SQL migration files via 执行迁移目录 (slot 35)
        let dir_cs = std::ffi::CString::new(mig_dir.to_string_lossy().as_ref()).unwrap();
        let mut m_args = [pool_self, mk_text_arg(&dir_cs)];
        (commands::COMMANDS[35].func)(&mut ret, m_args.len() as i32, m_args.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 2);

        // Verify data from both migrations applied in order
        let q_cnt = std::ffi::CString::new("SELECT COUNT(*) FROM mig_users").unwrap();
        let mut cnt_args = [pool_self, mk_text_arg(&q_cnt)];
        (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
        assert_eq!({ ret.value.int64_val }, 2);

        let q_note =
            std::ffi::CString::new("SELECT note FROM mig_users WHERE name = 'Alice'").unwrap();
        let mut note_args = [pool_self, mk_text_arg(&q_note)];
        (commands::COMMANDS[17].func)(&mut ret, note_args.len() as i32, note_args.as_mut_ptr());
        assert_eq!(take_ret_text(&ret), "semi;colon -- kept");

        // 2. Idempotent re-run returns 0
        (commands::COMMANDS[35].func)(&mut ret, m_args.len() as i32, m_args.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, 0);

        // 3. 取已应用迁移 (slot 37) returns 2 records with {version, name, checksum, applied_at}
        (commands::COMMANDS[37].func)(&mut ret, 1, &mut pool_self);
        let applied_str = take_ret_json(&ret);
        let applied: serde_json::Value = serde_json::from_str(&applied_str).unwrap();
        let arr = applied.as_array().unwrap();
        assert_eq!(arr.len(), 2);
        assert_eq!(arr[0]["version"], "V001");
        assert_eq!(arr[0]["name"], "init");
        assert_eq!(arr[0]["checksum"].as_str().unwrap().len(), 64);
        assert!(!arr[0]["applied_at"].as_str().unwrap().is_empty());
        assert_eq!(arr[1]["version"], "002");
        assert_eq!(arr[1]["name"], "seed_users");

        // 4. Add a 3rd migration (20261230_add_role.sql) and run via 异步执行迁移目录 (slot 36)
        let f3 = mig_dir.join("20261230_add_role.sql");
        std::fs::write(
            &f3,
            "ALTER TABLE mig_users ADD COLUMN role TEXT DEFAULT 'member';\n",
        )
        .unwrap();
        (commands::COMMANDS[36].func)(&mut ret, m_args.len() as i32, m_args.as_mut_ptr());
        let tid = { ret.value.int64_val };
        assert!(tid > 0);
        let task = wait_task(tid);
        assert!(task.error.is_none(), "async migration err: {:?}", task.error);
        assert_eq!(task.i32_val, Some(1));

        // 5. Tamper with already-applied V001__init.sql -> MUST fail with checksum mismatch!
        std::fs::write(
            &f1,
            "CREATE TABLE mig_users (id INTEGER PRIMARY KEY); -- tampered!\n",
        )
        .unwrap();
        (commands::COMMANDS[35].func)(&mut ret, m_args.len() as i32, m_args.as_mut_ptr());
        assert_eq!({ ret.value.int_val }, -1);
        (commands::COMMANDS[9].func)(&mut ret, 1, &mut pool_self);
        let err_msg = take_ret_text(&ret);
        assert!(
            err_msg.contains("校验和不匹配") && err_msg.contains("V001"),
            "expected checksum tamper error, got: {err_msg}"
        );

        // Async migration also reports tamper via @可错误 complete_error
        (commands::COMMANDS[36].func)(&mut ret, m_args.len() as i32, m_args.as_mut_ptr());
        let t_err = wait_task(ret.value.int64_val);
        assert!(t_err.error.is_some());
        assert!(t_err.error.as_ref().unwrap().1.contains("校验和不匹配"));

        (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
        assert!(pool_slot.is_null());
    }
    let _ = std::fs::remove_dir_all(&mig_dir);
}

// ----------------------------------------------------------------------------
// Edge Cases: Migration Ordering (V2 < V10), Rollback Atomicity, Custom Table & QB Bounds
// ----------------------------------------------------------------------------

#[test]
fn migration_ordering_rollback_atomicity_custom_table_and_qb_edge_cases() {
    let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
    edk::host::set_notify_sys(Some(mock_notify_sys));

    // 1. Verify numeric version ordering: V2 sorts BEFORE V10, and transactional rollback on failure
    let mig_dir = std::env::temp_dir().join(format!(
        "esql_mig_edge_{}_{}",
        std::process::id(),
        MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed)
    ));
    let _ = std::fs::remove_dir_all(&mig_dir);
    std::fs::create_dir_all(&mig_dir).unwrap();

    std::fs::write(
        mig_dir.join("V10__tenth.sql"),
        "INSERT INTO seq_log (step) VALUES ('tenth');",
    )
    .unwrap();
    std::fs::write(
        mig_dir.join("V2__second.sql"),
        "CREATE TABLE seq_log (id INTEGER PRIMARY KEY AUTOINCREMENT, step TEXT);\n\
         INSERT INTO seq_log (step) VALUES ('second');",
    )
    .unwrap();

    let pool = pool::SqlPoolInner::new();
    assert!(pool.connect_sync("sqlite::memory:", 1, 5000));
    assert_eq!(
        pool.run_migrations_sync(&mig_dir.to_string_lossy(), Some("custom_mig_hist")),
        2,
        "err: {}",
        pool.last_error()
    );
    let rows: serde_json::Value = serde_json::from_str(
        &pool.query_json_sync("SELECT step FROM seq_log ORDER BY id ASC", None),
    )
    .unwrap();
    assert_eq!(rows[0]["step"], "second");
    assert_eq!(rows[1]["step"], "tenth");

    let hist: serde_json::Value =
        serde_json::from_str(&pool.applied_migrations_json_sync(Some("custom_mig_hist"))).unwrap();
    assert_eq!(hist.as_array().unwrap().len(), 2);
    assert_eq!(hist[0]["version"], "V2");
    assert_eq!(hist[1]["version"], "V10");

    // Add a broken migration V11 with 2 statements (first valid, second invalid) -> full rollback!
    std::fs::write(
        mig_dir.join("V11__broken.sql"),
        "INSERT INTO seq_log (step) VALUES ('should_rollback');\n\
         THIS IS INVALID SQL SYNTAX;",
    )
    .unwrap();
    assert_eq!(
        pool.run_migrations_sync(&mig_dir.to_string_lossy(), Some("custom_mig_hist")),
        -1
    );
    assert!(pool.last_error().contains("V11"));
    // Verify statement 1 was rolled back and V11 was NOT recorded
    assert_eq!(
        pool.query_scalar_int_sync("SELECT COUNT(*) FROM seq_log", None, -1),
        2
    );
    let hist2: serde_json::Value =
        serde_json::from_str(&pool.applied_migrations_json_sync(Some("custom_mig_hist"))).unwrap();
    assert_eq!(hist2.as_array().unwrap().len(), 2);
    let _ = std::fs::remove_dir_all(&mig_dir);

    // 2. QueryBuilder edge cases: JSON array condition, 0 range bound, single-sided range, page 3 offset
    let qb = query_builder::SqlQueryBuilderInner::new();
    qb.set_table("public.events");
    qb.set_select("id, COUNT(*) AS total");
    qb.add_where(
        "kind IN (?, ?)",
        runtime::DynamicArgValue::Json(r#"["click","view"]"#.to_string()),
    );
    qb.add_where("deleted_at IS NULL", runtime::DynamicArgValue::Null);
    qb.add_where_range(
        "score",
        runtime::DynamicArgValue::Int(0),
        runtime::DynamicArgValue::Text(String::new()),
    );
    qb.add_where_range(
        "created_at",
        runtime::DynamicArgValue::Null,
        runtime::DynamicArgValue::Text("2026-12-31".to_string()),
    );
    qb.set_paginate(3, 25);

    let pg = qb.build_sql(Some("postgres"));
    assert_eq!(
        pg,
        "SELECT \"id\", COUNT(*) AS \"total\" FROM \"public\".\"events\" \
         WHERE (kind IN ($1, $2)) AND (deleted_at IS NULL) AND (\"score\" >= $3) AND (\"created_at\" <= $4) \
         LIMIT 25 OFFSET 50"
    );
    assert_eq!(qb.params_json(), r#"["click","view",0,"2026-12-31"]"#);
}
