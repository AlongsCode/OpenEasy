//! 统一数据库支持库（esql）入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libesql_static.a` 同源编译）。
//!
//! - 跨平台支持 SQLite / MySQL / PostgreSQL 统一连接池（基于 SQLx 0.8 + Tokio + Rustls Ring）
//! - 参数化防 SQL 注入执行与查询，自动适配 `?` / `$1,$2` 占位符
//! - 深度集成 `@异步` / `@可错误` 协程运行时
//! - 通过 `ArgState::RECEIVE_STRUCT_DESC` 实现零样板结构体与结构体数组 ORM 映射
//! - 通过 `AttrSchema v2` `hook_cmd_slot` 在启动期免注册收集 `@数据表`，驱动 `自动迁移()`

pub mod attr_schema;
pub mod commands;
pub mod constants;
pub mod dialect;
pub mod orm;
pub mod pool;
pub mod runtime;
pub mod types;
pub mod value;

fn esql_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        runtime::mark_shutdown();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

edk::edk_scaffold_library! {
    notify_name: "esql_ProcessNotifyLib",
    guid: "c9a3f7624e1b4d85a7291f0b63e8c403",
    name: "统一数据库支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台统一异步关系型数据库支持库（SQLite / MySQL / PostgreSQL）：自动按连接串识别驱动与连接池，提供参数化防注入 SQL 执行与 JSON 查询、@异步/@可错误 协程接口、ACID 事务（析构自动回滚）、零样板结构体/结构体数组 ORM 映射，以及基于 @数据表/@列名/@主键/@自增/@非空/@唯一/@忽略列 的自动建表迁移。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw()),
    author: "OpenEasyCore",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: ["ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "crypt32.lib"],
    categories: (1, "0000统一数据库\0"),
    commands: commands::COMMANDS,
    constants: constants::CONSTANTS,
    data_types: types::TYPES,
    on_notify: esql_on_notify,
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::{offset_of, size_of};
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::atomic::{AtomicI64, Ordering};
    use std::sync::{Condvar, Mutex, OnceLock};

    use edk::abi::*;

    static HOST_TEST_LOCK: Mutex<()> = Mutex::new(());
    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    struct MockTask {
        done: bool,
        bool_val: Option<bool>,
        i64_val: Option<i64>,
        text_val: Option<String>,
        error: Option<(i32, String)>,
    }

    static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
    static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
    static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(1);

    unsafe extern "C" fn mock_create_task() -> i64 {
        let tid = MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed);
        MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap()
            .insert(
                tid,
                MockTask {
                    done: false,
                    bool_val: None,
                    i64_val: None,
                    text_val: None,
                    error: None,
                },
            );
        tid
    }

    unsafe extern "C" fn mock_retain_task(_tid: i64) {}
    unsafe extern "C" fn mock_release_task(tid: i64) {
        let _ = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap()
            .remove(&tid);
    }
    unsafe extern "C" fn mock_cancel_task(_tid: i64) {}
    unsafe extern "C" fn mock_is_done(tid: i64) -> Bool {
        let map = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap();
        if map.get(&tid).map(|t| t.done).unwrap_or(false) {
            1
        } else {
            0
        }
    }

    fn finish_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
        {
            let mut map = MOCK_TASKS
                .get_or_init(|| Mutex::new(HashMap::new()))
                .lock()
                .unwrap();
            if let Some(t) = map.get_mut(&tid) {
                t.done = true;
                f(t);
            }
        }
        MOCK_TASK_COND.get_or_init(Condvar::new).notify_all();
    }

    unsafe extern "C" fn mock_complete_mdata(tid: i64, val: *const MDataInf) {
        if val.is_null() {
            finish_task(tid, |_| {});
            return;
        }
        let m = ptr::read_unaligned(val);
        finish_task(tid, |t| {
            if m.dt_data_type == SDT_BOOL {
                t.bool_val = Some(m.value.bool_val != 0);
            } else if m.dt_data_type == SDT_INT64 {
                t.i64_val = Some(m.value.int64_val);
            }
        });
    }

    unsafe extern "C" fn mock_complete_text(tid: i64, utf8: *const u8, len: usize) {
        let s = if utf8.is_null() || len == 0 {
            String::new()
        } else {
            String::from_utf8_lossy(core::slice::from_raw_parts(utf8, len)).into_owned()
        };
        finish_task(tid, |t| t.text_val = Some(s));
    }

    unsafe extern "C" fn mock_complete_bin(_tid: i64, _d: *const u8, _l: usize) {}

    unsafe extern "C" fn mock_complete_i64(tid: i64, v: i64) {
        finish_task(tid, |t| t.i64_val = Some(v));
    }

    unsafe extern "C" fn mock_try_poll_coro(
        _tid: i64,
        _r: PfnCoroResume,
        _h: *mut c_void,
        _o: *mut MDataInf,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_take_result(_tid: i64, _out: *mut MDataInf) -> Bool {
        0
    }
    unsafe extern "C" fn mock_block_on(_tid: i64, _o: *mut MDataInf) -> Bool {
        0
    }
    unsafe extern "C" fn mock_on_complete(
        _tid: i64,
        _cb: PfnTaskCompleteCb,
        _u: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_spawn_coro(_r: PfnCoroResume, _h: *mut c_void) {}
    unsafe extern "C" fn mock_spawn_blocking(_r: PfnBlockingThunk, _e: *mut c_void) -> i64 {
        0
    }
    unsafe extern "C" fn mock_sleep_ms(_ms: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_join_all(_ids: *const i64, _n: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_complete_error(
        tid: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        _src_ptr: *const u8,
        _src_len: usize,
    ) {
        let msg = if msg_ptr.is_null() || msg_len == 0 {
            String::new()
        } else {
            String::from_utf8_lossy(core::slice::from_raw_parts(msg_ptr, msg_len)).into_owned()
        };
        finish_task(tid, |t| t.error = Some((code, msg)));
    }
    unsafe extern "C" fn mock_complete_error_trace(
        tid: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        src_ptr: *const u8,
        src_len: usize,
        _trace_ptr: *const u8,
        _trace_len: usize,
    ) {
        mock_complete_error(tid, code, msg_ptr, msg_len, src_ptr, src_len);
    }
    unsafe extern "C" fn mock_take_error(_tid: i64, _out_err: *mut ErrorInfoData) -> Bool {
        0
    }
    unsafe extern "C" fn mock_join_all_timeout(_ids: *const i64, _c: i32, _t: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_spawn_blocking_fallible(
        _f: PfnBlockingFallibleThunk,
        _e: *mut c_void,
    ) -> i64 {
        0
    }

    static MOCK_ASYNC_VTABLE: AsyncVTable = AsyncVTable {
        abi_version: ASYNC_ABI_VERSION,
        struct_size: size_of::<AsyncVTable>() as u32,
        create_task: mock_create_task,
        retain_task: mock_retain_task,
        release_task: mock_release_task,
        cancel_task: mock_cancel_task,
        is_done: mock_is_done,
        complete_mdata: mock_complete_mdata,
        complete_text_utf8: mock_complete_text,
        complete_bin: mock_complete_bin,
        complete_i64: mock_complete_i64,
        try_poll_coro: mock_try_poll_coro,
        take_result: mock_take_result,
        block_on: mock_block_on,
        on_complete: mock_on_complete,
        spawn_coro: mock_spawn_coro,
        spawn_blocking: mock_spawn_blocking,
        sleep_ms: mock_sleep_ms,
        join_all: mock_join_all,
        complete_error: mock_complete_error,
        take_error: mock_take_error,
        join_all_timeout: mock_join_all_timeout,
        spawn_blocking_fallible: mock_spawn_blocking_fallible,
        complete_error_trace: mock_complete_error_trace,
    };

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        if msg == NotifySys::NAS_GET_ASYNC_VTABLE {
            return notify_ptr(&MOCK_ASYNC_VTABLE);
        }
        let heap = MOCK_HEAP.get_or_init(|| Mutex::new(HashMap::new()));
        if msg == NotifySys::NRS_MALLOC {
            let sz = p1.max(1);
            let layout = Layout::from_size_align(sz, 8).unwrap();
            let ptr = alloc_zeroed(layout);
            if !ptr.is_null() {
                heap.lock().unwrap().insert(ptr as usize, layout);
            }
            return ptr as NotifyRet;
        }
        if msg == NotifySys::NRS_MFREE {
            if let Some(layout) = heap.lock().unwrap().remove(&p1) {
                dealloc(p1 as *mut u8, layout);
            }
            return 1;
        }
        0
    }

    fn wait_task(tid: i64) -> MockTask {
        let map = MOCK_TASKS.get().expect("mock tasks initialized");
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = map.lock().unwrap();
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            g = cond.wait(g).unwrap();
        }
        g.remove(&tid).expect("task exists")
    }

    fn mk_text_arg(s: &std::ffi::CString) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = s.as_ptr() as *mut c_char;
        m
    }

    fn mk_i32_arg(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn mk_ptr_arg(ptr: usize) -> MDataInf {
        let mut m = MDataInf::zeroed();
        #[cfg(target_pointer_width = "64")]
        {
            m.dt_data_type = SDT_UINT64;
            m.value.uint64_val = ptr as u64;
        }
        #[cfg(target_pointer_width = "32")]
        {
            m.dt_data_type = SDT_UINT32;
            m.value.uint_val = ptr as u32;
        }
        m
    }

    fn take_ret_text(ret: &MDataInf) -> String {
        let p = unsafe { ret.value.text_ptr };
        if p.is_null() {
            return String::new();
        }
        let s = unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() };
        edk::host::free(p as *mut c_void);
        s
    }

    // ------------------------------------------------------------------------
    // 1. Metadata, AttrSchema v2 & commands.tsv Parity
    // ------------------------------------------------------------------------

    #[test]
    fn verify_metadata_attr_schema_and_commands_tsv() {
        let info = unsafe { &*edk_lib_info() };
        let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
        let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
        assert_eq!(guid, "c9a3f7624e1b4d85a7291f0b63e8c403");
        assert_eq!(name, "统一数据库支持库");
        assert_eq!((info.major_version, info.minor_version, info.build_number), (1, 0, 0));
        assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
        assert_eq!(
            (info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver),
            (1, 0)
        );
        assert_eq!(info.data_type_count, 2);
        assert_eq!(info.cmd_count, 35);
        assert_eq!(info.cmd_count, commands::COMMANDS.len() as i32);

        // Verify AttrSchema v2 table via NAS_GET_ATTR_SCHEMA
        let ret_ptr = esql_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
        assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
        let schema = unsafe { &*(ret_ptr as *const AttrSchemaTable) };
        assert_eq!(schema.abi_version, ATTR_SCHEMA_ABI_VERSION);
        assert_eq!(schema.struct_size, size_of::<AttrSchemaTable>() as u32);
        assert_eq!(schema.item_size, size_of::<AttrSchemaItem>() as u32);
        assert_eq!(schema.count, 7);

        let items = unsafe { core::slice::from_raw_parts(schema.items, schema.count as usize) };
        assert_eq!(items[0].hook_cmd_slot, attr_schema::ENTITY_REGISTER_SLOT);
        assert_eq!(items[0].hook_cmd_slot, 34);
        assert_eq!(
            items[0].hook_flags,
            attr_hook_flags::STARTUP_REGISTER | attr_hook_flags::COLLECT_STRUCT
        );
        assert_eq!(items[0].target_mask, attr_target_mask::DATA_TYPE);
        for item in &items[1..] {
            assert_eq!(item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
            assert_eq!(item.target_mask, attr_target_mask::MEMBER);
        }

        // Verify slot 34 symbol matches `_数据库实体注册`
        let reg_cmd = &commands::COMMANDS[attr_schema::ENTITY_REGISTER_SLOT as usize];
        let reg_sym = unsafe { CStr::from_ptr(reg_cmd.symbol).to_str().unwrap() };
        let reg_name = unsafe { CStr::from_ptr(reg_cmd.info.name).to_str().unwrap() };
        assert_eq!(reg_sym, "esql_fnEntityRegister");
        assert_eq!(reg_name, "_数据库实体注册");
        assert!(reg_cmd.info.state.contains(CommandState::HIDDEN));

        // Verify both data types have SDT_INT_PTR hidden field and ctor/dtor/copy
        for dt in &types::TYPES {
            assert_eq!(dt.element_count, 1);
            let elem = unsafe { &*dt.element_begin };
            assert_eq!(elem.data_type, SDT_INT_PTR);
            let slots = unsafe { core::slice::from_raw_parts(dt.cmds_index, dt.cmd_count as usize) };
            assert!(slots.len() >= 3);
            assert!(commands::COMMANDS[slots[0] as usize]
                .info
                .state
                .contains(CommandState::OBJECT_CONSTRUCT));
            assert!(commands::COMMANDS[slots[1] as usize]
                .info
                .state
                .contains(CommandState::OBJECT_FREE));
            assert!(commands::COMMANDS[slots[2] as usize]
                .info
                .state
                .contains(CommandState::OBJECT_COPY));
        }

        // Verify commands.tsv matches COMMANDS 1-to-1
        let tsv_path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
        let tsv = std::fs::read_to_string(&tsv_path).expect("read commands.tsv");
        let rows: Vec<Vec<&str>> = tsv
            .lines()
            .skip(1)
            .filter(|l| !l.trim().is_empty())
            .map(|l| l.split('\t').collect())
            .collect();
        assert_eq!(rows.len(), commands::COMMANDS.len());
        for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
            let sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
            let cname = unsafe { CStr::from_ptr(cmd.info.name).to_str().unwrap() };
            assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
            assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
            assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
        }
    }

    // ------------------------------------------------------------------------
    // 2. DSN Dialect Parsing & Invalid DSN Graceful Errors
    // ------------------------------------------------------------------------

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

    // ------------------------------------------------------------------------
    // 3. Placeholder Rewriter (? <-> $1,$2 Skipping String Literals & Comments)
    // ------------------------------------------------------------------------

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
        let (sq_sql, sq_params) =
            rewrite_placeholders(pg_native, Dialect::Sqlite, &params).unwrap();
        assert_eq!(sq_sql, "SELECT * FROM users WHERE age = ? AND name = ? AND note != '$1'");
        assert_eq!(
            sq_params,
            vec![SqlValue::Int(18), SqlValue::Text("Alice".into())]
        );

        // MySQL backslash-escaped quote inside single-quoted string
        let mysql_sql = r"SELECT 'a\'?' AS s WHERE x = ?";
        let (my_sql, _) = rewrite_placeholders(
            mysql_sql,
            Dialect::MySql,
            &[SqlValue::Int(7)],
        )
        .unwrap();
        assert_eq!(my_sql, mysql_sql);
    }

    // ------------------------------------------------------------------------
    // 4. Parameterized SQL Injection Protection & File-backed SQLite
    // ------------------------------------------------------------------------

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

    // ------------------------------------------------------------------------
    // 5. Async Coroutine Commands (@异步 + @可错误) via Raw EDK ABI
    // ------------------------------------------------------------------------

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

    // ------------------------------------------------------------------------
    // 6. Full ORM Closure: _数据库实体注册 + 自动迁移 + 插入/查询/更新/数组映射
    // ------------------------------------------------------------------------

    #[repr(C, packed)]
    struct TestUserRecord {
        id: i64,
        name: *mut c_char,
        age: i32,
        score: f64,
        active: Bool,
        avatar: *mut u8,
        cached_secret: *mut c_char,
    }

    unsafe extern "C" fn test_user_new(slot: *mut *mut c_void) {
        let p = edk::host::alloc(size_of::<TestUserRecord>()) as *mut TestUserRecord;
        ptr::write_bytes(p as *mut u8, 0, size_of::<TestUserRecord>());
        ptr::write_unaligned(slot, p as *mut c_void);
    }

    unsafe extern "C" fn test_user_release(slot: *mut *mut c_void) {
        let p = ptr::read_unaligned(slot) as *mut TestUserRecord;
        if !p.is_null() {
            let name = ptr::read_unaligned(ptr::addr_of!((*p).name));
            if !name.is_null() {
                edk::host::free(name as *mut c_void);
            }
            let avatar = ptr::read_unaligned(ptr::addr_of!((*p).avatar));
            if !avatar.is_null() {
                edk::host::free(avatar as *mut c_void);
            }
            let secret = ptr::read_unaligned(ptr::addr_of!((*p).cached_secret));
            if !secret.is_null() {
                edk::host::free(secret as *mut c_void);
            }
            edk::host::free(p as *mut c_void);
            ptr::write_unaligned(slot, ptr::null_mut());
        }
    }

    #[test]
    fn orm_entity_register_auto_migrate_and_full_struct_crud_via_edk_abi() {
        let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        edk::host::set_notify_sys(Some(mock_notify_sys));
        orm::clear_entity_registry_for_test();

        let heap_before = MOCK_HEAP
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap()
            .len();

        // Build ReflectStructDesc v2 with @数据表, @列名, @主键, @自增, @非空, @唯一, @忽略列
        let struct_attrs = [ReflectAttrKv {
            name_utf8: c"数据表".as_ptr(),
            value_utf8: c"\"users_orm\"".as_ptr(),
        }];
        let id_attrs = [
            ReflectAttrKv { name_utf8: c"列名".as_ptr(), value_utf8: c"\"user_id\"".as_ptr() },
            ReflectAttrKv { name_utf8: c"主键".as_ptr(), value_utf8: c"真".as_ptr() },
            ReflectAttrKv { name_utf8: c"自增".as_ptr(), value_utf8: c"真".as_ptr() },
        ];
        let name_attrs = [
            ReflectAttrKv { name_utf8: c"列名".as_ptr(), value_utf8: c"\"full_name\"".as_ptr() },
            ReflectAttrKv { name_utf8: c"非空".as_ptr(), value_utf8: c"真".as_ptr() },
            ReflectAttrKv { name_utf8: c"唯一".as_ptr(), value_utf8: c"真".as_ptr() },
        ];
        let age_attrs = [
            ReflectAttrKv { name_utf8: c"列名".as_ptr(), value_utf8: c"\"age\"".as_ptr() },
            ReflectAttrKv { name_utf8: c"非空".as_ptr(), value_utf8: c"真".as_ptr() },
        ];
        let score_attrs = [ReflectAttrKv {
            name_utf8: c"列名".as_ptr(),
            value_utf8: c"\"score\"".as_ptr(),
        }];
        let active_attrs = [ReflectAttrKv {
            name_utf8: c"列名".as_ptr(),
            value_utf8: c"\"is_active\"".as_ptr(),
        }];
        let avatar_attrs = [ReflectAttrKv {
            name_utf8: c"列名".as_ptr(),
            value_utf8: c"\"avatar_blob\"".as_ptr(),
        }];
        let ignore_attrs = [ReflectAttrKv {
            name_utf8: c"忽略列".as_ptr(),
            value_utf8: c"真".as_ptr(),
        }];

        let fields = [
            ReflectFieldDesc {
                name_utf8: c"编号".as_ptr(),
                json_name_utf8: c"user_id".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, id) as u32,
                elem_size: 8,
                flags: 0,
                type_kind: reflect_type::INT64,
                array_dims: 0,
                reserved: 0,
                attrs: id_attrs.as_ptr(),
                attr_count: id_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"姓名".as_ptr(),
                json_name_utf8: c"full_name".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, name) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: name_attrs.as_ptr(),
                attr_count: name_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"年龄".as_ptr(),
                json_name_utf8: c"age".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, age) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::INT,
                array_dims: 0,
                reserved: 0,
                attrs: age_attrs.as_ptr(),
                attr_count: age_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"分数".as_ptr(),
                json_name_utf8: c"score".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, score) as u32,
                elem_size: 8,
                flags: 0,
                type_kind: reflect_type::DOUBLE,
                array_dims: 0,
                reserved: 0,
                attrs: score_attrs.as_ptr(),
                attr_count: score_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"启用".as_ptr(),
                json_name_utf8: c"is_active".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, active) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::BOOL,
                array_dims: 0,
                reserved: 0,
                attrs: active_attrs.as_ptr(),
                attr_count: active_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"头像".as_ptr(),
                json_name_utf8: c"avatar_blob".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, avatar) as u32,
                elem_size: size_of::<*mut u8>() as u32,
                flags: 0,
                type_kind: reflect_type::BIN,
                array_dims: 0,
                reserved: 0,
                attrs: avatar_attrs.as_ptr(),
                attr_count: avatar_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"临时缓存".as_ptr(),
                json_name_utf8: c"cached_secret".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUserRecord, cached_secret) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ignore_attrs.as_ptr(),
                attr_count: ignore_attrs.len() as u32,
                reserved2: 0,
            },
        ];

        let desc = ReflectStructDesc {
            name_utf8: c"用户实体".as_ptr(),
            fields: fields.as_ptr(),
            new_fn: Some(test_user_new),
            release_fn: Some(test_user_release),
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0088,
            byte_size: size_of::<TestUserRecord>() as u32,
            field_count: fields.len() as u32,
            flags: 0,
            attrs: struct_attrs.as_ptr(),
            attr_count: struct_attrs.len() as u32,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };

        // 1. Register via startup hook slot 34 (`_数据库实体注册`)
        let reg = AttrHookRegistration {
            attr_name_utf8: c"数据表".as_ptr(),
            attr_value_utf8: c"\"users_orm\"".as_ptr(),
            owner_name_utf8: c"".as_ptr(),
            target_name_utf8: c"用户实体".as_ptr(),
            owner_attrs: ptr::null(),
            target_attrs: struct_attrs.as_ptr(),
            params: ptr::null(),
            target_struct: &desc,
            invoke_thunk: None,
            reserved_ptr: ptr::null(),
            abi_version: ATTR_HOOK_ABI_VERSION,
            struct_size: size_of::<AttrHookRegistration>() as u32,
            target_kind: attr_hook_target_kind::DATA_TYPE,
            reg_flags: 0,
            target_id: 0x4100_0088,
            owner_attr_count: 0,
            target_attr_count: struct_attrs.len() as u32,
            param_count: 0,
            return_type: 0,
            reserved_u32: 0,
        };

        let mut ret = MDataInf::zeroed();
        let mut reg_arg = mk_ptr_arg((&reg as *const AttrHookRegistration) as usize);
        unsafe {
            (commands::COMMANDS[attr_schema::ENTITY_REGISTER_SLOT as usize].func)(
                &mut ret,
                1,
                &mut reg_arg,
            );
        }

        // Verify MySQL / PostgreSQL DDL dialect generation from registered entity
        let registered = orm::registered_entities();
        assert_eq!(registered.len(), 1);
        let mysql_ddl = orm::build_create_table_ddl(&registered[0], dialect::Dialect::MySql).unwrap();
        assert!(mysql_ddl.contains("CREATE TABLE IF NOT EXISTS `users_orm`"));
        assert!(mysql_ddl.contains("`user_id` BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY"));
        assert!(mysql_ddl.contains("`full_name` VARCHAR(255) NOT NULL UNIQUE"));
        assert!(mysql_ddl.contains("`avatar_blob` LONGBLOB"));
        assert!(!mysql_ddl.contains("临时缓存"));

        let pg_ddl = orm::build_create_table_ddl(&registered[0], dialect::Dialect::Postgres).unwrap();
        assert!(pg_ddl.contains("CREATE TABLE IF NOT EXISTS \"users_orm\""));
        assert!(pg_ddl.contains("\"user_id\" BIGSERIAL PRIMARY KEY"));
        assert!(pg_ddl.contains("\"avatar_blob\" BYTEA"));
        assert!(!pg_ddl.contains("临时缓存"));

        // 2. Construct pool & connect to sqlite::memory:
        let mut pool_slot: *mut c_void = ptr::null_mut();
        let mut pool_box: *mut c_void = (&mut pool_slot as *mut *mut c_void) as *mut c_void;
        let mut pool_self = MDataInf::zeroed();
        pool_self.dt_data_type = DT_IS_VAR | local_type(0);
        pool_self.value.pp_compound_data = &mut pool_box as *mut *mut c_void;

        unsafe {
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut pool_self);
            let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
            let mut conn_args = [pool_self, mk_text_arg(&dsn)];
            (commands::COMMANDS[3].func)(&mut ret, conn_args.len() as i32, conn_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // 3. 自动迁移 (slot 23)
            (commands::COMMANDS[23].func)(&mut ret, 1, &mut pool_self);
            assert_eq!({ ret.value.int_val }, 1);

            // 4. 插入结构 (slot 21) x 2 rows (autoinc id=0 skipped & backfilled!)
            let avatar1 = [0x00u8, 0xFF, 0x10, 0x2A, 0x7F];
            let mut u1_slot: *mut c_void = ptr::null_mut();
            test_user_new(&mut u1_slot);
            let u1 = u1_slot as *mut TestUserRecord;
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).id), 0);
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).name), edk::host::clone_text("张三"));
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).age), 28);
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).score), 98.75);
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).active), 1);
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).avatar), edk::host::clone_bin(&avatar1));
            ptr::write_unaligned(
                ptr::addr_of_mut!((*u1).cached_secret),
                edk::host::clone_text("do-not-store"),
            );

            let sarg_u1 = ReflectStructArg {
                desc: &desc,
                data: u1_slot,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0088,
                flags: 0,
            };
            let mut ins_args = [pool_self, mk_ptr_arg((&sarg_u1 as *const ReflectStructArg) as usize)];
            (commands::COMMANDS[21].func)(&mut ret, ins_args.len() as i32, ins_args.as_mut_ptr());
            let new_id1 = { ret.value.int64_val };
            assert_eq!(new_id1, 1);
            // Verify @自增 backfilled into struct in-place!
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*u1).id)), 1);

            // UNIQUE constraint check: inserting duplicate full_name must fail!
            let mut u_dup_slot: *mut c_void = ptr::null_mut();
            test_user_new(&mut u_dup_slot);
            let u_dup = u_dup_slot as *mut TestUserRecord;
            ptr::write_unaligned(ptr::addr_of_mut!((*u_dup).name), edk::host::clone_text("张三"));
            ptr::write_unaligned(ptr::addr_of_mut!((*u_dup).age), 20);
            let sarg_dup = ReflectStructArg {
                desc: &desc,
                data: u_dup_slot,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0088,
                flags: 0,
            };
            let mut dup_args = [pool_self, mk_ptr_arg((&sarg_dup as *const ReflectStructArg) as usize)];
            (commands::COMMANDS[21].func)(&mut ret, dup_args.len() as i32, dup_args.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, -1);
            test_user_release(&mut u_dup_slot);

            // Insert 2nd row
            let avatar2 = [0xDEu8, 0xAD, 0xBE, 0xEF];
            let mut u2_slot: *mut c_void = ptr::null_mut();
            test_user_new(&mut u2_slot);
            let u2 = u2_slot as *mut TestUserRecord;
            ptr::write_unaligned(ptr::addr_of_mut!((*u2).name), edk::host::clone_text("Alice"));
            ptr::write_unaligned(ptr::addr_of_mut!((*u2).age), 31);
            ptr::write_unaligned(ptr::addr_of_mut!((*u2).score), 85.5);
            ptr::write_unaligned(ptr::addr_of_mut!((*u2).active), 0);
            ptr::write_unaligned(ptr::addr_of_mut!((*u2).avatar), edk::host::clone_bin(&avatar2));
            let sarg_u2 = ReflectStructArg {
                desc: &desc,
                data: u2_slot,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0088,
                flags: 0,
            };
            let mut ins_args2 = [pool_self, mk_ptr_arg((&sarg_u2 as *const ReflectStructArg) as usize)];
            (commands::COMMANDS[21].func)(&mut ret, ins_args2.len() as i32, ins_args2.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 2);
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*u2).id)), 2);

            // 5. 查询到结构 (slot 19)
            let mut out_u_slot: *mut c_void = ptr::null_mut();
            let sarg_out = ReflectStructArg {
                desc: &desc,
                data: (&mut out_u_slot as *mut *mut c_void) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0088,
                flags: reflect_struct_arg_flag::BY_REF,
            };
            let q1 = std::ffi::CString::new("SELECT * FROM users_orm WHERE user_id = ?").unwrap();
            let qp1 = std::ffi::CString::new("[1]").unwrap();
            let mut q1_args = [
                pool_self,
                mk_text_arg(&q1),
                mk_text_arg(&qp1),
                mk_ptr_arg((&sarg_out as *const ReflectStructArg) as usize),
            ];
            (commands::COMMANDS[19].func)(&mut ret, q1_args.len() as i32, q1_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);
            assert!(!out_u_slot.is_null());
            let got1 = out_u_slot as *const TestUserRecord;
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*got1).id)), 1);
            assert_eq!(
                CStr::from_ptr(ptr::read_unaligned(ptr::addr_of!((*got1).name)) as *const c_char)
                    .to_str()
                    .unwrap(),
                "张三"
            );
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*got1).age)), 28);
            assert!((ptr::read_unaligned(ptr::addr_of!((*got1).score)) - 98.75).abs() < 1e-9);
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*got1).active)), 1);
            assert_eq!(
                edk::marshal::bin_to_slice(
                    ptr::read_unaligned(ptr::addr_of!((*got1).avatar)) as *const u8
                ),
                &avatar1
            );
            assert!(ptr::read_unaligned(ptr::addr_of!((*got1).cached_secret)).is_null());
            test_user_release(&mut out_u_slot);

            // 6. 更新结构 (slot 22): update u1 only, verify u2 untouched!
            let old_name = ptr::read_unaligned(ptr::addr_of!((*u1).name));
            edk::host::free(old_name as *mut c_void);
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).name), edk::host::clone_text("张三-更新"));
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).score), 99.5);
            ptr::write_unaligned(ptr::addr_of_mut!((*u1).active), 0);
            let mut upd_args = [pool_self, mk_ptr_arg((&sarg_u1 as *const ReflectStructArg) as usize)];
            (commands::COMMANDS[22].func)(&mut ret, upd_args.len() as i32, upd_args.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            // 7. 查询到结构数组 (slot 20)
            let mut arr_slot: *mut c_void = ptr::null_mut();
            let sarg_arr = ReflectStructArg {
                desc: &desc,
                data: (&mut arr_slot as *mut *mut c_void) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0088,
                flags: reflect_struct_arg_flag::BY_REF | reflect_struct_arg_flag::IS_ARRAY,
            };
            let qall = std::ffi::CString::new("SELECT * FROM users_orm ORDER BY user_id ASC").unwrap();
            let qempty = std::ffi::CString::new("").unwrap();
            let mut qall_args = [
                pool_self,
                mk_text_arg(&qall),
                mk_text_arg(&qempty),
                mk_ptr_arg((&sarg_arr as *const ReflectStructArg) as usize),
            ];
            (commands::COMMANDS[20].func)(&mut ret, qall_args.len() as i32, qall_args.as_mut_ptr());
            assert_eq!({ ret.value.int_val }, 2);
            assert!(!arr_slot.is_null());

            // Verify 1D array layout [dims=1, count=2, ptr0, ptr1]
            let raw_arr = arr_slot as *const u8;
            assert_eq!(ptr::read_unaligned(raw_arr as *const i32), 1);
            assert_eq!(ptr::read_unaligned(raw_arr.add(4) as *const i32), 2);
            let elem_ptrs = raw_arr.add(8) as *const *const TestUserRecord;
            let r0 = ptr::read_unaligned(elem_ptrs.add(0));
            let r1 = ptr::read_unaligned(elem_ptrs.add(1));
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*r0).id)), 1);
            assert_eq!(
                CStr::from_ptr(ptr::read_unaligned(ptr::addr_of!((*r0).name)) as *const c_char)
                    .to_str()
                    .unwrap(),
                "张三-更新"
            );
            assert!((ptr::read_unaligned(ptr::addr_of!((*r0).score)) - 99.5).abs() < 1e-9);
            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*r0).active)), 0);

            assert_eq!(ptr::read_unaligned(ptr::addr_of!((*r1).id)), 2);
            assert_eq!(
                CStr::from_ptr(ptr::read_unaligned(ptr::addr_of!((*r1).name)) as *const c_char)
                    .to_str()
                    .unwrap(),
                "Alice"
            );
            assert_eq!(
                edk::marshal::bin_to_slice(
                    ptr::read_unaligned(ptr::addr_of!((*r1).avatar)) as *const u8
                ),
                &avatar2
            );

            // Re-run 查询到结构数组 into the SAME arr_slot (verifies old array cleanly freed!)
            (commands::COMMANDS[20].func)(&mut ret, qall_args.len() as i32, qall_args.as_mut_ptr());
            assert_eq!({ ret.value.int_val }, 2);

            // 8. 建表结构 (slot 24) with custom table name override
            let custom_tbl = std::ffi::CString::new("users_backup").unwrap();
            let mut ct_args = [
                pool_self,
                mk_ptr_arg((&sarg_u1 as *const ReflectStructArg) as usize),
                mk_text_arg(&custom_tbl),
            ];
            (commands::COMMANDS[24].func)(&mut ret, ct_args.len() as i32, ct_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // 9. 更新结构 without @主键 must be rejected to prevent full-table update!
            let no_pk_fields = [ReflectFieldDesc {
                name_utf8: c"标题".as_ptr(),
                json_name_utf8: c"title".as_ptr(),
                sub_desc: ptr::null(),
                offset: 0,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            }];
            let no_pk_desc = ReflectStructDesc {
                name_utf8: c"无主键表".as_ptr(),
                fields: no_pk_fields.as_ptr(),
                new_fn: None,
                release_fn: None,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructDesc>() as u32,
                type_id: 0x4100_0099,
                byte_size: size_of::<*mut c_char>() as u32,
                field_count: 1,
                flags: 0,
                attrs: ptr::null(),
                attr_count: 0,
                field_size: size_of::<ReflectFieldDesc>() as u32,
            };
            let mut dummy_txt: *mut c_char = ptr::null_mut();
            let sarg_nopk = ReflectStructArg {
                desc: &no_pk_desc,
                data: (&mut dummy_txt as *mut *mut c_char) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0099,
                flags: 0,
            };
            let mut nopk_args = [pool_self, mk_ptr_arg((&sarg_nopk as *const ReflectStructArg) as usize)];
            (commands::COMMANDS[22].func)(&mut ret, nopk_args.len() as i32, nopk_args.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, -1);
            (commands::COMMANDS[9].func)(&mut ret, 1, &mut pool_self);
            let err_txt = take_ret_text(&ret);
            assert!(err_txt.contains("@主键"), "unexpected err: {err_txt}");

            // Clean up all host allocations and verify ZERO leaks!
            let raw_arr2 = arr_slot as *mut u8;
            let cnt2 = ptr::read_unaligned(raw_arr2.add(4) as *const i32) as usize;
            let base2 = raw_arr2.add(8) as *mut *mut c_void;
            for i in 0..cnt2 {
                test_user_release(base2.add(i));
            }
            edk::host::free(arr_slot);
            test_user_release(&mut u1_slot);
            test_user_release(&mut u2_slot);

            (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
            assert!(pool_slot.is_null());
        }

        let heap_after = MOCK_HEAP
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap()
            .len();
        assert_eq!(heap_after, heap_before, "detected host heap memory leak in ORM!");
        orm::clear_entity_registry_for_test();
    }

    // ------------------------------------------------------------------------
    // 7. Transactions: Commit, Explicit Rollback & Drop Auto-Rollback
    // ------------------------------------------------------------------------

    #[test]
    fn transaction_commit_rollback_and_drop_auto_rollback_via_edk_abi() {
        let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        edk::host::set_notify_sys(Some(mock_notify_sys));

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

            let ddl = std::ffi::CString::new("CREATE TABLE ledger (id INTEGER PRIMARY KEY AUTOINCREMENT, note TEXT)").unwrap();
            let mut ddl_args = [pool_self, mk_text_arg(&ddl)];
            (commands::COMMANDS[10].func)(&mut ret, ddl_args.len() as i32, ddl_args.as_mut_ptr());
            assert!({ ret.value.int64_val } >= 0);

            let ins = std::ffi::CString::new("INSERT INTO ledger (note) VALUES (?)").unwrap();
            let cnt_sql = std::ffi::CString::new("SELECT COUNT(*) FROM ledger").unwrap();

            // A. Transaction COMMIT -> persists!
            (commands::COMMANDS[25].func)(&mut ret, 1, &mut pool_self);
            assert_eq!({ ret.dt_data_type }, local_type(1));
            let tx1_box = { ret.value.compound_data };
            assert!(!tx1_box.is_null());
            let mut tx1_self = MDataInf::zeroed();
            tx1_self.dt_data_type = local_type(1);
            tx1_self.value.compound_data = tx1_box;

            let p_commit = std::ffi::CString::new(r#"["committed"]"#).unwrap();
            let mut tx_ins = [tx1_self, mk_text_arg(&ins), mk_text_arg(&p_commit)];
            (commands::COMMANDS[29].func)(&mut ret, tx_ins.len() as i32, tx_ins.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            // Query inside tx sees row before commit
            let q_tx = std::ffi::CString::new("SELECT note FROM ledger").unwrap();
            let mut tx_q = [tx1_self, mk_text_arg(&q_tx)];
            (commands::COMMANDS[30].func)(&mut ret, tx_q.len() as i32, tx_q.as_mut_ptr());
            let tx_json = take_ret_text(&ret);
            assert!(tx_json.contains("committed"));

            // Commit (slot 31) & destroy tx1
            (commands::COMMANDS[31].func)(&mut ret, 1, &mut tx1_self);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx1_self);
            edk::host::free(tx1_box);

            let mut cnt_args = [pool_self, mk_text_arg(&cnt_sql)];
            (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            // B. Transaction EXPLICIT ROLLBACK -> undone!
            (commands::COMMANDS[25].func)(&mut ret, 1, &mut pool_self);
            let tx2_box = { ret.value.compound_data };
            let mut tx2_self = MDataInf::zeroed();
            tx2_self.dt_data_type = local_type(1);
            tx2_self.value.compound_data = tx2_box;

            let p_rb = std::ffi::CString::new(r#"["rolled-back"]"#).unwrap();
            let mut tx2_ins = [tx2_self, mk_text_arg(&ins), mk_text_arg(&p_rb)];
            (commands::COMMANDS[29].func)(&mut ret, tx2_ins.len() as i32, tx2_ins.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            (commands::COMMANDS[32].func)(&mut ret, 1, &mut tx2_self);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx2_self);
            edk::host::free(tx2_box);

            (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            // C. Transaction UNCOMMITTED DROP -> automatic rollback!
            (commands::COMMANDS[25].func)(&mut ret, 1, &mut pool_self);
            let tx3_box = { ret.value.compound_data };
            let mut tx3_self = MDataInf::zeroed();
            tx3_self.dt_data_type = local_type(1);
            tx3_self.value.compound_data = tx3_box;

            let p_drop = std::ffi::CString::new(r#"["uncommitted-drop"]"#).unwrap();
            let mut tx3_ins = [tx3_self, mk_text_arg(&ins), mk_text_arg(&p_drop)];
            (commands::COMMANDS[29].func)(&mut ret, tx3_ins.len() as i32, tx3_ins.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            // Destroy without committing -> Drop rolls back deterministically!
            (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx3_self);
            edk::host::free(tx3_box);

            (commands::COMMANDS[18].func)(&mut ret, cnt_args.len() as i32, cnt_args.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1, "uncommitted tx must auto-rollback on drop");

            // Destroy pool
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut pool_self);
            assert!(pool_slot.is_null());
        }
    }

    // ------------------------------------------------------------------------
    // 8. Tokio Singleton, Rustls Idempotency & OBJECT_COPY Reference Counting
    // ------------------------------------------------------------------------

    #[test]
    fn runtime_idempotency_and_object_copy_refcounting() {
        let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        edk::host::set_notify_sys(Some(mock_notify_sys));

        let rt1 = runtime::tokio_rt();
        let rt2 = runtime::tokio_rt();
        assert!(core::ptr::eq(rt1, rt2));
        runtime::ensure_rustls_provider();
        runtime::ensure_rustls_provider();

        // Pool OBJECT_COPY shares underlying Arc; destroying one copy keeps connection alive!
        let mut p1_slot: *mut c_void = ptr::null_mut();
        let mut p1_box: *mut c_void = (&mut p1_slot as *mut *mut c_void) as *mut c_void;
        let mut p1 = MDataInf::zeroed();
        p1.dt_data_type = DT_IS_VAR | local_type(0);
        p1.value.pp_compound_data = &mut p1_box as *mut *mut c_void;

        let mut p2_slot: *mut c_void = ptr::null_mut();
        let mut p2_box: *mut c_void = (&mut p2_slot as *mut *mut c_void) as *mut c_void;
        let mut p2 = MDataInf::zeroed();
        p2.dt_data_type = DT_IS_VAR | local_type(0);
        p2.value.pp_compound_data = &mut p2_box as *mut *mut c_void;

        let mut ret = MDataInf::zeroed();
        unsafe {
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut p1);
            let dsn = std::ffi::CString::new("sqlite::memory:").unwrap();
            let mut c_args = [p1, mk_text_arg(&dsn)];
            (commands::COMMANDS[3].func)(&mut ret, c_args.len() as i32, c_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // Simulate easycl shallow memcpy before OBJECT_COPY
            p2_slot = p1_slot;
            let mut copy_args = [p2, p1];
            (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
            assert_eq!(p2_slot, p1_slot);

            // Destroy p1; p2 must remain connected and responsive!
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut p1);
            assert!(p1_slot.is_null());

            (commands::COMMANDS[8].func)(&mut ret, 1, &mut p2); // Ping
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[7].func)(&mut ret, 1, &mut p2); // GetDriver
            assert_eq!(take_ret_text(&ret), "sqlite");

            // Test Tx OBJECT_COPY too
            (commands::COMMANDS[25].func)(&mut ret, 1, &mut p2);
            let tx_box = { ret.value.compound_data };
            let mut tx1 = MDataInf::zeroed();
            tx1.dt_data_type = local_type(1);
            tx1.value.compound_data = tx_box;

            let mut tx2_slot: *mut c_void = *(tx_box as *const *mut c_void);
            let mut tx2_box: *mut c_void = (&mut tx2_slot as *mut *mut c_void) as *mut c_void;
            let mut tx2 = MDataInf::zeroed();
            tx2.dt_data_type = DT_IS_VAR | local_type(1);
            tx2.value.pp_compound_data = &mut tx2_box as *mut *mut c_void;

            let mut tx_copy_args = [tx2, tx1];
            (commands::COMMANDS[28].func)(&mut ret, 2, tx_copy_args.as_mut_ptr());
            // Drop tx1 first -> tx2 still holds active transaction and can commit!
            (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx1);
            edk::host::free(tx_box);
            (commands::COMMANDS[31].func)(&mut ret, 1, &mut tx2);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[27].func)(&mut ret, 1, &mut tx2);

            (commands::COMMANDS[1].func)(&mut ret, 1, &mut p2);
            assert!(p2_slot.is_null());
        }
    }

    // ------------------------------------------------------------------------
    // 9. Composite PK, NULL Columns & Promoted 4-Byte BYTE/SHORT/UINT16 Layout
    // ------------------------------------------------------------------------

    #[repr(C, packed)]
    struct CompositeEntity {
        tenant_id: i32,
        item_key: *mut c_char,
        level_byte: u32,  // easycl 4-byte promoted BYTE slot
        rank_short: i32,  // easycl 4-byte promoted SHORT slot
        flags_u16: u32,   // easycl 4-byte promoted UINT16 slot
        note: *mut c_char,
    }

    #[test]
    fn orm_composite_pk_null_handling_and_promoted_small_int_fields() {
        let _lock = HOST_TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        edk::host::set_notify_sys(Some(mock_notify_sys));

        let pk_attrs = [ReflectAttrKv {
            name_utf8: c"sql_pk".as_ptr(),
            value_utf8: c"true".as_ptr(),
        }];
        let struct_attrs = [ReflectAttrKv {
            name_utf8: c"sql_table".as_ptr(),
            value_utf8: c"tenant_items".as_ptr(),
        }];
        let fields = [
            ReflectFieldDesc {
                name_utf8: c"tenant_id".as_ptr(),
                json_name_utf8: c"tenant_id".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(CompositeEntity, tenant_id) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::INT,
                array_dims: 0,
                reserved: 0,
                attrs: pk_attrs.as_ptr(),
                attr_count: pk_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"item_key".as_ptr(),
                json_name_utf8: c"item_key".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(CompositeEntity, item_key) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: pk_attrs.as_ptr(),
                attr_count: pk_attrs.len() as u32,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"level_byte".as_ptr(),
                json_name_utf8: c"level_byte".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(CompositeEntity, level_byte) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::BYTE,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"rank_short".as_ptr(),
                json_name_utf8: c"rank_short".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(CompositeEntity, rank_short) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::SHORT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"flags_u16".as_ptr(),
                json_name_utf8: c"flags_u16".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(CompositeEntity, flags_u16) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::UINT16,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"note".as_ptr(),
                json_name_utf8: c"note".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(CompositeEntity, note) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
        ];
        let desc = ReflectStructDesc {
            name_utf8: c"租户项".as_ptr(),
            fields: fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_00AA,
            byte_size: size_of::<CompositeEntity>() as u32,
            field_count: fields.len() as u32,
            flags: 0,
            attrs: struct_attrs.as_ptr(),
            attr_count: struct_attrs.len() as u32,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };

        let pool = pool::SqlPoolInner::new();
        assert!(pool.connect_sync("sqlite::memory:", 1, 5000));

        let mut row1 = CompositeEntity {
            tenant_id: 10,
            item_key: edk::host::clone_text("k1"),
            level_byte: 250,
            rank_short: -320,
            flags_u16: 65000,
            note: edk::host::clone_text("initial"),
        };
        let sarg1 = ReflectStructArg {
            desc: &desc,
            data: (&mut row1 as *mut CompositeEntity) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_00AA,
            flags: 0,
        };
        let parsed1 = unsafe { edk::reflect::StructArgRef::from_ptr(&sarg1) }.unwrap();
        assert!(orm::create_table_struct(&pool, parsed1, None));
        assert!(orm::insert_struct(&pool, parsed1, None) >= 1);

        // Update via composite PK (tenant_id=10 AND item_key='k1')
        row1.level_byte = 42;
        row1.rank_short = -12;
        row1.flags_u16 = 1024;
        assert_eq!(orm::update_struct(&pool, parsed1, None), 1);

        // Explicitly set note = NULL in SQL and verify query_into_struct clears old text pointer!
        assert_eq!(
            pool.execute_sync(
                "UPDATE tenant_items SET note = NULL WHERE tenant_id = ? AND item_key = ?",
                Some(r#"[10, "k1"]"#)
            ),
            1
        );

        let mut out_row = CompositeEntity {
            tenant_id: 0,
            item_key: ptr::null_mut(),
            level_byte: 0,
            rank_short: 0,
            flags_u16: 0,
            note: edk::host::clone_text("stale-will-be-freed"),
        };
        let mut out_ptr: *mut c_void = (&mut out_row as *mut CompositeEntity) as *mut c_void;
        let sarg_out = ReflectStructArg {
            desc: &desc,
            data: (&mut out_ptr as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: 0x4100_00AA,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let parsed_out = unsafe { edk::reflect::StructArgRef::from_ptr(&sarg_out) }.unwrap();
        assert!(orm::query_into_struct(
            &pool,
            "SELECT * FROM tenant_items WHERE tenant_id = ? AND item_key = ?",
            Some(r#"[10, "k1"]"#),
            parsed_out
        ));
        assert_eq!({ out_row.tenant_id }, 10);
        assert_eq!({ out_row.level_byte }, 42);
        assert_eq!({ out_row.rank_short }, -12);
        assert_eq!({ out_row.flags_u16 }, 1024);
        assert!({ out_row.note }.is_null(), "SQL NULL should clear TEXT pointer");

        edk::host::free(row1.item_key as *mut c_void);
        edk::host::free(row1.note as *mut c_void);
        edk::host::free(out_row.item_key as *mut c_void);
    }
}
