//! Redis 支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libredis_static.a` 同源编译）。

pub mod attr_schema;
pub mod client;
pub mod commands;
pub mod conn;
#[cfg(test)]
pub mod mock_server;
pub mod pubsub;
pub mod resp;
pub mod runtime;
pub mod struct_codec;
pub mod types;
pub mod url;

fn redis_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        pubsub::shutdown_all_auto_subscribers();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "redis_ProcessNotifyLib",
    guid: "d2b8e5417a9c40f3b6182c9e50a4f302",
    name: "Redis支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台异步 Redis 支持库（v1.0）：纯 Rust RESP2/RESP3 异步协议引擎 + TLS (rediss://) + 自动重连连接池 + 单 RTT Pipeline + 分布式锁，深度集成 edk::tokio_rt、@异步/@可错误 协程、ArgState::RECEIVE_STRUCT_DESC 零样板结构体直存（@Redis前缀）以及 AttrSchema v2 hook_cmd_slot 驱动的 @订阅频道 启动期免注册自动订阅。",
    state: edk::abi::LibState(
        edk::abi::LibState::OS_WIN.raw()
            | edk::abi::LibState::OS_LINUX.raw()
            | edk::abi::LibState::OS_ANDROID.raw()
    ),
    author: "OpenEasyCore",
    zip_code: "",
    address: "",
    photo: "",
    fax: "",
    email: "",
    home_page: "",
    other: "",
    depend_libs: [
        "ws2_32.lib",
        "userenv.lib",
        "bcrypt.lib",
        "ntdll.lib",
        "synchronization.lib",
        "advapi32.lib",
        "crypt32.lib"
    ],
    categories: (1, "0000Redis客户端\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: redis_on_notify,
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::{offset_of, size_of};
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::ffi::CString;
    use std::sync::atomic::{AtomicI64, AtomicUsize, Ordering};
    use std::sync::{Condvar, Mutex, OnceLock};
    use std::time::{Duration, Instant};

    use edk::abi::*;
    use tokio::io::BufReader;

    use crate::mock_server::MockRedisServer;

    // ========================================================================
    // Mock Host Allocator + Mock AsyncVTable (thread-safe shared test harness)
    // ========================================================================

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    #[derive(Default)]
    struct MockTask {
        done: bool,
        bool_val: Option<bool>,
        text_val: Option<String>,
        i64_val: Option<i64>,
        err_code: i32,
        err_msg: Option<String>,
        released: bool,
        cbs: Vec<(PfnTaskCompleteCb, usize)>,
    }

    static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
    static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
    static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(1000);
    static RELEASED_TASK_COUNT: AtomicUsize = AtomicUsize::new(0);

    fn tasks_map() -> &'static Mutex<HashMap<i64, MockTask>> {
        MOCK_TASKS.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "C" fn mock_create_task() -> i64 {
        let tid = MOCK_NEXT_TID.fetch_add(1, Ordering::Relaxed);
        tasks_map().lock().unwrap().insert(tid, MockTask::default());
        tid
    }

    unsafe extern "C" fn mock_retain_task(_tid: i64) {}
    unsafe extern "C" fn mock_cancel_task(_tid: i64) {}

    unsafe extern "C" fn mock_release_task(tid: i64) {
        RELEASED_TASK_COUNT.fetch_add(1, Ordering::SeqCst);
        if let Some(t) = tasks_map().lock().unwrap().get_mut(&tid) {
            t.released = true;
        }
    }

    unsafe extern "C" fn mock_is_done(tid: i64) -> Bool {
        let m = tasks_map().lock().unwrap();
        if m.get(&tid).map(|t| t.done).unwrap_or(false) {
            1
        } else {
            0
        }
    }

    fn finish_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
        let cbs = {
            let mut m = tasks_map().lock().unwrap();
            if let Some(t) = m.get_mut(&tid) {
                t.done = true;
                f(t);
                core::mem::take(&mut t.cbs)
            } else {
                Vec::new()
            }
        };
        MOCK_TASK_COND.get_or_init(Condvar::new).notify_all();
        for (cb, ctx) in cbs {
            unsafe { cb(tid, ctx as *mut c_void) };
        }
    }

    unsafe extern "C" fn mock_complete_mdata(tid: i64, val: *const MDataInf) {
        if val.is_null() {
            finish_task(tid, |_| {});
            return;
        }
        let slot = ptr::read_unaligned(val);
        let dt = slot.dt_data_type;
        finish_task(tid, |t| {
            if dt == SDT_BOOL {
                t.bool_val = Some(slot.value.bool_val != 0);
            } else if dt == SDT_INT64 {
                t.i64_val = Some(slot.value.int64_val);
            }
        });
    }

    unsafe extern "C" fn mock_complete_text(tid: i64, ptr_u8: *const u8, len: usize) {
        let s = if ptr_u8.is_null() {
            String::new()
        } else {
            String::from_utf8_lossy(core::slice::from_raw_parts(ptr_u8, len)).into_owned()
        };
        finish_task(tid, |t| t.text_val = Some(s));
    }

    unsafe extern "C" fn mock_complete_bin(_tid: i64, _ptr: *const u8, _len: usize) {
        finish_task(_tid, |_| {});
    }

    unsafe extern "C" fn mock_complete_i64(tid: i64, v: i64) {
        finish_task(tid, |t| t.i64_val = Some(v));
    }

    unsafe extern "C" fn mock_complete_error(
        tid: i64,
        code: i32,
        msg_ptr: *const u8,
        msg_len: usize,
        _src_ptr: *const u8,
        _src_len: usize,
    ) {
        let msg = if msg_ptr.is_null() {
            String::new()
        } else {
            String::from_utf8_lossy(core::slice::from_raw_parts(msg_ptr, msg_len)).into_owned()
        };
        finish_task(tid, |t| {
            t.err_code = code;
            t.err_msg = Some(msg);
        });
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

    unsafe extern "C" fn mock_try_poll_coro(
        _tid: i64,
        _r: PfnCoroResume,
        _h: *mut c_void,
        _o: *mut MDataInf,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_take_result(_tid: i64, _o: *mut MDataInf) -> Bool {
        0
    }
    unsafe extern "C" fn mock_block_on(_tid: i64, _o: *mut MDataInf) -> Bool {
        0
    }
    unsafe extern "C" fn mock_spawn_coro(_r: PfnCoroResume, _h: *mut c_void) {}
    unsafe extern "C" fn mock_spawn_blocking(_r: PfnBlockingThunk, _e: *mut c_void) -> i64 {
        0
    }
    unsafe extern "C" fn mock_sleep_ms(_ms: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_join_all(_ids: *const i64, _c: i32) -> i64 {
        0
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

    unsafe extern "C" fn mock_on_complete(
        tid: i64,
        cb: PfnTaskCompleteCb,
        user: *mut c_void,
    ) -> Bool {
        let mut m = tasks_map().lock().unwrap();
        let Some(t) = m.get_mut(&tid) else {
            return 1;
        };
        if t.done {
            1
        } else {
            t.cbs.push((cb, user as usize));
            0
        }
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

    fn init_mock_host() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
    }

    fn wait_task(tid: i64) -> (Option<bool>, Option<String>, Option<i64>, i32, Option<String>) {
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = tasks_map().lock().unwrap();
        let deadline = Instant::now() + Duration::from_secs(5);
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            let rem = deadline.saturating_duration_since(Instant::now());
            if rem.is_zero() {
                panic!("timed out waiting for async task {tid}");
            }
            let (ng, _) = cond.wait_timeout(g, rem).unwrap();
            g = ng;
        }
        let t = g.get(&tid).expect("task exists");
        (t.bool_val, t.text_val.clone(), t.i64_val, t.err_code, t.err_msg.clone())
    }

    fn make_text_arg(cs: &CString) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = cs.as_ptr() as *mut c_char;
        m
    }

    fn make_i32_arg(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn make_i64_arg(v: i64) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT64;
        m.value.int64_val = v;
        m
    }

    fn make_ptr_arg(addr: usize) -> MDataInf {
        let mut m = MDataInf::zeroed();
        #[cfg(target_pointer_width = "64")]
        {
            m.dt_data_type = SDT_UINT64;
            m.value.uint64_val = addr as u64;
        }
        #[cfg(target_pointer_width = "32")]
        {
            m.dt_data_type = SDT_UINT32;
            m.value.uint_val = addr as u32;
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

    // ========================================================================
    // Test 1: Metadata, commands.tsv 1-to-1 Parity, AttrSchema v2 & Tokio Singleton
    // ========================================================================

    #[test]
    fn verify_metadata_commands_tsv_and_attr_schema_v2() {
        let info = unsafe { &*edk_lib_info() };
        let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
        let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
        assert_eq!(guid, "d2b8e5417a9c40f3b6182c9e50a4f302");
        assert_eq!(name, "Redis支持库");
        assert_eq!((info.major_version, info.minor_version, info.build_number), (1, 0, 0));
        assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
        assert_eq!((info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver), (1, 0));
        assert_eq!(info.data_type_count, 1);
        assert_eq!(info.cmd_count, 55);
        assert_eq!(commands::COMMANDS.len(), 55);

        // Verify Redis客户端 type metadata
        let cli_ty = &types::TYPES[0];
        assert_eq!(cli_ty.cmd_count, 54);
        assert_eq!(cli_ty.element_count, 1);
        unsafe {
            assert_eq!((*cli_ty.element_begin).data_type, SDT_INT_PTR);
            let slots = core::slice::from_raw_parts(cli_ty.cmds_index, cli_ty.cmd_count as usize);
            for (i, &slot) in slots.iter().enumerate() {
                assert_eq!(slot, i as i32);
            }
        }
        assert!(commands::COMMANDS[0].info.state.contains(CommandState::OBJECT_CONSTRUCT));
        assert!(commands::COMMANDS[1].info.state.contains(CommandState::OBJECT_FREE));
        assert!(commands::COMMANDS[2].info.state.contains(CommandState::OBJECT_COPY));

        // Verify hook command slot matches COMMANDS[HOOK_REGISTER_CMD_SLOT]
        let hook_slot = commands::HOOK_REGISTER_CMD_SLOT as usize;
        assert_eq!(hook_slot, 54);
        let hook_cmd = &commands::COMMANDS[hook_slot];
        assert_eq!(
            unsafe { CStr::from_ptr(hook_cmd.info.name).to_str().unwrap() },
            "_Redis钩子注册"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(hook_cmd.symbol).to_str().unwrap() },
            "redis_fnHookRegister"
        );
        assert!(hook_cmd.info.state.contains(CommandState::HIDDEN));

        // Verify AttrSchema v2 table via NAS_GET_ATTR_SCHEMA
        let ret_ptr = redis_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
        assert!(ret_ptr != 0 && ret_ptr != notify_result::ERR);
        unsafe {
            let tbl = &*(ret_ptr as *const AttrSchemaTable);
            assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
            assert_eq!(tbl.struct_size, size_of::<AttrSchemaTable>() as u32);
            assert_eq!(tbl.item_size, size_of::<AttrSchemaItem>() as u32);
            assert_eq!(tbl.count, 2);
            let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);

            // Item 0: @订阅频道
            assert_eq!(CStr::from_ptr(items[0].name_utf8).to_str().unwrap(), "订阅频道");
            assert_eq!(CStr::from_ptr(items[0].alias_utf8).to_str().unwrap(), "redis_subscribe");
            assert_eq!(items[0].target_mask, attr_target_mask::HANDLER);
            assert_eq!(items[0].value_kind, attr_value_kind::STRING);
            assert_eq!(
                items[0].flags,
                attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED
            );
            assert_eq!(items[0].hook_cmd_slot, commands::HOOK_REGISTER_CMD_SLOT);
            assert_eq!(
                items[0].hook_flags,
                attr_hook_flags::STARTUP_REGISTER
                    | attr_hook_flags::ALLOW_ASYNC
                    | attr_hook_flags::ALLOW_FALLIBLE
            );

            // Item 1: @Redis前缀
            assert_eq!(CStr::from_ptr(items[1].name_utf8).to_str().unwrap(), "Redis前缀");
            assert_eq!(CStr::from_ptr(items[1].alias_utf8).to_str().unwrap(), "redis_prefix");
            assert_eq!(items[1].target_mask, attr_target_mask::DATA_TYPE);
            assert_eq!(items[1].value_kind, attr_value_kind::STRING);
            assert_eq!(items[1].hook_cmd_slot, NO_HOOK_CMD_SLOT);
            assert_eq!(items[1].hook_flags, 0);
        }

        // Verify commands.tsv 1-to-1 symbol parity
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
            assert!(sym.starts_with("redis_fn"), "symbol {sym} must start with redis_fn");
            assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
            assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
            assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
        }

        // Verify Tokio singleton & Rustls provider idempotency
        let rt1 = runtime::tokio_rt();
        let rt2 = runtime::tokio_rt();
        assert!(core::ptr::eq(rt1, rt2));
        runtime::ensure_rustls_provider();
        runtime::ensure_rustls_provider();
    }

    // ========================================================================
    // Test 2: URL Parser, RESP2/RESP3 Codec, and Glob Pattern Matching
    // ========================================================================

    #[test]
    fn url_parser_and_resp3_codec_and_glob_match() {
        let c1 = url::parse_redis_url("127.0.0.1:6380", None, None).unwrap();
        assert!(!c1.tls);
        assert_eq!(c1.host, "127.0.0.1");
        assert_eq!(c1.port, 6380);
        assert_eq!(c1.db, 0);

        let c2 = url::parse_redis_url("redis://:p%40ss@10.0.0.5:6379/3?pool=16&timeout=2500", None, None).unwrap();
        assert!(!c2.tls);
        assert_eq!(c2.username, None);
        assert_eq!(c2.password.as_deref(), Some("p@ss"));
        assert_eq!(c2.host, "10.0.0.5");
        assert_eq!(c2.db, 3);
        assert_eq!(c2.pool_size, 16);
        assert_eq!(c2.timeout_ms, 2500);

        let c3 = url::parse_redis_url(
            "rediss://alice:s3cr3t@[::1]:6381/1?insecure=1",
            Some(4),
            Some(9000),
        )
        .unwrap();
        assert!(c3.tls);
        assert!(c3.tls_insecure);
        assert_eq!(c3.username.as_deref(), Some("alice"));
        assert_eq!(c3.password.as_deref(), Some("s3cr3t"));
        assert_eq!(c3.host, "::1");
        assert_eq!(c3.port, 6381);
        assert_eq!(c3.db, 1);
        assert_eq!(c3.pool_size, 4);
        assert_eq!(c3.timeout_ms, 9000);

        // RESP2 & RESP3 decoding including binary CRLF/NUL + attribute skip + map + set + bool + double
        let wire: &[u8] = concat!(
            "+OK\r\n",
            ":42\r\n",
            "$7\r\na\r\n\0b\r\n\r\n",
            "$-1\r\n",
            "_\r\n",
            "#t\r\n",
            ",3.5\r\n",
            "|1\r\n+meta\r\n:1\r\n",
            "%2\r\n+k1\r\n$2\r\nv1\r\n+k2\r\n:9\r\n",
            "~2\r\n+x\r\n+y\r\n",
            ">3\r\n$7\r\nmessage\r\n$2\r\nch\r\n$2\r\nhi\r\n"
        )
        .as_bytes();

        runtime::block_on(async {
            let mut r = BufReader::new(wire);
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::SimpleString("OK".into()));
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Integer(42));
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::BulkString(b"a\r\n\0b\r\n".to_vec()));
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Null);
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Null);
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Boolean(true));
            assert_eq!(resp::read_resp_value(&mut r).await.unwrap(), resp::RespValue::Double(3.5));
            let map_val = resp::read_resp_value(&mut r).await.unwrap();
            assert_eq!(map_val.to_json(), serde_json::json!({"k1": "v1", "k2": 9}));
            let set_val = resp::read_resp_value(&mut r).await.unwrap();
            assert_eq!(set_val.to_string_array_json(), "[\"x\",\"y\"]");
            let push_val = resp::read_resp_value(&mut r).await.unwrap();
            assert!(matches!(push_val, resp::RespValue::Push(ref items) if items.len() == 3));
        });

        // Glob matcher
        assert!(resp::glob_match("order.*", "order.created"));
        assert!(resp::glob_match("metrics:?:*", "metrics:1:cpu"));
        assert!(!resp::glob_match("metrics:?:*", "metrics:12:cpu"));
        assert!(resp::glob_match("ev:[a-c]1", "ev:b1"));
        assert!(!resp::glob_match("ev:[^a-c]1", "ev:b1"));
    }

    // ========================================================================
    // Test 3: Pool Reuse, AUTH + SELECT, Auto-Reconnect, All Data Structures
    // ========================================================================

    #[test]
    fn pool_auth_select_reconnect_and_all_data_structures() {
        let srv = MockRedisServer::start(None, Some("s3cr3t"));
        let cli = client::RedisClientInner::new();

        // Wrong password fails cleanly with descriptive last_error
        assert!(!cli.connect_sync(&format!("redis://:wrong@127.0.0.1:{}/1", srv.port), Some(4), Some(3000)));
        assert!(!cli.is_connected());
        assert!(cli.last_error().contains("WRONGPASS"));

        // Correct password + DB 2 succeeds
        assert!(cli.connect_sync(&format!("redis://:s3cr3t@127.0.0.1:{}/2", srv.port), Some(4), Some(3000)));
        assert!(cli.is_connected());
        assert!(cli.ping());

        // String operations + binary safety + NX + INCR/DECR + EXPIRE/TTL/DEL
        assert!(cli.set_text("hello", "世界", Some(120)));
        assert_eq!(cli.get_text("hello", "fallback"), "世界");
        assert_eq!(cli.get_text("missing_key", "fallback"), "fallback");
        assert!(cli.exists("hello"));
        assert!(cli.ttl("hello") > 0);
        assert!(cli.expire("hello", 60));
        assert!(!cli.set_text_nx("hello", "other", None));
        assert!(cli.set_text_nx("only_once", "v1", Some(30)));
        assert_eq!(cli.get_text("only_once", ""), "v1");

        let bin_payload = vec![0u8, 1, 2, b'\r', b'\n', 0xFF, 0xFE, 0];
        assert!(cli.set_bin("bin:key", &bin_payload, None));
        assert_eq!(cli.get_bin("bin:key"), bin_payload);

        assert_eq!(cli.incr_by("cnt", 1), 1);
        assert_eq!(cli.incr_by("cnt", 9), 10);
        assert_eq!(cli.decr_by("cnt", 3), 7);
        assert_eq!(cli.del("hello"), 1);
        assert!(!cli.exists("hello"));

        // Sequential commands reuse 1 pooled connection
        assert_eq!(srv.connections_accepted(), 2, "1 failed auth + 1 pooled connection reused");

        // SELECT switches to DB 5 (isolated from DB 2)
        assert!(cli.select_db(5));
        assert!(!cli.exists("cnt"));
        assert!(cli.set_text("db5_only", "yes", None));
        assert_eq!(cli.get_text("db5_only", ""), "yes");

        // Hash operations
        assert!(cli.hset("user:h1", "name", "Alice"));
        assert!(cli.hset("user:h1", "name", "Alice2")); // update returns true even when HSET replies 0!
        assert!(cli.hset("user:h1", "role", "admin"));
        assert_eq!(cli.hget("user:h1", "name", ""), "Alice2");
        assert_eq!(cli.hget("user:h1", "none", "def"), "def");
        let hjson: serde_json::Value = serde_json::from_str(&cli.hgetall_json("user:h1")).unwrap();
        assert_eq!(hjson["name"], "Alice2");
        assert_eq!(hjson["role"], "admin");
        assert_eq!(cli.hdel("user:h1", "role"), 1);

        // List operations
        assert_eq!(cli.rpush("q:1", "b"), 1);
        assert_eq!(cli.lpush("q:1", "a"), 2);
        assert_eq!(cli.rpush("q:1", "c"), 3);
        assert_eq!(cli.llen("q:1"), 3);
        assert_eq!(cli.lrange_json("q:1", 0, -1), "[\"a\",\"b\",\"c\"]");
        assert_eq!(cli.lpop("q:1"), "a");
        assert_eq!(cli.rpop("q:1"), "c");
        assert_eq!(cli.llen("q:1"), 1);

        // Set operations
        assert_eq!(cli.sadd("tags", "rust"), 1);
        assert_eq!(cli.sadd("tags", "redis"), 1);
        assert_eq!(cli.sadd("tags", "rust"), 0);
        assert!(cli.sismember("tags", "rust"));
        let sm: Vec<String> = serde_json::from_str(&cli.smembers_json("tags")).unwrap();
        assert_eq!(sm, vec!["redis".to_string(), "rust".to_string()]);
        assert_eq!(cli.srem("tags", "redis"), 1);
        assert!(!cli.sismember("tags", "redis"));

        // ZSet operations
        assert_eq!(cli.zadd("rank", 10.5, "p1"), 1);
        assert_eq!(cli.zadd("rank", 99.0, "p2"), 1);
        assert_eq!(cli.zadd("rank", 42.25, "p3"), 1);
        assert!((cli.zscore("rank", "p3") - 42.25).abs() < 1e-9);
        assert_eq!(cli.zrange_json("rank", 0, -1, false), "[\"p1\",\"p3\",\"p2\"]");
        assert_eq!(cli.zrange_json("rank", 0, -1, true), "[\"p2\",\"p3\",\"p1\"]");
        assert_eq!(cli.zrem("rank", "p1"), 1);
        assert_eq!(cli.zrange_json("rank", 0, -1, false), "[\"p3\",\"p2\"]");

        // Auto-reconnect when pooled connection is dropped mid-air
        let _ = cli.exec_json("[\"DEBUG_DROP\"]");
        assert!(cli.ping(), "pool should transparently reconnect after drop");
        assert_eq!(cli.get_text("db5_only", ""), "yes");

        cli.close();
        assert!(!cli.is_connected());
    }

    // ========================================================================
    // Test 4: Distributed Lock (Acquire / Conflict / Renew / Atomic Release)
    // ========================================================================

    #[test]
    fn distributed_lock_lifecycle_and_token_isolation() {
        let srv = MockRedisServer::start(None, None);
        let cli = client::RedisClientInner::new();
        assert!(cli.connect_sync(&srv.url(), Some(4), Some(3000)));

        // Owner A acquires lock
        assert!(cli.acquire_lock("lock:order:1", "tok-A", 5_000));
        // Owner B conflicts
        assert!(!cli.acquire_lock("lock:order:1", "tok-B", 5_000));

        // Owner B cannot renew or release Owner A's lock
        assert!(!cli.renew_lock("lock:order:1", "tok-B", 30_000));
        assert!(!cli.release_lock("lock:order:1", "tok-B"));
        assert!(cli.exists("lock:order:1"));

        // Owner A renews and then atomically releases
        assert!(cli.renew_lock("lock:order:1", "tok-A", 30_000));
        assert!(cli.ttl("lock:order:1") >= 25);
        assert!(cli.release_lock("lock:order:1", "tok-A"));
        assert!(!cli.exists("lock:order:1"));
        assert!(!cli.release_lock("lock:order:1", "tok-A"));

        // Now Owner B succeeds
        assert!(cli.acquire_lock("lock:order:1", "tok-B", 5_000));
        assert!(cli.release_lock("lock:order:1", "tok-B"));
    }

    // ========================================================================
    // Test 5: Generic ExecJSON + Single-RTT Pipeline Execution
    // ========================================================================

    #[test]
    fn exec_json_and_single_rtt_pipeline() {
        let srv = MockRedisServer::start(None, None);
        let cli = client::RedisClientInner::new();
        assert!(cli.connect_sync(&srv.url(), Some(4), Some(3000)));

        assert_eq!(cli.exec_json(r#"["SET","k_json","val_1"]"#), "\"OK\"");
        assert_eq!(cli.exec_json(r#"["INCRBY","k_num",15]"#), "15");
        assert_eq!(cli.exec_json(r#"["GET","k_json"]"#), "\"val_1\"");

        let pipe_out = cli.pipeline_json(
            r#"[
                ["SET","p1","alpha"],
                ["SET","p2","beta"],
                ["INCRBY","pcnt",7],
                ["GET","p1"],
                ["GET","p2"],
                ["GET","pcnt"]
            ]"#,
        );
        let arr: serde_json::Value = serde_json::from_str(&pipe_out).unwrap();
        assert_eq!(
            arr,
            serde_json::json!(["OK", "OK", 7, "alpha", "beta", "7"])
        );
        assert_eq!(srv.connections_accepted(), 1, "entire pipeline ran on 1 pooled connection");
    }

    // ========================================================================
    // Test 6: `@异步` + `@可错误` Commands via Raw EDK ABI
    // ========================================================================

    #[test]
    fn async_fallible_commands_via_edk_abi() {
        init_mock_host();
        let srv = MockRedisServer::start(None, None);

        let mut cli_obj_slot: *mut c_void = ptr::null_mut();
        let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = DT_IS_VAR | local_type(0);
        self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

        let mut ret = MDataInf::zeroed();
        unsafe {
            // Ctor (slot 0)
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
            assert!(!cli_obj_slot.is_null());

            // 异步连接 (slot 4)
            let url_cs = CString::new(srv.url()).unwrap();
            let mut conn_args = [self_arg, make_text_arg(&url_cs), make_i32_arg(4), make_i32_arg(3000)];
            (commands::COMMANDS[4].func)(&mut ret, conn_args.len() as i32, conn_args.as_mut_ptr());
            let tid_conn = ret.value.int64_val;
            assert!(tid_conn > 0);
            let (ok_b, _, _, ec, _) = wait_task(tid_conn);
            assert_eq!(ok_b, Some(true));
            assert_eq!(ec, 0);

            // 异步置文本 (slot 11)
            let k_cs = CString::new("async:k").unwrap();
            let v_cs = CString::new("async:你好").unwrap();
            let mut set_args = [self_arg, make_text_arg(&k_cs), make_text_arg(&v_cs), make_i64_arg(60)];
            (commands::COMMANDS[11].func)(&mut ret, set_args.len() as i32, set_args.as_mut_ptr());
            let tid_set = ret.value.int64_val;
            let (ok_s, _, _, ec, _) = wait_task(tid_set);
            assert_eq!(ok_s, Some(true));
            assert_eq!(ec, 0);

            // 异步取文本 (slot 13)
            let mut get_args = [self_arg, make_text_arg(&k_cs)];
            (commands::COMMANDS[13].func)(&mut ret, get_args.len() as i32, get_args.as_mut_ptr());
            let tid_get = ret.value.int64_val;
            let (_, txt, _, ec, _) = wait_task(tid_get);
            assert_eq!(txt.as_deref(), Some("async:你好"));
            assert_eq!(ec, 0);

            // 异步执行JSON (slot 52) - success & error path
            let j_cs = CString::new(r#"["INCRBY","async:cnt",21]"#).unwrap();
            let mut exec_args = [self_arg, make_text_arg(&j_cs)];
            (commands::COMMANDS[52].func)(&mut ret, exec_args.len() as i32, exec_args.as_mut_ptr());
            let (_, jres, _, ec, _) = wait_task(ret.value.int64_val);
            assert_eq!(jres.as_deref(), Some("21"));
            assert_eq!(ec, 0);

            let bad_cs = CString::new("not-json").unwrap();
            let mut bad_args = [self_arg, make_text_arg(&bad_cs)];
            (commands::COMMANDS[52].func)(&mut ret, bad_args.len() as i32, bad_args.as_mut_ptr());
            let (_, _, _, ec, emsg) = wait_task(ret.value.int64_val);
            assert_ne!(ec, 0);
            assert!(emsg.unwrap_or_default().contains("JSON"));

            // 异步发布 (slot 45)
            let ch_cs = CString::new("ch:async").unwrap();
            let msg_cs = CString::new("ping").unwrap();
            let mut pub_args = [self_arg, make_text_arg(&ch_cs), make_text_arg(&msg_cs)];
            (commands::COMMANDS[45].func)(&mut ret, pub_args.len() as i32, pub_args.as_mut_ptr());
            let (_, _, n_recv, ec, _) = wait_task(ret.value.int64_val);
            assert_eq!(n_recv, Some(0));
            assert_eq!(ec, 0);

            // Dtor (slot 1)
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
            assert!(cli_obj_slot.is_null());
        }
    }

    // ========================================================================
    // Test 7: `置结构` <-> `取到结构` with Real ReflectStructDesc v2 & `@Redis前缀`
    // ========================================================================

    #[repr(C, packed)]
    struct TestProfile {
        city: *mut c_char,
        zip: i32,
    }

    #[repr(C, packed)]
    struct TestUser {
        id: i64,
        name: *mut c_char,
        secret: *mut c_char,
        empty_note: *mut c_char,
        level_byte: u32, // promoted 4-byte slot matching easycl
        score: f64,
        active: Bool,
        avatar: *mut u8,
        profile: *mut TestProfile,
        scores: *mut u8,
    }

    unsafe extern "C" fn profile_new(slot: *mut *mut c_void) {
        let p = edk::host::alloc(size_of::<TestProfile>()) as *mut TestProfile;
        ptr::write_bytes(p as *mut u8, 0, size_of::<TestProfile>());
        *slot = p as *mut c_void;
    }

    unsafe extern "C" fn profile_release(slot: *mut *mut c_void) {
        let p = *slot as *mut TestProfile;
        if !p.is_null() {
            let c = ptr::read_unaligned(ptr::addr_of!((*p).city));
            if !c.is_null() {
                edk::host::free(c as *mut c_void);
            }
            edk::host::free(p as *mut c_void);
            *slot = ptr::null_mut();
        }
    }

    #[test]
    fn struct_direct_storage_with_reflect_v2_and_redis_prefix() {
        init_mock_host();
        let srv = MockRedisServer::start(None, None);

        let profile_fields = [
            ReflectFieldDesc {
                name_utf8: c"城市".as_ptr(),
                json_name_utf8: c"city".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestProfile, city) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"邮编".as_ptr(),
                json_name_utf8: c"zip".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestProfile, zip) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::INT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
        ];
        let profile_desc = ReflectStructDesc {
            name_utf8: c"档案".as_ptr(),
            fields: profile_fields.as_ptr(),
            new_fn: Some(profile_new),
            release_fn: Some(profile_release),
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0010,
            byte_size: size_of::<TestProfile>() as u32,
            field_count: profile_fields.len() as u32,
            flags: 0,
            attrs: ptr::null(),
            attr_count: 0,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };

        let user_attrs = [ReflectAttrKv {
            name_utf8: c"Redis前缀".as_ptr(),
            value_utf8: c"\"user:\"".as_ptr(),
        }];
        let user_fields = [
            ReflectFieldDesc {
                name_utf8: c"编号".as_ptr(),
                json_name_utf8: c"id".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, id) as u32,
                elem_size: 8,
                flags: reflect_field_flag::REQUIRED,
                type_kind: reflect_type::INT64,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"姓名".as_ptr(),
                json_name_utf8: c"name".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, name) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"密钥".as_ptr(),
                json_name_utf8: c"secret".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, secret) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: reflect_field_flag::IGNORE_JSON,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"备注".as_ptr(),
                json_name_utf8: c"note".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, empty_note) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: reflect_field_flag::OMIT_EMPTY,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"等级".as_ptr(),
                json_name_utf8: c"level".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, level_byte) as u32,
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
                name_utf8: c"分数".as_ptr(),
                json_name_utf8: c"score".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, score) as u32,
                elem_size: 8,
                flags: 0,
                type_kind: reflect_type::DOUBLE,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"启用".as_ptr(),
                json_name_utf8: c"active".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, active) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::BOOL,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"头像".as_ptr(),
                json_name_utf8: c"avatar".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, avatar) as u32,
                elem_size: size_of::<*mut u8>() as u32,
                flags: 0,
                type_kind: reflect_type::BIN,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"档案".as_ptr(),
                json_name_utf8: c"profile".as_ptr(),
                sub_desc: &profile_desc,
                offset: offset_of!(TestUser, profile) as u32,
                elem_size: size_of::<*mut c_void>() as u32,
                flags: 0,
                type_kind: reflect_type::STRUCT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"成绩".as_ptr(),
                json_name_utf8: c"scores".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, scores) as u32,
                elem_size: 4,
                flags: reflect_field_flag::IS_ARRAY,
                type_kind: reflect_type::INT,
                array_dims: 1,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
        ];
        let user_desc = ReflectStructDesc {
            name_utf8: c"用户".as_ptr(),
            fields: user_fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0011,
            byte_size: size_of::<TestUser>() as u32,
            field_count: user_fields.len() as u32,
            flags: 0,
            attrs: user_attrs.as_ptr(),
            attr_count: user_attrs.len() as u32,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };

        // Construct source struct
        let mut src_profile = TestProfile {
            city: edk::host::clone_text("大连"),
            zip: 116001,
        };
        let src_scores = edk::host::clone_array(&[95i32, 88, 100]) as *mut u8;
        let mut src_user = TestUser {
            id: 42,
            name: edk::host::clone_text("张三"),
            secret: edk::host::clone_text("do-not-store"),
            empty_note: ptr::null_mut(),
            level_byte: 7,
            score: 98.5,
            active: 1,
            avatar: edk::host::clone_bin(&[0xDE, 0xAD, 0xBE, 0xEF]),
            profile: &mut src_profile,
            scores: src_scores,
        };

        // Create Redis客户端 via ABI
        let mut cli_obj_slot: *mut c_void = ptr::null_mut();
        let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = DT_IS_VAR | local_type(0);
        self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;
        let mut ret = MDataInf::zeroed();

        unsafe {
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
            let url_cs = CString::new(srv.url()).unwrap();
            let mut cargs = [self_arg, make_text_arg(&url_cs)];
            (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // Call 置结构 (slot 49) with key "42" -> auto-prefixed to "user:42"!
            let sarg_in = ReflectStructArg {
                desc: &user_desc,
                data: (&mut src_user as *mut TestUser) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: user_desc.type_id,
                flags: reflect_struct_arg_flag::NONE,
            };
            let k42 = CString::new("42").unwrap();
            let mut set_args = [
                self_arg,
                make_text_arg(&k42),
                make_ptr_arg(&sarg_in as *const ReflectStructArg as usize),
                make_i64_arg(120),
            ];
            (commands::COMMANDS[49].func)(&mut ret, set_args.len() as i32, set_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // Verify raw Redis key "user:42" holds compact JSON without ignored/omitted fields
            let full_k = CString::new("user:42").unwrap();
            let mut get_args = [self_arg, make_text_arg(&full_k)];
            (commands::COMMANDS[12].func)(&mut ret, 2, get_args.as_mut_ptr());
            let stored_json = take_ret_text(&ret);
            let parsed: serde_json::Value = serde_json::from_str(&stored_json).unwrap();
            assert_eq!(parsed["id"], 42);
            assert_eq!(parsed["name"], "张三");
            assert!(parsed.get("secret").is_none(), "IGNORE_JSON must be skipped");
            assert!(parsed.get("note").is_none(), "OMIT_EMPTY empty string must be skipped");
            assert_eq!(parsed["level"], 7);
            assert_eq!(parsed["profile"]["city"], "大连");
            assert_eq!(parsed["scores"], serde_json::json!([95, 88, 100]));

            // Call 取到结构 (slot 50) using "user:42" (verifying no double prefix!)
            let mut dst_user = TestUser {
                id: 0,
                name: ptr::null_mut(),
                secret: ptr::null_mut(),
                empty_note: ptr::null_mut(),
                level_byte: 0,
                score: 0.0,
                active: 0,
                avatar: ptr::null_mut(),
                profile: ptr::null_mut(),
                scores: ptr::null_mut(),
            };
            let mut dst_slot: *mut c_void = (&mut dst_user as *mut TestUser) as *mut c_void;
            let sarg_out = ReflectStructArg {
                desc: &user_desc,
                data: (&mut dst_slot as *mut *mut c_void) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: size_of::<ReflectStructArg>() as u32,
                type_id: user_desc.type_id,
                flags: reflect_struct_arg_flag::BY_REF,
            };
            let mut load_args = [
                self_arg,
                make_text_arg(&full_k),
                make_ptr_arg(&sarg_out as *const ReflectStructArg as usize),
            ];
            (commands::COMMANDS[50].func)(&mut ret, load_args.len() as i32, load_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            assert_eq!({ dst_user.id }, 42);
            let dst_name = dst_user.name;
            assert_eq!(CStr::from_ptr(dst_name).to_str().unwrap(), "张三");
            assert_eq!({ dst_user.level_byte } & 0xFF, 7);
            assert!(({ dst_user.score } - 98.5).abs() < 1e-9);
            assert_eq!({ dst_user.active }, 1);
            let dst_avatar = dst_user.avatar;
            assert_eq!(edk::marshal::bin_to_slice(dst_avatar), &[0xDE, 0xAD, 0xBE, 0xEF]);
            let dst_prof = dst_user.profile;
            assert!(!dst_prof.is_null());
            let dst_city = (*dst_prof).city;
            assert_eq!(CStr::from_ptr(dst_city).to_str().unwrap(), "大连");
            assert_eq!({ (*dst_prof).zip }, 116001);
            let dst_scores = dst_user.scores;
            assert!(!dst_scores.is_null());
            assert_eq!(ptr::read_unaligned(dst_scores.add(4) as *const i32), 3);
            assert_eq!(ptr::read_unaligned(dst_scores.add(8) as *const i32), 95);
            assert_eq!(ptr::read_unaligned(dst_scores.add(12) as *const i32), 88);
            assert_eq!(ptr::read_unaligned(dst_scores.add(16) as *const i32), 100);

            // Cleanup allocations
            edk::host::free({ src_user.name } as *mut c_void);
            edk::host::free({ src_user.secret } as *mut c_void);
            edk::host::free({ src_user.avatar } as *mut c_void);
            edk::host::free({ src_profile.city } as *mut c_void);
            edk::host::free({ src_user.scores } as *mut c_void);
            edk::host::free({ dst_user.name } as *mut c_void);
            edk::host::free({ dst_user.avatar } as *mut c_void);
            let mut prof_slot = dst_prof as *mut c_void;
            profile_release(&mut prof_slot);
            edk::host::free(dst_scores as *mut c_void);

            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
        }
    }

    // ========================================================================
    // Test 8: `_Redis钩子注册` + `启动自动订阅` + `PUBLISH` -> `AttrHookRegistration::invoke`
    // ========================================================================

    static RECEIVED_EVENTS: OnceLock<Mutex<Vec<(String, String, String)>>> = OnceLock::new();

    fn received_events() -> &'static Mutex<Vec<(String, String, String)>> {
        RECEIVED_EVENTS.get_or_init(|| Mutex::new(Vec::new()))
    }

    unsafe extern "C" fn sync_order_handler(
        argc: i32,
        args: *const MDataInf,
        _out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 2 || args.is_null() {
            return -1;
        }
        let s0 = ptr::read_unaligned(args);
        let s1 = ptr::read_unaligned(args.add(1));
        let ch = CStr::from_ptr(s0.value.text_ptr).to_string_lossy().into_owned();
        let msg = CStr::from_ptr(s1.value.text_ptr).to_string_lossy().into_owned();
        received_events()
            .lock()
            .unwrap()
            .push(("sync".to_string(), ch, msg));
        0
    }

    unsafe extern "C" fn async_metrics_handler(
        argc: i32,
        args: *const MDataInf,
        out_ret: *mut MDataInf,
        _out_err: *mut c_void,
    ) -> i32 {
        if argc != 2 || args.is_null() {
            return -1;
        }
        let s0 = ptr::read_unaligned(args);
        let s1 = ptr::read_unaligned(args.add(1));
        let ch = CStr::from_ptr(s0.value.text_ptr).to_string_lossy().into_owned();
        let msg = CStr::from_ptr(s1.value.text_ptr).to_string_lossy().into_owned();

        let tid = mock_create_task();
        runtime::tokio_handle().spawn(async move {
            tokio::time::sleep(Duration::from_millis(15)).await;
            received_events()
                .lock()
                .unwrap()
                .push(("async".to_string(), ch, msg));
            finish_task(tid, |_| {});
        });

        if !out_ret.is_null() {
            let mut r = MDataInf::zeroed();
            r.dt_data_type = SDT_INT64;
            r.value.int64_val = tid;
            ptr::write_unaligned(out_ret, r);
        }
        0
    }

    static PUBSUB_PARAMS: [AttrHookParamDesc; 2] = [
        AttrHookParamDesc {
            name_utf8: c"频道".as_ptr(),
            struct_desc: ptr::null(),
            attrs: ptr::null(),
            type_id: SDT_TEXT,
            attr_count: 0,
        },
        AttrHookParamDesc {
            name_utf8: c"消息".as_ptr(),
            struct_desc: ptr::null(),
            attrs: ptr::null(),
            type_id: SDT_TEXT,
            attr_count: 0,
        },
    ];

    static REG_EXACT_SYNC: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"订阅频道".as_ptr(),
        attr_value_utf8: c"\"order:created\"".as_ptr(),
        owner_name_utf8: c"订单服务".as_ptr(),
        target_name_utf8: c"处理新订单".as_ptr(),
        owner_attrs: ptr::null(),
        target_attrs: ptr::null(),
        params: PUBSUB_PARAMS.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(sync_order_handler),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::NONE,
        target_id: 0x0400_1001,
        owner_attr_count: 0,
        target_attr_count: 0,
        param_count: 2,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    static REG_PATTERN_ASYNC: AttrHookRegistration = AttrHookRegistration {
        attr_name_utf8: c"订阅频道".as_ptr(),
        attr_value_utf8: c"\"metrics.*\"".as_ptr(),
        owner_name_utf8: c"监控服务".as_ptr(),
        target_name_utf8: c"异步指标采集".as_ptr(),
        owner_attrs: ptr::null(),
        target_attrs: ptr::null(),
        params: PUBSUB_PARAMS.as_ptr(),
        target_struct: ptr::null(),
        invoke_thunk: Some(async_metrics_handler),
        reserved_ptr: ptr::null(),
        abi_version: ATTR_HOOK_ABI_VERSION,
        struct_size: size_of::<AttrHookRegistration>() as u32,
        target_kind: attr_hook_target_kind::HANDLER,
        reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::IS_FALLIBLE,
        target_id: 0x0400_1002,
        owner_attr_count: 0,
        target_attr_count: 0,
        param_count: 2,
        return_type: SDT_NULL,
        reserved_u32: 0,
    };

    #[test]
    fn startup_hook_register_auto_subscribe_and_pubsub_dispatch_end_to_end() {
        init_mock_host();
        pubsub::clear_routes_for_test();
        received_events().lock().unwrap().clear();
        let released_before = RELEASED_TASK_COUNT.load(Ordering::SeqCst);

        let srv = MockRedisServer::start(None, None);
        let mut ret = MDataInf::zeroed();

        unsafe {
            // 1. Simulate easycl `@easy_register_attr_hooks` calling `_Redis钩子注册` (slot 54)
            let mut r1 = make_ptr_arg(&REG_EXACT_SYNC as *const AttrHookRegistration as usize);
            (commands::COMMANDS[commands::HOOK_REGISTER_CMD_SLOT as usize].func)(&mut ret, 1, &mut r1);
            assert_eq!({ ret.value.int_val }, 1);

            let mut r2 = make_ptr_arg(&REG_PATTERN_ASYNC as *const AttrHookRegistration as usize);
            (commands::COMMANDS[commands::HOOK_REGISTER_CMD_SLOT as usize].func)(&mut ret, 1, &mut r2);
            assert_eq!({ ret.value.int_val }, 2);

            // 2. Create & connect Redis客户端
            let mut cli_obj_slot: *mut c_void = ptr::null_mut();
            let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = DT_IS_VAR | local_type(0);
            self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

            (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
            let url_cs = CString::new(srv.url()).unwrap();
            let mut cargs = [self_arg, make_text_arg(&url_cs)];
            (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // 3. Start auto-subscribe (slot 46) & verify count (slot 48)
            (commands::COMMANDS[46].func)(&mut ret, 1, &mut self_arg);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[48].func)(&mut ret, 1, &mut self_arg);
            assert_eq!({ ret.value.int_val }, 2);

            // 4. Publish exact channel & wildcard pattern channel (slot 44)
            let ch1 = CString::new("order:created").unwrap();
            let m1 = CString::new("{\"order_id\":9001}").unwrap();
            let mut p1 = [self_arg, make_text_arg(&ch1), make_text_arg(&m1)];
            (commands::COMMANDS[44].func)(&mut ret, 3, p1.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            let ch2 = CString::new("metrics.cpu").unwrap();
            let m2 = CString::new("72.5%").unwrap();
            let mut p2 = [self_arg, make_text_arg(&ch2), make_text_arg(&m2)];
            (commands::COMMANDS[44].func)(&mut ret, 3, p2.as_mut_ptr());
            assert_eq!({ ret.value.int64_val }, 1);

            // 5. Wait for both sync & async hook callbacks to fire
            let deadline = Instant::now() + Duration::from_secs(3);
            while Instant::now() < deadline {
                if received_events().lock().unwrap().len() >= 2
                    && RELEASED_TASK_COUNT.load(Ordering::SeqCst) > released_before
                {
                    break;
                }
                std::thread::sleep(Duration::from_millis(10));
            }

            let evs = received_events().lock().unwrap().clone();
            assert_eq!(evs.len(), 2, "expected both sync and async hook callbacks, got {evs:?}");
            assert!(evs.contains(&(
                "sync".to_string(),
                "order:created".to_string(),
                "{\"order_id\":9001}".to_string()
            )));
            assert!(evs.contains(&(
                "async".to_string(),
                "metrics.cpu".to_string(),
                "72.5%".to_string()
            )));
            assert!(
                RELEASED_TASK_COUNT.load(Ordering::SeqCst) > released_before,
                "async handler task_id should be released via AsyncVTable::release_task"
            );

            // 6. Stop auto-subscribe (slot 47) & destroy client (slot 1)
            (commands::COMMANDS[47].func)(&mut ret, 1, &mut self_arg);
            (commands::COMMANDS[48].func)(&mut ret, 1, &mut self_arg);
            assert_eq!({ ret.value.int_val }, 0);
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
        }

        pubsub::clear_routes_for_test();
    }

    // ========================================================================
    // Test 9: Concurrent Pool Reuse (Semaphore Cap) + ACL Auth + OBJECT_COPY
    // ========================================================================

    #[test]
    fn concurrent_pool_reuse_acl_auth_and_copy_lifecycle() {
        init_mock_host();
        let srv = MockRedisServer::start(Some("alice"), Some("topsecret"));
        let cli = std::sync::Arc::new(client::RedisClientInner::new());

        // Wrong ACL user fails
        assert!(!cli.connect_sync(
            &format!("redis://bob:topsecret@127.0.0.1:{}", srv.port),
            Some(3),
            Some(3000)
        ));
        // Correct ACL user:pass succeeds
        assert!(cli.connect_sync(
            &format!("redis://alice:topsecret@127.0.0.1:{}/1", srv.port),
            Some(3),
            Some(3000)
        ));

        let conns_after_auth = srv.connections_accepted(); // 1 failed + 1 ok = 2
        let mut handles = Vec::new();
        for t in 0..6 {
            let c = std::sync::Arc::clone(&cli);
            handles.push(std::thread::spawn(move || {
                for i in 0..10 {
                    let k = format!("worker:{t}:{i}");
                    assert!(c.set_text(&k, &format!("v{i}"), None));
                    assert_eq!(c.get_text(&k, ""), format!("v{i}"));
                    c.incr_by("global:counter", 1);
                }
            }));
        }
        for h in handles {
            h.join().unwrap();
        }
        assert_eq!(cli.get_text("global:counter", ""), "60");
        // Additional dialed connections must never exceed pool_size - 1 (2)
        assert!(
            srv.connections_accepted() <= conns_after_auth + 2,
            "pool exceeded cap: accepted={} vs initial={}",
            srv.connections_accepted(),
            conns_after_auth
        );

        // Verify EDK OBJECT_COPY shares underlying Arc without double-free
        let mut slot_a: *mut c_void = ptr::null_mut();
        let mut ptr_a: *mut c_void = (&mut slot_a as *mut *mut c_void) as *mut c_void;
        let mut arg_a = MDataInf::zeroed();
        arg_a.dt_data_type = DT_IS_VAR | local_type(0);
        arg_a.value.pp_compound_data = &mut ptr_a as *mut *mut c_void;

        let mut slot_b: *mut c_void = ptr::null_mut();
        let mut ptr_b: *mut c_void = (&mut slot_b as *mut *mut c_void) as *mut c_void;
        let mut arg_b = MDataInf::zeroed();
        arg_b.dt_data_type = DT_IS_VAR | local_type(0);
        arg_b.value.pp_compound_data = &mut ptr_b as *mut *mut c_void;

        let mut ret = MDataInf::zeroed();
        unsafe {
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut arg_a);
            let url_cs = CString::new(format!("redis://alice:topsecret@127.0.0.1:{}/1", srv.port)).unwrap();
            let mut cargs = [arg_a, make_text_arg(&url_cs)];
            (commands::COMMANDS[3].func)(&mut ret, 2, cargs.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // Simulate shallow memcpy before OBJECT_COPY (slot_b = slot_a)
            slot_b = slot_a;
            let mut copy_args = [arg_b, arg_a];
            (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
            assert_eq!(slot_a, slot_b);

            // Destroy A; B must still work seamlessly!
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_a);
            assert!(slot_a.is_null());
            (commands::COMMANDS[7].func)(&mut ret, 1, &mut arg_b);
            assert_eq!({ ret.value.bool_val }, 1);
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut arg_b);
            assert!(slot_b.is_null());
        }
    }

    // ========================================================================
    // Test 10: `@Redis前缀` Prefix Rules & Missing Key Deserialization
    // ========================================================================

    #[test]
    fn struct_prefix_edge_cases_and_missing_key() {
        assert_eq!(struct_codec::resolve_key_with_prefix("42", Some("user:")), "user:42");
        assert_eq!(struct_codec::resolve_key_with_prefix("user:42", Some("user:")), "user:42");
        assert_eq!(struct_codec::resolve_key_with_prefix("42", Some("session")), "session:42");
        assert_eq!(struct_codec::resolve_key_with_prefix("session:42", Some("session")), "session:42");
        assert_eq!(struct_codec::resolve_key_with_prefix("sessions:42", Some("session")), "session:sessions:42");
        assert_eq!(struct_codec::resolve_key_with_prefix("raw_key", None), "raw_key");

        // Missing key returns false and records descriptive error
        init_mock_host();
        let srv = MockRedisServer::start(None, None);
        let cli = client::RedisClientInner::new();
        assert!(cli.connect_sync(&srv.url(), Some(2), Some(3000)));
        let desc = ReflectStructDesc {
            name_utf8: c"空结构".as_ptr(),
            fields: ptr::null(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0099,
            byte_size: 4,
            field_count: 0,
            flags: 0,
            attrs: ptr::null(),
            attr_count: 0,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };
        let mut dummy: i32 = 0;
        let mut slot: *mut c_void = (&mut dummy as *mut i32) as *mut c_void;
        let sarg = ReflectStructArg {
            desc: &desc,
            data: (&mut slot as *mut *mut c_void) as *mut c_void,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructArg>() as u32,
            type_id: desc.type_id,
            flags: reflect_struct_arg_flag::BY_REF,
        };
        let parsed = unsafe { edk::reflect::StructArgRef::from_ptr(&sarg) }.unwrap();
        assert!(!unsafe { cli.get_struct("nonexistent:key", parsed) });
        assert!(cli.last_error().contains("nonexistent:key"));
    }
}
