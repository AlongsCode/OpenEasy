//! 互联网支持库入口与元数据注册（槽位 0..=24 对齐原版，25..=324 为现代互联网、原生 HTTP/2 gRPC、OpenAPI 3.0.3 与 Redis 分布式 Session/限流扩展能力）。

pub mod attr_schema;
pub mod cache;
pub mod commands;
pub mod constants;
pub mod cron_sched;
pub mod crypto;
pub mod ftp_client;
pub mod ftp_server;
pub mod grpc;
pub mod html_parser;
pub mod http_client;
pub mod http_server;
pub mod legacy;
pub mod openapi;
pub mod redis_store;
pub mod runtime;
pub mod smtp_client;
pub mod types;
pub mod ws_client;
pub mod ws_server;

fn internet_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::NAS_GET_ATTR_SCHEMA {
        return edk::abi::notify_ptr(attr_schema::attr_schema_table());
    }
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        legacy::shutdown();
        runtime::mark_shutdown();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "internet_ProcessNotifyLib",
    guid: "707ca37322474f6ca841f0e224f4b620",
    name: "互联网支持库",
    version: (3, 2, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台互联网支持库（v3.2）：完整保留原版互联网支持库 25 个 SMTP/HTTP/FTP/拨号命令槽位，内置现代全栈 HTTP/1.1+HTTP/2+HTTPS 服务器与客户端、OpenAPI 3.0.3 自动规范生成与零外链离线交互文档、Redis 分布式 Session 与分布式令牌桶限流（支持断线优雅降级）、原生 HTTP/2 gRPC 服务端与客户端（支持 h2c/TLS h2、零样板 Protobuf 结构体编解码与 @gRPC服务/@gRPC方法 启动期免注册自动挂载）、SSE 流式推送、静态文件（ETag/Range）、CORS/Session/Gzip/限流、WebSocket 服务端与客户端（ws/wss）、无锁内存缓存、Cron 定时任务、现代密码学（AES-GCM/RSA/JWT）、HTML5 CSS3 解析器、异步 SMTP/FTP 客户端与嵌入式 FTP 服务器，深度集成属性路由（@GET/@POST/@中间件）与核心库 @异步/@可错误 协程运行时。",
    state: edk::abi::LibState(edk::abi::LibState::OS_WIN.raw() | edk::abi::LibState::OS_LINUX.raw() | edk::abi::LibState::OS_ANDROID.raw()),
    author: "大有吴涛易语言软件公司",
    zip_code: "116001",
    address: "辽宁省大连市中山区人民路55号亚太国际金融中心",
    photo: "+86(0411)39895831",
    fax: "+86(0411)39895834",
    email: "service@dywt.com.cn",
    home_page: "http://www.eyuyan.com",
    other: "祝您一帆风顺，心想事成！",
    depend_libs: ["user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib", "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib", "crypt32.lib", "iphlpapi.lib", "rasapi32.lib"],
    categories: (3, "0000邮件发送\00000HTTP及FTP操作\00000拨号上网\0"),
    commands: EXPORTED_COMMANDS,
    constants: constants::CONSTANTS,
    data_types: EXPORTED_TYPES,
    on_notify: internet_on_notify,
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::sync::atomic::{AtomicI32, AtomicI64, Ordering};
    use std::sync::{Arc, Condvar, Mutex, OnceLock};

    use edk::abi::*;

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    struct MockTask {
        done: bool,
        text: Option<String>,
        bin: Option<Vec<u8>>,
        i64_val: Option<i64>,
        raw_ptr: Option<usize>,
        err: Option<(i32, String)>,
        cbs: Vec<(PfnTaskCompleteCb, usize)>,
    }

    static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
    static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
    static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(100);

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
                    text: None,
                    bin: None,
                    i64_val: None,
                    raw_ptr: None,
                    err: None,
                    cbs: Vec::new(),
                },
            );
        tid
    }

    unsafe extern "C" fn mock_retain_task(_tid: i64) {}
    unsafe extern "C" fn mock_cancel_task(_tid: i64) {}
    unsafe extern "C" fn mock_is_done(tid: i64) -> Bool {
        let map = MOCK_TASKS.get_or_init(|| Mutex::new(HashMap::new())).lock().unwrap();
        if map.get(&tid).map(|t| t.done).unwrap_or(false) { 1 } else { 0 }
    }
    unsafe extern "C" fn mock_complete_mdata(tid: i64, val: *const MDataInf) {
        let p = if val.is_null() {
            0usize
        } else {
            (*val).value.compound_data as usize
        };
        finish_mock_task(tid, |t| t.raw_ptr = Some(p));
    }

    fn finish_mock_task(tid: i64, f: impl FnOnce(&mut MockTask)) {
        let cbs = {
            let mut map = MOCK_TASKS
                .get_or_init(|| Mutex::new(HashMap::new()))
                .lock()
                .unwrap();
            if let Some(t) = map.get_mut(&tid) {
                t.done = true;
                f(t);
                core::mem::take(&mut t.cbs)
            } else {
                Vec::new()
            }
        };
        MOCK_TASK_COND.get_or_init(Condvar::new).notify_all();
        for (cb, u) in cbs {
            unsafe { cb(tid, u as *mut c_void) };
        }
    }

    unsafe extern "C" fn mock_complete_text(tid: i64, utf8: *const u8, len: usize) {
        let s = if utf8.is_null() {
            String::new()
        } else {
            let slice = core::slice::from_raw_parts(utf8, len);
            String::from_utf8_lossy(slice).into_owned()
        };
        finish_mock_task(tid, |t| t.text = Some(s));
    }

    unsafe extern "C" fn mock_complete_bin(tid: i64, d: *const u8, l: usize) {
        let v = if d.is_null() || l == 0 {
            Vec::new()
        } else {
            core::slice::from_raw_parts(d, l).to_vec()
        };
        finish_mock_task(tid, |t| t.bin = Some(v));
    }

    unsafe extern "C" fn mock_complete_i64(tid: i64, v: i64) {
        finish_mock_task(tid, |t| t.i64_val = Some(v));
    }

    unsafe extern "C" fn mock_try_poll_coro(
        _tid: i64,
        _r: PfnCoroResume,
        _h: *mut c_void,
        _o: *mut MDataInf,
    ) -> Bool {
        0
    }

    unsafe extern "C" fn mock_take_result(tid: i64, out: *mut MDataInf) -> Bool {
        let map = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap();
        let Some(t) = map.get(&tid) else {
            return 0;
        };
        if !t.done {
            return 0;
        }
        if !out.is_null() {
            if let Some(s) = &t.text {
                (*out).dt_data_type = SDT_TEXT;
                (*out).value.text_ptr = edk::host::clone_text(s);
            } else if let Some(b) = &t.bin {
                (*out).dt_data_type = SDT_BIN;
                (*out).value.bin_ptr = edk::host::clone_bin(b);
            } else if let Some(n) = t.i64_val {
                (*out).dt_data_type = SDT_INT64;
                (*out).value.int64_val = n;
            }
        }
        1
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
    unsafe extern "C" fn mock_join_all(_ids: *const i64, _n: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_on_complete(
        tid: i64,
        cb: PfnTaskCompleteCb,
        user: *mut c_void,
    ) -> Bool {
        let mut map = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap();
        let Some(t) = map.get_mut(&tid) else {
            return 1;
        };
        if t.done {
            1
        } else {
            t.cbs.push((cb, user as usize));
            0
        }
    }
    unsafe extern "C" fn mock_release_task(tid: i64) {
        let _ = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap()
            .remove(&tid);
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
        finish_mock_task(tid, |t| t.err = Some((code, msg)));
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
    unsafe extern "C" fn mock_take_error(tid: i64, out_err: *mut edk::abi::ErrorInfoData) -> Bool {
        let map = MOCK_TASKS
            .get_or_init(|| Mutex::new(HashMap::new()))
            .lock()
            .unwrap();
        let Some(t) = map.get(&tid) else {
            return 0;
        };
        let Some((code, msg)) = &t.err else {
            return 0;
        };
        if !out_err.is_null() {
            (*out_err).code = *code;
            (*out_err).msg = edk::host::clone_text(msg);
            (*out_err).source = core::ptr::null_mut();
            (*out_err).trace = core::ptr::null_mut();
        }
        1
    }
    unsafe extern "C" fn mock_join_all_timeout(_ids: *const i64, _c: i32, _t: i32) -> i64 {
        0
    }
    unsafe extern "C" fn mock_spawn_blocking_fallible(
        _f: edk::abi::PfnBlockingFallibleThunk,
        _e: *mut c_void,
    ) -> i64 {
        0
    }

    static MOCK_ASYNC_VTABLE: AsyncVTable = AsyncVTable {
        abi_version: ASYNC_ABI_VERSION,
        struct_size: core::mem::size_of::<AsyncVTable>() as u32,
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

    fn wait_mock_task_text(tid: i64) -> String {
        let map = MOCK_TASKS.get().unwrap();
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = map.lock().unwrap();
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            g = cond.wait(g).unwrap();
        }
        g.get(&tid).and_then(|t| t.text.clone()).unwrap_or_default()
    }

    fn wait_mock_task_bin_or_err(tid: i64) -> Result<Vec<u8>, (i32, String)> {
        let map = MOCK_TASKS.get().unwrap();
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = map.lock().unwrap();
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            g = cond.wait(g).unwrap();
        }
        let Some(t) = g.get(&tid) else {
            return Err((-1, "missing task".to_string()));
        };
        if let Some((code, msg)) = &t.err {
            return Err((*code, msg.clone()));
        }
        Ok(t.bin.clone().unwrap_or_default())
    }

    #[test]
    fn verify_commands_tsv_and_abi_metadata() {
        let info = unsafe { &*edk_lib_info() };
        let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
        assert_eq!(guid, "707ca37322474f6ca841f0e224f4b620");
        assert_eq!(info.data_type_count, 16);
        assert_eq!(info.cmd_count, 341);
        assert_eq!(info.cmd_count, commands::COMMANDS.len() as i32);

        // Verify original internet.fne slots 0 and 24 are untouched
        let sym0 = unsafe { CStr::from_ptr(commands::COMMANDS[0].symbol).to_str().unwrap() };
        assert_eq!(sym0, "internet_fnConnectSmtpServer");
        let sym24 = unsafe { CStr::from_ptr(commands::COMMANDS[24].symbol).to_str().unwrap() };
        assert_eq!(sym24, "internet_fnRasHangUp");

        // Verify slot 92 (25 + 67) is `_路由运行` (compiler ABI invariant!)
        let sym92 = unsafe { CStr::from_ptr(commands::COMMANDS[92].symbol).to_str().unwrap() };
        assert_eq!(sym92, "internet_fnRouteOp");

        // Verify slot 320 is `_gRPC钩子注册` and matches GRPC_HOOK_CMD_SLOT!
        let hook_slot = commands::GRPC_HOOK_CMD_SLOT as usize;
        assert_eq!(hook_slot, 320);
        let sym_hook = unsafe { CStr::from_ptr(commands::COMMANDS[hook_slot].symbol).to_str().unwrap() };
        assert_eq!(sym_hook, "internet_fnGrpcHookRegister");

        // Verify v3.2 appended slots 321..=324 strictly at end of table
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[321].symbol).to_str().unwrap() },
            "internet_fnHttpServerGenOpenApiJson"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[322].symbol).to_str().unwrap() },
            "internet_fnHttpServerMountOpenApiDocs"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[323].symbol).to_str().unwrap() },
            "internet_fnHttpServerEnableRedisSession"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[324].symbol).to_str().unwrap() },
            "internet_fnHttpServerEnableRedisRateLimit"
        );
        // Verify v3.2.1 appended slots 325..=340 strictly at end of table
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[325].symbol).to_str().unwrap() },
            "internet_fnHttpClientAsyncRequestResponse"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[326].symbol).to_str().unwrap() },
            "internet_fnWsClientSetAutoHeartbeat"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[327].symbol).to_str().unwrap() },
            "internet_fnHttpClientRespCtor"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[339].symbol).to_str().unwrap() },
            "internet_fnHttpClientRespGetError"
        );
        assert_eq!(
            unsafe { CStr::from_ptr(commands::COMMANDS[340].symbol).to_str().unwrap() },
            "internet_fnHttpClientRequestResponse"
        );

        // Verify every data type's cmds_index stays within 25..320 and starts with ctor/dtor/copy
        for dt in &types::TYPES {
            let slice = unsafe { core::slice::from_raw_parts(dt.cmds_index, dt.cmd_count as usize) };
            assert!(slice.len() >= 3);
            for &idx in slice {
                assert!(
                    (25..(commands::COMMANDS.len() as i32)).contains(&idx),
                    "invalid member slot {idx}"
                );
            }
        }

        // Verify `commands.tsv` matches every single command symbol 1-to-1 for staticlib isolation!
        let tsv_path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
        let tsv = std::fs::read_to_string(&tsv_path).expect("read commands.tsv");
        let rows: Vec<Vec<&str>> = tsv
            .lines()
            .skip(1)
            .filter(|l| !l.trim().is_empty())
            .map(|l| l.split('\t').collect())
            .collect();
        assert_eq!(
            rows.len(),
            commands::COMMANDS.len(),
            "commands.tsv row count mismatch"
        );
        for (idx, cmd) in commands::COMMANDS.iter().enumerate() {
            let expected_sym = unsafe { CStr::from_ptr(cmd.symbol).to_str().unwrap() };
            assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
            assert_eq!(rows[idx][3], expected_sym, "symbol mismatch at slot {idx}");
        }
    }

    #[test]
    fn http_v2_full_stack_https_h2_cors_gzip_session_multipart_static_sse_middleware() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        runtime::clear_auto_routes_for_test();

        // 1. Register auto-middleware blocking /api/secret without X-Auth: pass
        extern "C" fn auth_mw_thunk(ctx_id: i64) -> i64 {
            if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
                if req.get_header("X-Auth") != "pass" {
                    resp.state.lock().unwrap().status = 401;
                    resp.write_json("{\"code\":401,\"msg\":\"unauthorized\"}");
                    resp.mark_aborted();
                }
            }
            0
        }
        runtime::register_auto_middleware("/api/secret", auth_mw_thunk, false, "api");

        // 2. Async route handler
        extern "C" fn async_user_thunk(ctx_id: i64) -> i64 {
            let (req, _resp) = runtime::get_http_ctx(ctx_id).unwrap();
            let id = req.path_params.get("id").cloned().unwrap_or_default();
            let detail = req.query_params.get("detail").cloned().unwrap_or_default();
            let token = req.get_header("X-Token");
            let tid = unsafe { mock_create_task() };
            runtime::tokio_rt().spawn(async move {
                tokio::time::sleep(std::time::Duration::from_millis(10)).await;
                let payload = format!("{{\"id\":\"{id}\",\"detail\":\"{detail}\",\"token\":\"{token}\"}}");
                unsafe { mock_complete_text(tid, payload.as_ptr(), payload.len()) };
            });
            tid
        }
        runtime::register_auto_route("GET", "/api/user/:id", async_user_thunk, true, "api");
        runtime::register_auto_route("POST", "/api/user/:id", async_user_thunk, true, "api");

        extern "C" fn secret_ok_thunk(ctx_id: i64) -> i64 {
            if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
                resp.write_json(&format!("{{\"proto\":\"{}\",\"ok\":true}}", req.version));
            }
            0
        }
        runtime::register_auto_route("GET", "/api/secret/data", secret_ok_thunk, false, "api");

        // 3. Session route
        extern "C" fn sess_set_thunk(ctx_id: i64) -> i64 {
            if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
                let u = req.query_params.get("u").cloned().unwrap_or_default();
                req.set_session("user", &u);
                resp.write_text("saved", "");
            }
            0
        }
        extern "C" fn sess_get_thunk(ctx_id: i64) -> i64 {
            if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
                let u = req.get_session("user").unwrap_or_default();
                resp.write_text(&u, "");
            }
            0
        }
        runtime::register_auto_route("GET", "/sess/set", sess_set_thunk, false, "api");
        runtime::register_auto_route("GET", "/sess/get", sess_get_thunk, false, "api");

        // 4. Multipart upload route
        extern "C" fn upload_thunk(ctx_id: i64) -> i64 {
            if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
                let note = req.form_params.get("note").cloned().unwrap_or_default();
                let f = &req.files[0];
                let content = String::from_utf8_lossy(&f.data);
                resp.write_text(&format!("{}|{}|{}", f.file_name, note, content), "");
            }
            0
        }
        runtime::register_auto_route("POST", "/upload", upload_thunk, false, "api");

        // 5. Large Gzip route
        extern "C" fn big_thunk(ctx_id: i64) -> i64 {
            if let Some((_, resp)) = runtime::get_http_ctx(ctx_id) {
                let big = "OpenEasyCore-enet-v2-".repeat(200);
                resp.write_text(&big, "text/plain; charset=utf-8");
            }
            0
        }
        runtime::register_auto_route("GET", "/big", big_thunk, false, "api");

        // 6. Live SSE route
        extern "C" fn sse_thunk(ctx_id: i64) -> i64 {
            if let Some((_, resp)) = runtime::get_http_ctx(ctx_id) {
                resp.start_sse();
                resp.send_sse_event("chunk-1", "token", "1");
                std::thread::sleep(std::time::Duration::from_millis(10));
                resp.send_sse_event("chunk-2", "token", "2");
                resp.end_sse();
            }
            0
        }
        runtime::register_auto_route("GET", "/sse", sse_thunk, false, "api");

        // Prepare temp directory for static files, cert PEM, and upload test
        let tmp_dir = std::env::temp_dir().join(format!("enet_v2_test_{}", std::process::id()));
        let _ = std::fs::create_dir_all(&tmp_dir);
        let static_file = tmp_dir.join("hello.txt");
        std::fs::write(&static_file, "0123456789ABCDEF").unwrap();
        let cert_path = tmp_dir.join("cert.pem");
        let key_path = tmp_dir.join("key.pem");
        http_server::generate_self_signed_cert(
            "localhost,127.0.0.1",
            cert_path.to_str().unwrap(),
            key_path.to_str().unwrap(),
        )
        .expect("gen self-signed cert");

        // Start HTTPS (TLS 1.3 + HTTP/2 ALPN!) server with CORS + Session + Gzip + StaticDir!
        let srv = Arc::new(http_server::HttpServerInner::new());
        srv.enable_cors("*", "", "", false);
        srv.enable_session("ESID", 3600);
        srv.enable_gzip(true, 128);
        assert!(srv.mount_static_dir("/static", tmp_dir.to_str().unwrap(), "index.html"));
        assert!(srv.start_https(
            0,
            cert_path.to_str().unwrap(),
            key_path.to_str().unwrap(),
            "127.0.0.1",
            true
        ));
        let port = srv.port();
        let base = format!("https://127.0.0.1:{port}");

        let cli = Arc::new(http_client::HttpClientInner::new());
        cli.set_insecure_tls(true);

        // A. Async route over HTTPS + HTTP/2!
        let body = cli.request_sync("GET", &format!("{base}/api/user/42?detail=true"), "", "", "X-Token: t99");
        assert_eq!(cli.last_status(), 200);
        assert_eq!(cli.last_protocol(), "HTTP/2.0");
        assert_eq!(cli.last_header("access-control-allow-origin"), "*");
        assert_eq!(body, "{\"id\":\"42\",\"detail\":\"true\",\"token\":\"t99\"}");

        // B. Async non-blocking client call
        let tid = cli.request_async("POST", &format!("{base}/api/user/7?detail=1"), "", "", "X-Token: a7");
        assert_eq!(wait_mock_task_text(tid), "{\"id\":\"7\",\"detail\":\"1\",\"token\":\"a7\"}");

        // C. Auto-Middleware blocking & passing
        let denied = cli.request_sync("GET", &format!("{base}/api/secret/data"), "", "", "");
        assert_eq!(cli.last_status(), 401);
        assert!(denied.contains("unauthorized"));
        let allowed = cli.request_sync("GET", &format!("{base}/api/secret/data"), "", "", "X-Auth: pass");
        assert_eq!(cli.last_status(), 200);
        assert!(allowed.contains("\"proto\":\"HTTP/2.0\""));

        // D. Server Session + Client CookieJar roundtrip
        assert_eq!(cli.request_sync("GET", &format!("{base}/sess/set?u=alice"), "", "", ""), "saved");
        assert_eq!(cli.request_sync("GET", &format!("{base}/sess/get"), "", "", ""), "alice");

        // E. Multipart file upload + server multer parse
        let up_resp = cli.upload_file_sync(
            &format!("{base}/upload"),
            "file",
            static_file.to_str().unwrap(),
            "{\"note\":\"demo\"}",
            "",
        );
        assert_eq!(cli.last_status(), 200);
        assert_eq!(up_resp, "hello.txt|demo|0123456789ABCDEF");

        // F. Static directory + ETag 304 + Range 206 + streaming download
        let full = cli.request_sync("GET", &format!("{base}/static/hello.txt"), "", "", "");
        assert_eq!(cli.last_status(), 200);
        assert_eq!(full, "0123456789ABCDEF");
        let etag = cli.last_header("etag");
        assert!(!etag.is_empty());
        let _ = cli.request_sync("GET", &format!("{base}/static/hello.txt"), "", "", &format!("If-None-Match: {etag}"));
        assert_eq!(cli.last_status(), 304);
        let partial = cli.request_sync("GET", &format!("{base}/static/hello.txt"), "", "", "Range: bytes=4-9");
        assert_eq!(cli.last_status(), 206);
        assert_eq!(partial, "456789");

        let dl_path = tmp_dir.join("downloaded.txt");
        assert!(cli.download_file_sync(&format!("{base}/static/hello.txt"), dl_path.to_str().unwrap(), ""));
        assert_eq!(std::fs::read_to_string(&dl_path).unwrap(), "0123456789ABCDEF");

        // G. Gzip transparent compression + reqwest auto-decompression
        let big = cli.request_sync("GET", &format!("{base}/big"), "", "", "");
        assert_eq!(big, "OpenEasyCore-enet-v2-".repeat(200));

        // H. Live SSE streaming
        let sse = cli.request_sync("GET", &format!("{base}/sse"), "", "", "");
        assert_eq!(cli.last_status(), 200);
        assert!(sse.contains("id: 1\nevent: token\ndata: chunk-1\n\n"));
        assert!(sse.contains("id: 2\nevent: token\ndata: chunk-2\n\n"));

        // I. Per-IP Rate Limiter -> 429
        srv.enable_rate_limit(1.0, 1.0);
        let _ = cli.request_sync("GET", &format!("{base}/big"), "", "", "");
        let _ = cli.request_sync("GET", &format!("{base}/big"), "", "", "");
        assert_eq!(cli.last_status(), 429);

        srv.graceful_stop(1000);
        let _ = std::fs::remove_dir_all(&tmp_dir);
    }

    #[test]
    fn ws_server_and_client_full_duplex_and_channels() {
        assert_eq!(
            ws_server::compute_ws_accept("dGhlIHNhbXBsZSBub25jZQ=="),
            "s3pPLMBiTxaQ9kYGzzhZRbK+xOo="
        );

        static LAST_CID: AtomicI64 = AtomicI64::new(0);
        static LAST_SRV: OnceLock<Mutex<Option<Arc<ws_server::WsServerInner>>>> = OnceLock::new();

        extern "system" fn ws_cb(kind: i32, cid: i64, text_ptr: *const c_char) {
            LAST_CID.store(cid, Ordering::SeqCst);
            let msg = if text_ptr.is_null() {
                String::new()
            } else {
                unsafe { CStr::from_ptr(text_ptr).to_string_lossy().into_owned() }
            };
            if let Some(srv) = LAST_SRV.get().and_then(|m| m.lock().unwrap().clone()) {
                if kind == 1 {
                    srv.join_channel(cid, "room1");
                } else if kind == 2 {
                    srv.broadcast_channel("room1", &format!("echo:{msg}"));
                }
            }
        }

        let srv = Arc::new(ws_server::WsServerInner::new());
        *LAST_SRV.get_or_init(|| Mutex::new(None)).lock().unwrap() = Some(Arc::clone(&srv));
        assert!(srv.start(0, Some(ws_cb), "127.0.0.1"));
        let port = srv.port();

        let cli = Arc::new(ws_client::WsClientInner::new());
        assert!(cli.connect_sync(&format!("ws://127.0.0.1:{port}"), "", 5000));
        assert!(cli.is_connected());
        assert!(cli.send_text("hello-ws"));
        assert_eq!(cli.recv_text_sync(3000), "echo:hello-ws");
        assert_eq!(srv.client_count(), 1);
        assert_eq!(srv.channel_count("room1"), 1);

        let cid = LAST_CID.load(Ordering::SeqCst);
        assert!(srv.send_bin(cid, &[1, 2, 3, 4]));
        assert_eq!(cli.recv_bin_sync(3000), vec![1, 2, 3, 4]);

        cli.close();
        srv.stop();
    }

    #[test]
    fn cache_cron_crypto_html_end_to_end() {
        // 1. MemoryCache
        let cache = cache::MemoryCacheInner::new();
        cache.set_text("k1", "v1", 60);
        assert_eq!(cache.get_text("k1").as_deref(), Some("v1"));
        assert_eq!(cache.incr("counter", 5, 60), 5);
        assert_eq!(cache.incr("counter", 3, 60), 8);
        assert!(cache.ttl("counter") > 0);
        cache.set_json("j1", "{\"a\":1}", 60);
        assert_eq!(cache.get_json("j1").as_deref(), Some("{\"a\":1}"));

        // 2. CronScheduler (5-field + interval)
        static CRON_HITS: AtomicI32 = AtomicI32::new(0);
        extern "system" fn on_tick(_name_ptr: *const c_char) {
            CRON_HITS.fetch_add(1, Ordering::SeqCst);
        }
        let sched = Arc::new(cron_sched::CronSchedulerInner::new());
        assert!(sched.add_cron_job("daily", "0 3 * * *", on_tick));
        assert!(sched.add_interval_job("fast", 25, on_tick, true));
        assert_eq!(sched.job_count(), 2);
        assert!(sched.start());
        for _ in 0..50 {
            if CRON_HITS.load(Ordering::SeqCst) >= 2 {
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
        sched.stop();
        assert!(CRON_HITS.load(Ordering::SeqCst) >= 2);

        // 3. NetCrypto (Hash + HMAC + AES-GCM + AES-CBC + RSA + JWT HS256/RS256 + Base64/URL/UUID)
        let cr = crypto::NetCryptoInner::new();
        assert_eq!(cr.md5(b"hello"), "5d41402abc4b2a76b9719d911017c592");
        assert_eq!(
            cr.sha256(b"hello"),
            "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"
        );
        assert_eq!(cr.hmac_sha256(b"msg", b"key").len(), 64);

        let gcm = cr.aes_gcm_encrypt(b"secret-payload", b"my-key", b"aad1");
        assert_eq!(cr.aes_gcm_decrypt(&gcm, b"my-key", b"aad1").unwrap(), b"secret-payload");
        assert!(cr.aes_gcm_decrypt(&gcm, b"wrong-key", b"aad1").is_none());

        let cbc = cr.aes_cbc_encrypt(b"cbc-payload", b"my-key", b"");
        assert_eq!(cr.aes_cbc_decrypt(&cbc, b"my-key", b"").unwrap(), b"cbc-payload");

        let (pub_pem, priv_pem) = cr.generate_rsa_keypair(1024).unwrap();
        let rsa_ct = cr.rsa_encrypt(b"rsa-msg", &pub_pem);
        assert_eq!(cr.rsa_decrypt(&rsa_ct, &priv_pem).unwrap(), b"rsa-msg");
        let sig = cr.rsa_sign(b"sign-me", &priv_pem);
        assert!(cr.rsa_verify(b"sign-me", &sig, &pub_pem));
        assert!(!cr.rsa_verify(b"tampered", &sig, &pub_pem));

        let jwt_hs = cr.jwt_sign("{\"uid\":42,\"role\":\"admin\"}", "super-secret", 300, "HS256");
        let claims_hs = cr.jwt_verify(&jwt_hs, "super-secret", "HS256").unwrap();
        assert!(claims_hs.contains("\"uid\":42"));
        assert!(cr.jwt_verify(&jwt_hs, "bad-secret", "HS256").is_none());

        let jwt_rs = cr.jwt_sign("{\"uid\":99}", &priv_pem, 300, "RS256");
        let claims_rs = cr.jwt_verify(&jwt_rs, &pub_pem, "RS256").unwrap();
        assert!(claims_rs.contains("\"uid\":99"));

        assert_eq!(cr.url_decode(&cr.url_encode("易语言/enet v2")), "易语言/enet v2");
        assert_eq!(cr.uuid_v4().len(), 36);

        // 4. HtmlParser (HTML5 + CSS3 + Regex)
        let hp = html_parser::HtmlParserInner::new();
        hp.parse("<html><body><h1 class='title'>你好世界</h1><ul><li><a href='/a'>A</a></li><li><a href='/b'>B</a></li></ul></body></html>");
        assert_eq!(hp.select_text("h1.title"), "你好世界");
        assert_eq!(hp.select_count("ul > li"), 2);
        assert_eq!(hp.select_all_text_json("ul > li > a"), "[\"A\",\"B\"]");
        assert_eq!(hp.select_all_attr_json("a", "href"), "[\"/a\",\"/b\"]");
        assert_eq!(hp.regex_extract_json("href='([^']+)'", None), "[\"/a\",\"/b\"]");
    }

    #[test]
    fn legacy_http_smtp_ftp_ras_end_to_end() {
        use std::io::{BufRead, BufReader, Read, Write};
        use std::net::TcpListener;

        edk::host::set_notify_sys(Some(mock_notify_sys));

        // 1. 原版 HTTP读文件 + 置代理服务器 (slots 6, 7)
        let http_listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let http_port = http_listener.local_addr().unwrap().port();
        let http_thread = std::thread::spawn(move || {
            for _ in 0..2 {
                if let Ok((mut s, _)) = http_listener.accept() {
                    let mut buf = [0u8; 512];
                    let _ = s.read(&mut buf);
                    let body = "你好 HTTP读文件".as_bytes();
                    let resp = format!(
                        "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                        body.len()
                    );
                    let _ = s.write_all(resp.as_bytes());
                    let _ = s.write_all(body);
                    let _ = s.flush();
                }
            }
        });
        legacy::set_proxy_name(None, None, None);
        let b1 = legacy::get_http_file(&format!("http://127.0.0.1:{http_port}/hello.txt"));
        assert_eq!(b1, "你好 HTTP读文件".as_bytes());
        let b2 = legacy::get_http_file(&format!("127.0.0.1:{http_port}/no_scheme.txt"));
        assert_eq!(b2, "你好 HTTP读文件".as_bytes());
        let _ = http_thread.join();

        // 2. 原版 SMTP 发信流程 (slots 0..=5): AUTH LOGIN + 友好地址(全角〈〉) + 文件附件 + 数据附件
        let smtp_listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let smtp_port = smtp_listener.local_addr().unwrap().port();
        let smtp_captured = Arc::new(Mutex::new(Vec::<String>::new()));
        let smtp_cap_clone = Arc::clone(&smtp_captured);
        let smtp_thread = std::thread::spawn(move || {
            let (stream, _) = smtp_listener.accept().unwrap();
            let mut writer = stream.try_clone().unwrap();
            let mut reader = BufReader::new(stream);
            let _ = writer.write_all(b"220 mock-smtp ready\r\n");
            let mut line = String::new();
            let mut auth_step = 0u8;
            let mut in_data = false;
            let mut data_buf = String::new();
            loop {
                line.clear();
                if reader.read_line(&mut line).unwrap_or(0) == 0 {
                    break;
                }
                let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
                if in_data {
                    if trimmed == "." {
                        in_data = false;
                        smtp_cap_clone.lock().unwrap().push(format!("DATA_BODY:{data_buf}"));
                        let _ = writer.write_all(b"250 OK queued\r\n");
                    } else {
                        data_buf.push_str(trimmed);
                        data_buf.push('\n');
                    }
                    continue;
                }
                smtp_cap_clone.lock().unwrap().push(trimmed.to_string());
                if auth_step == 1 {
                    auth_step = 2;
                    let _ = writer.write_all(b"334 UGFzc3dvcmQ6\r\n");
                } else if auth_step == 2 {
                    auth_step = 0;
                    let _ = writer.write_all(b"235 Auth OK\r\n");
                } else if trimmed.starts_with("EHLO") {
                    let _ = writer.write_all(b"250-mock-smtp\r\n250 AUTH LOGIN PLAIN\r\n");
                } else if trimmed == "AUTH LOGIN" {
                    auth_step = 1;
                    let _ = writer.write_all(b"334 VXNlcm5hbWU6\r\n");
                } else if trimmed.starts_with("MAIL FROM:") || trimmed.starts_with("RCPT TO:") {
                    let _ = writer.write_all(b"250 OK\r\n");
                } else if trimmed == "DATA" {
                    in_data = true;
                    let _ = writer.write_all(b"354 End data with .\r\n");
                } else if trimmed == "QUIT" {
                    let _ = writer.write_all(b"221 Bye\r\n");
                    break;
                } else {
                    let _ = writer.write_all(b"250 OK\r\n");
                }
            }
        });

        assert!(legacy::connect_smtp_server(
            "127.0.0.1",
            Some(smtp_port as i32),
            Some("sender@test.local"),
            Some("secret123"),
            Some(5000),
        ));
        let tmp_att = std::env::temp_dir().join("internet_v3_smtp_att.txt");
        std::fs::write(&tmp_att, b"file-attachment-body").unwrap();
        assert!(legacy::attach_file(tmp_att.to_str().unwrap()));
        assert!(legacy::attach_data(b"mem-attachment-body", "note.bin"));
        let mail_err = legacy::send_mail(
            "测试主题",
            "你好，这是邮件正文",
            "客服〈a@test.local〉;b@test.local",
            Some("cc@test.local"),
            Some("bcc@test.local"),
            "发件人〈sender@test.local〉",
            None,
        );
        assert_eq!(mail_err, "", "send_mail should succeed with empty error string");
        legacy::empty_attachment();
        legacy::disconnect_smtp_server();
        let _ = std::fs::remove_file(&tmp_att);
        let _ = smtp_thread.join();

        let cap = smtp_captured.lock().unwrap();
        assert!(cap.iter().any(|l| l == "MAIL FROM:<sender@test.local>"));
        assert!(cap.iter().any(|l| l == "RCPT TO:<a@test.local>"));
        assert!(cap.iter().any(|l| l == "RCPT TO:<b@test.local>"));
        assert!(cap.iter().any(|l| l == "RCPT TO:<cc@test.local>"));
        assert!(cap.iter().any(|l| l == "RCPT TO:<bcc@test.local>"));
        let body_entry = cap.iter().find(|l| l.starts_with("DATA_BODY:")).unwrap();
        assert!(body_entry.contains("multipart/mixed"));
        assert!(body_entry.contains("note.bin"));
        assert!(body_entry.contains("internet_v3_smtp_att.txt"));

        // 3. 原版 FTP 全链路 (slots 8..=18): 连接/目录/上传/列表(4数组出参)/下载/改名/删文件/删目录/断开
        let ftp_listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let ftp_port = ftp_listener.local_addr().unwrap().port();
        let ftp_thread = std::thread::spawn(move || {
            let (stream, _) = ftp_listener.accept().unwrap();
            let mut writer = stream.try_clone().unwrap();
            let mut reader = BufReader::new(stream);
            let _ = writer.write_all(b"220 mock-ftp ready\r\n");
            let mut cwd = "/".to_string();
            let mut files: HashMap<String, Vec<u8>> = HashMap::new();
            let mut rename_from = String::new();
            let mut data_listener: Option<TcpListener> = None;
            let mut line = String::new();
            loop {
                line.clear();
                if reader.read_line(&mut line).unwrap_or(0) == 0 {
                    break;
                }
                let trimmed = line.trim_end_matches(&['\r', '\n'][..]);
                let (verb, arg) = match trimmed.split_once(' ') {
                    Some((v, a)) => (v.to_ascii_uppercase(), a.trim().to_string()),
                    None => (trimmed.to_ascii_uppercase(), String::new()),
                };
                match verb.as_str() {
                    "USER" => {
                        let _ = writer.write_all(b"331 Password required\r\n");
                    }
                    "PASS" => {
                        let _ = writer.write_all(b"230 Logged in\r\n");
                    }
                    "TYPE" => {
                        let _ = writer.write_all(b"200 Type set\r\n");
                    }
                    "PWD" => {
                        let _ = writer.write_all(format!("257 \"{cwd}\" is current dir\r\n").as_bytes());
                    }
                    "MKD" => {
                        let _ = writer.write_all(format!("257 \"{arg}\" created\r\n").as_bytes());
                    }
                    "CWD" => {
                        cwd = if arg.starts_with('/') { arg } else { format!("/{arg}") };
                        let _ = writer.write_all(b"250 CWD OK\r\n");
                    }
                    "RMD" => {
                        let _ = writer.write_all(b"250 RMD OK\r\n");
                    }
                    "PASV" => {
                        let dl = TcpListener::bind("127.0.0.1:0").unwrap();
                        let p = dl.local_addr().unwrap().port();
                        data_listener = Some(dl);
                        let _ = writer.write_all(
                            format!("227 Entering Passive Mode (127,0,0,1,{},{})\r\n", p >> 8, p & 0xFF)
                                .as_bytes(),
                        );
                    }
                    "STOR" => {
                        let _ = writer.write_all(b"150 Opening data\r\n");
                        if let Some(dl) = data_listener.take() {
                            let (mut ds, _) = dl.accept().unwrap();
                            let mut buf = Vec::new();
                            let _ = ds.read_to_end(&mut buf);
                            files.insert(arg, buf);
                        }
                        let _ = writer.write_all(b"226 Transfer complete\r\n");
                    }
                    "RETR" => {
                        let _ = writer.write_all(b"150 Opening data\r\n");
                        if let Some(dl) = data_listener.take() {
                            let (mut ds, _) = dl.accept().unwrap();
                            if let Some(data) = files.get(&arg) {
                                let _ = ds.write_all(data);
                            }
                        }
                        let _ = writer.write_all(b"226 Transfer complete\r\n");
                    }
                    "LIST" => {
                        let _ = writer.write_all(b"150 Listing\r\n");
                        if let Some(dl) = data_listener.take() {
                            let (mut ds, _) = dl.accept().unwrap();
                            let _ = ds.write_all(b"drwxr-xr-x 2 root root 4096 Dec 11 12:00 sub\r\n");
                            for (name, data) in &files {
                                let _ = ds.write_all(
                                    format!("-rw-r--r-- 1 root root {} Dec 11 12:00 {}\r\n", data.len(), name)
                                        .as_bytes(),
                                );
                            }
                        }
                        let _ = writer.write_all(b"226 List done\r\n");
                    }
                    "RNFR" => {
                        rename_from = arg;
                        let _ = writer.write_all(b"350 Ready for RNTO\r\n");
                    }
                    "RNTO" => {
                        if let Some(v) = files.remove(&rename_from) {
                            files.insert(arg, v);
                        }
                        let _ = writer.write_all(b"250 Renamed\r\n");
                    }
                    "DELE" => {
                        files.remove(&arg);
                        let _ = writer.write_all(b"250 Deleted\r\n");
                    }
                    "QUIT" => {
                        let _ = writer.write_all(b"221 Bye\r\n");
                        break;
                    }
                    _ => {
                        let _ = writer.write_all(b"500 Unknown\r\n");
                    }
                }
            }
        });

        assert!(legacy::connect_ftp_server(
            "127.0.0.1",
            Some("ftpuser"),
            Some("ftppass"),
            Some(ftp_port as i32),
            Some(true),
        ));
        assert!(legacy::create_ftp_dir("work"));
        assert!(legacy::set_current_ftp_dir("work"));
        assert_eq!(legacy::get_current_ftp_dir(), "/work");

        let up_local = std::env::temp_dir().join("internet_v3_ftp_up.bin");
        let down_local = std::env::temp_dir().join("internet_v3_ftp_down.bin");
        std::fs::write(&up_local, b"hello-ftp-payload-12345").unwrap();
        assert!(legacy::put_ftp_file(up_local.to_str().unwrap(), "demo.bin", Some(false)));

        // 通过原版原始 ABI 槽位 18 (FTP目录列表) 验证 4 个引用数组出参
        unsafe {
            let pat = b"*\0";
            let mut a0 = MDataInf::zeroed();
            a0.dt_data_type = SDT_TEXT;
            a0.value.text_ptr = pat.as_ptr() as *mut c_char;
            let mut a1 = MDataInf::zeroed();
            a1.dt_data_type = SDT_INT;
            a1.value.int_val = 0;

            let mut names_ary: *mut c_void = core::ptr::null_mut();
            let mut attrs_ary: *mut c_void = core::ptr::null_mut();
            let mut sizes_ary: *mut c_void = core::ptr::null_mut();
            let mut times_ary: *mut c_void = core::ptr::null_mut();

            let mut a2 = MDataInf::zeroed();
            a2.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_TEXT;
            a2.value.pp_ary_data = &mut names_ary;
            let mut a3 = MDataInf::zeroed();
            a3.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_INT;
            a3.value.pp_ary_data = &mut attrs_ary;
            let mut a4 = MDataInf::zeroed();
            a4.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_INT;
            a4.value.pp_ary_data = &mut sizes_ary;
            let mut a5 = MDataInf::zeroed();
            a5.dt_data_type = DT_IS_VAR | DT_IS_ARY | SDT_DATE_TIME;
            a5.value.pp_ary_data = &mut times_ary;

            let mut args = [a0, a1, a2, a3, a4, a5];
            let mut ret = MDataInf::zeroed();
            (commands::COMMANDS[18].func)(&mut ret, args.len() as i32, args.as_mut_ptr());
            assert_eq!({ ret.value.int_val }, 2);
            assert!(!names_ary.is_null() && !attrs_ary.is_null() && !sizes_ary.is_null() && !times_ary.is_null());

            let cnt = i32::from_ne_bytes(core::ptr::read_unaligned((names_ary as *const u8).add(4) as *const [u8; 4]));
            assert_eq!(cnt, 2);
            let name_ptrs = (names_ary as *const u8).add(8) as *const *mut c_char;
            let n0 = CStr::from_ptr(*name_ptrs).to_str().unwrap().to_string();
            let n1 = CStr::from_ptr(*name_ptrs.add(1)).to_str().unwrap().to_string();
            assert!(n0 == "sub" || n1 == "sub");
            assert!(n0 == "demo.bin" || n1 == "demo.bin");

            // 释放测试分配的数组
            edk::host::free(*name_ptrs as *mut c_void);
            edk::host::free(*name_ptrs.add(1) as *mut c_void);
            edk::host::free(names_ary);
            edk::host::free(attrs_ary);
            edk::host::free(sizes_ary);
            edk::host::free(times_ary);
        }

        assert!(legacy::get_ftp_file("demo.bin", down_local.to_str().unwrap(), Some(false)));
        assert_eq!(std::fs::read(&down_local).unwrap(), b"hello-ftp-payload-12345");
        assert!(legacy::rename_ftp_file("demo.bin", "demo2.bin"));
        assert!(legacy::delete_ftp_file("demo2.bin"));
        assert!(legacy::remove_ftp_dir("work"));
        legacy::disconnect_ftp_server();
        let _ = std::fs::remove_file(&up_local);
        let _ = std::fs::remove_file(&down_local);
        let _ = ftp_thread.join();

        // 4. 原版 RAS 拨号与在线状态冒烟 (slots 19..=24)
        let cnt = legacy::get_entries_count();
        assert!(cnt >= 0);
        let _ = legacy::get_entry_name(0);
        let _ = legacy::get_user_name(0);
        let _ = legacy::is_online();
        legacy::ras_hang_up();
    }

    #[test]
    fn modern_smtp_client_and_ftp_server_client_concurrent() {
        use std::io::{BufRead, BufReader, Write};
        use std::net::TcpListener;

        edk::host::set_notify_sys(Some(mock_notify_sys));

        // 1. 嵌入式 FTP服务器 + 多实例 FTP客户端 并发操作 + 只读权限校验 + 沙箱防穿越
        let sandbox = std::env::temp_dir().join(format!("easy_ftp_srv_test_{}", uuid::Uuid::new_v4().simple()));
        let srv = Arc::new(ftp_server::FtpServerInner::new());
        assert!(srv.set_root_dir(sandbox.to_str().unwrap()));
        srv.add_user("alice", "pass123", "", true);
        srv.add_user("bob", "readonly", "", false);
        srv.set_allow_anonymous(false, false);
        assert!(srv.start(0, "127.0.0.1"));
        assert!(srv.is_running());
        let port = srv.bound_port();
        assert!(port > 0);

        runtime::tokio_rt().block_on(async {
            let c1 = Arc::new(ftp_client::FtpClientInner::new());
            let c2 = Arc::new(ftp_client::FtpClientInner::new());
            let c_ro = Arc::new(ftp_client::FtpClientInner::new());

            // 两个读写客户端同时在各自目录并发操作（零全局状态冲突）
            let (r1, r2, r3) = tokio::join!(
                async {
                    c1.connect_impl("127.0.0.1".into(), "alice".into(), "pass123".into(), port).await?;
                    assert!(c1.is_connected());
                    c1.simple_cmd_impl("MKD /dir_a".into(), &[257, 250]).await?;
                    c1.simple_cmd_impl("CWD /dir_a".into(), &[250]).await?;
                    assert_eq!(c1.pwd_impl().await?, "/dir_a");
                    c1.upload_bytes_impl(b"payload-A-123".to_vec(), "a.bin".into(), false).await?;
                    assert_eq!(c1.size_impl("a.bin".into()).await?, 13);
                    let got = c1.download_bytes_impl("a.bin".into(), false).await?;
                    assert_eq!(got, b"payload-A-123");
                    let list = c1.list_json_impl("*.bin".into()).await?;
                    assert_eq!(list.as_array().unwrap().len(), 1);
                    assert_eq!(list[0]["name"], "a.bin");
                    c1.rename_impl("a.bin".into(), "a2.bin".into()).await?;
                    c1.simple_cmd_impl("DELE a2.bin".into(), &[250]).await?;
                    c1.disconnect_impl().await;
                    Ok::<(), (i32, String)>(())
                },
                async {
                    c2.connect_impl("127.0.0.1".into(), "alice".into(), "pass123".into(), port).await?;
                    c2.simple_cmd_impl("MKD /dir_b".into(), &[257, 250]).await?;
                    c2.simple_cmd_impl("CWD /dir_b".into(), &[250]).await?;
                    assert_eq!(c2.pwd_impl().await?, "/dir_b");
                    // 尝试路径穿越 ../../ 应被钳制在沙箱根目录内
                    c2.simple_cmd_impl("CWD /../../../../".into(), &[250]).await?;
                    assert_eq!(c2.pwd_impl().await?, "/");
                    c2.upload_bytes_impl(b"payload-B".to_vec(), "dir_b/b.txt".into(), false).await?;
                    let got = c2.download_bytes_impl("dir_b/b.txt".into(), false).await?;
                    assert_eq!(got, b"payload-B");
                    c2.disconnect_impl().await;
                    Ok::<(), (i32, String)>(())
                },
                async {
                    c_ro.connect_impl("127.0.0.1".into(), "bob".into(), "readonly".into(), port).await?;
                    // 只读账号写入必须被拒绝 (550)
                    let wr_res = c_ro.upload_bytes_impl(b"hack".to_vec(), "nope.txt".into(), false).await;
                    assert!(wr_res.is_err());
                    assert_eq!(wr_res.unwrap_err().0, 550);
                    c_ro.disconnect_impl().await;
                    Ok::<(), (i32, String)>(())
                }
            );
            r1.unwrap();
            r2.unwrap();
            r3.unwrap();
        });

        srv.stop();
        let _ = std::fs::remove_dir_all(&sandbox);

        // 2. 多实例 邮件客户端 (SmtpClient) 并发隔离发信（含 HTML 与独立附件）
        let smtp_listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let smtp_port = smtp_listener.local_addr().unwrap().port();
        let received_mails = Arc::new(Mutex::new(Vec::<String>::new()));
        let rec_clone = Arc::clone(&received_mails);
        let smtp_srv = std::thread::spawn(move || {
            let mut handles = Vec::new();
            for _ in 0..2 {
                if let Ok((stream, _)) = smtp_listener.accept() {
                    let rec = Arc::clone(&rec_clone);
                    handles.push(std::thread::spawn(move || {
                        let mut writer = stream.try_clone().unwrap();
                        let mut reader = BufReader::new(stream);
                        let _ = writer.write_all(b"220 concurrent-smtp ready\r\n");
                        let mut line = String::new();
                        let mut in_data = false;
                        let mut data_buf = String::new();
                        loop {
                            line.clear();
                            if reader.read_line(&mut line).unwrap_or(0) == 0 {
                                break;
                            }
                            let t = line.trim_end_matches(&['\r', '\n'][..]);
                            if in_data {
                                if t == "." {
                                    in_data = false;
                                    rec.lock().unwrap().push(data_buf.clone());
                                    data_buf.clear();
                                    let _ = writer.write_all(b"250 OK\r\n");
                                } else {
                                    data_buf.push_str(t);
                                    data_buf.push('\n');
                                }
                                continue;
                            }
                            if t.starts_with("EHLO") {
                                let _ = writer.write_all(b"250-concurrent-smtp\r\n250 SIZE 10485760\r\n");
                            } else if t.starts_with("MAIL FROM:") || t.starts_with("RCPT TO:") {
                                let _ = writer.write_all(b"250 OK\r\n");
                            } else if t == "DATA" {
                                in_data = true;
                                let _ = writer.write_all(b"354 Go ahead\r\n");
                            } else if t == "QUIT" {
                                let _ = writer.write_all(b"221 Bye\r\n");
                                break;
                            } else {
                                let _ = writer.write_all(b"250 OK\r\n");
                            }
                        }
                    }));
                }
            }
            for h in handles {
                let _ = h.join();
            }
        });

        runtime::tokio_rt().block_on(async {
            let m1 = Arc::new(smtp_client::SmtpClientInner::new());
            let m2 = Arc::new(smtp_client::SmtpClientInner::new());
            m1.set_tls_mode(smtp_client::TLS_PLAIN);
            m2.set_tls_mode(smtp_client::TLS_PLAIN);
            assert!(m1.add_attachment_data(b"att-1", "report1.pdf"));
            assert!(m2.add_attachment_data(b"att-2", "invoice2.csv"));

            let (s1, s2) = tokio::join!(
                async {
                    m1.connect_impl("127.0.0.1".into(), smtp_port as i32, String::new(), String::new()).await?;
                    m1.send_impl("报表1".into(), "<h1>HTML正文</h1>".into(), "u1@test.local".into(), "sys@test.local".into(), String::new(), String::new(), String::new(), true).await?;
                    m1.disconnect_impl().await;
                    Ok::<(), (i32, String)>(())
                },
                async {
                    m2.connect_impl("127.0.0.1".into(), smtp_port as i32, String::new(), String::new()).await?;
                    m2.send_impl("账单2".into(), "纯文本正文".into(), "u2@test.local".into(), "sys@test.local".into(), String::new(), String::new(), String::new(), false).await?;
                    m2.disconnect_impl().await;
                    Ok::<(), (i32, String)>(())
                }
            );
            s1.unwrap();
            s2.unwrap();
        });

        let _ = smtp_srv.join();
        let mails = received_mails.lock().unwrap();
        assert_eq!(mails.len(), 2);
        let m_html = mails.iter().find(|m| m.contains("report1.pdf")).unwrap();
        assert!(m_html.contains("text/html"));
        assert!(!m_html.contains("invoice2.csv"), "attachments must be isolated per SmtpClient instance");
        let m_txt = mails.iter().find(|m| m.contains("invoice2.csv")).unwrap();
        assert!(m_txt.contains("text/plain"));
        assert!(!m_txt.contains("report1.pdf"), "attachments must be isolated per SmtpClient instance");
    }

    #[test]
    fn tokio_rt_idempotent_rustls_and_attr_schema_v2() {
        // 1. tokio_rt() 单例幂等（多线程并发重复获取返回同一实例，且可正常调度 Future）
        let rt1 = runtime::tokio_rt();
        let rt2 = runtime::tokio_rt();
        assert!(core::ptr::eq(rt1, rt2));
        let sum = rt1.block_on(async { 19 + 23 });
        assert_eq!(sum, 42);

        // 2. ensure_rustls_provider() 重复调用幂等不 panic
        runtime::ensure_rustls_provider();
        runtime::ensure_rustls_provider();

        // 3. attr_schema_table() 与 NAS_GET_ATTR_SCHEMA 返回合法的 v2 ABI 布局
        let direct_ptr = attr_schema::attr_schema_table();
        assert!(!direct_ptr.is_null());
        let notify_ret = internet_on_notify(NotifyLib::NAS_GET_ATTR_SCHEMA, 0, 0);
        assert_eq!(notify_ret, notify_ptr(direct_ptr));

        unsafe {
            let tbl = &*direct_ptr;
            assert_eq!(tbl.abi_version, ATTR_SCHEMA_ABI_VERSION);
            assert_eq!(tbl.struct_size, core::mem::size_of::<AttrSchemaTable>() as u32);
            assert_eq!(tbl.item_size, core::mem::size_of::<AttrSchemaItem>() as u32);
            assert_eq!(tbl.reserved, 0);
            assert_eq!(tbl.count, 16);
            assert!(!tbl.namespace_utf8.is_null());
            assert!(!tbl.items.is_null());

            let items = core::slice::from_raw_parts(tbl.items, tbl.count as usize);
            // 原有 14 项 HTTP 路由/参数绑定属性保持不变
            for item in &items[..14] {
                assert!(!item.name_utf8.is_null());
                assert_eq!(item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
                assert_eq!(item.hook_flags, 0);
            }

            // 第 15 项（索引 14）：@gRPC服务
            let svc_item = &items[14];
            assert_eq!(CStr::from_ptr(svc_item.name_utf8).to_str().unwrap(), "gRPC服务");
            assert_eq!(CStr::from_ptr(svc_item.alias_utf8).to_str().unwrap(), "grpc_service");
            assert_eq!(svc_item.target_mask, attr_target_mask::ASSEMBLY);
            assert_eq!(svc_item.value_kind, attr_value_kind::STRING);
            assert_eq!(svc_item.flags, attr_schema_flags::REQUIRED);
            assert_eq!(svc_item.hook_cmd_slot, NO_HOOK_CMD_SLOT);
            assert_eq!(svc_item.hook_flags, 0);

            // 第 16 项（索引 15）：@gRPC方法（与 _gRPC钩子注册 实际槽位严格一致）
            let meth_item = &items[15];
            assert_eq!(CStr::from_ptr(meth_item.name_utf8).to_str().unwrap(), "gRPC方法");
            assert_eq!(CStr::from_ptr(meth_item.alias_utf8).to_str().unwrap(), "grpc_method");
            assert_eq!(meth_item.target_mask, attr_target_mask::HANDLER);
            assert_eq!(meth_item.value_kind, attr_value_kind::STRING);
            assert_eq!(
                meth_item.flags,
                attr_schema_flags::REPEATABLE | attr_schema_flags::REQUIRED
            );
            assert_eq!(meth_item.hook_cmd_slot, commands::GRPC_HOOK_CMD_SLOT);
            assert_eq!(
                CStr::from_ptr(commands::COMMANDS[meth_item.hook_cmd_slot as usize].symbol)
                    .to_str()
                    .unwrap(),
                "internet_fnGrpcHookRegister"
            );
            assert_eq!(
                meth_item.hook_flags,
                attr_hook_flags::STARTUP_REGISTER
                    | attr_hook_flags::ALLOW_ASYNC
                    | attr_hook_flags::ALLOW_FALLIBLE
                    | attr_hook_flags::COLLECT_STRUCT
                    | attr_hook_flags::PASS_OWNER_ATTRS
            );
        }
    }

    #[test]
    fn grpc_frame_codec_and_percent_encoding() {
        // 1. 未压缩帧编解码（空载荷 + 二进制载荷）
        let empty_f = grpc::encode_grpc_frame(&[], false).unwrap();
        assert_eq!(empty_f, vec![0, 0, 0, 0, 0]);
        assert_eq!(grpc::decode_grpc_frame(&empty_f).unwrap(), Vec::<u8>::new());

        let payload = b"\x08\x2A\x12\x06hello!";
        let raw_f = grpc::encode_grpc_frame(payload, false).unwrap();
        assert_eq!(raw_f[0], 0);
        assert_eq!(u32::from_be_bytes([raw_f[1], raw_f[2], raw_f[3], raw_f[4]]) as usize, payload.len());
        assert_eq!(grpc::decode_grpc_frame(&raw_f).unwrap(), payload);

        // 2. gzip 压缩帧编解码
        let big = "OpenEasy-gRPC-HTTP2-Native-".repeat(64);
        let gz_f = grpc::encode_grpc_frame(big.as_bytes(), true).unwrap();
        assert_eq!(gz_f[0], 1);
        assert!(gz_f.len() < big.len(), "gzip frame should be smaller than raw payload");
        assert_eq!(grpc::decode_grpc_frame(&gz_f).unwrap(), big.as_bytes());

        // 3. 畸形帧拦截
        assert_eq!(grpc::decode_grpc_frame(&[]).unwrap_err().0, grpc::GRPC_INVALID_ARGUMENT);
        assert_eq!(grpc::decode_grpc_frame(&[0, 0, 0, 1]).unwrap_err().0, grpc::GRPC_INVALID_ARGUMENT);
        assert_eq!(grpc::decode_grpc_frame(&[2, 0, 0, 0, 0]).unwrap_err().0, grpc::GRPC_INTERNAL);
        assert_eq!(
            grpc::decode_grpc_frame(&[0, 0, 0, 0, 10, 1, 2]).unwrap_err().0,
            grpc::GRPC_INVALID_ARGUMENT
        );
        assert_eq!(
            grpc::decode_grpc_frame(&[0, 0, 0, 0, 1, 0xAA, 0xBB]).unwrap_err().0,
            grpc::GRPC_INVALID_ARGUMENT
        );
        assert_eq!(
            grpc::decode_grpc_frame(&[1, 0, 0, 0, 3, 0xFF, 0xFF, 0xFF]).unwrap_err().0,
            grpc::GRPC_INTERNAL
        );
        assert_eq!(
            grpc::decode_grpc_frame_with_encoding(&gz_f, "snappy").unwrap_err().0,
            grpc::GRPC_UNIMPLEMENTED
        );

        // 4. grpc-message percent-encoding 往返（保留字面 `+` 与 UTF-8 中文）
        let msg = "找不到用户 #42 (a+b=100%)";
        let enc = grpc::grpc_percent_encode(msg);
        assert!(enc.is_ascii());
        assert!(enc.contains("%25"));
        assert!(enc.contains('+'));
        assert_eq!(grpc::grpc_percent_decode(&enc), msg);
    }

    #[test]
    fn grpc_h2c_end_to_end_hooks_bytes_struct_async_and_errors() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        grpc::clear_global_grpc_handlers_for_test();

        // ---- 1. 定义带真实 ReflectStructDesc v2 (@字段号) 的请求/响应结构体 ----
        #[repr(C)]
        struct CalcReq {
            a: i32,
            _pad0: u32,
            b: i64,
            label: *mut c_char,
            tags: *mut u8,
            raw: *mut u8,
        }

        #[repr(C)]
        struct CalcResp {
            sum: i64,
            summary: *mut c_char,
            doubled_tags: *mut u8,
            echo_raw: *mut u8,
        }

        static ATTR_TAG_1: [ReflectAttrKv; 1] = [ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"1".as_ptr(),
        }];
        static ATTR_TAG_2: [ReflectAttrKv; 1] = [ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"2".as_ptr(),
        }];
        static ATTR_TAG_5: [ReflectAttrKv; 1] = [ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"5".as_ptr(),
        }];
        static ATTR_TAG_7: [ReflectAttrKv; 1] = [ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"7".as_ptr(),
        }];
        static ATTR_TAG_8: [ReflectAttrKv; 1] = [ReflectAttrKv {
            name_utf8: c"字段号".as_ptr(),
            value_utf8: c"8".as_ptr(),
        }];

        let req_fields = [
            ReflectFieldDesc {
                name_utf8: c"a".as_ptr(),
                json_name_utf8: c"a".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcReq, a) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::INT,
                array_dims: 0,
                reserved: 0,
                attrs: ATTR_TAG_1.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"b".as_ptr(),
                json_name_utf8: c"b".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcReq, b) as u32,
                elem_size: 8,
                flags: 0,
                type_kind: reflect_type::INT64,
                array_dims: 0,
                reserved: 0,
                attrs: ATTR_TAG_2.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"label".as_ptr(),
                json_name_utf8: c"label".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcReq, label) as u32,
                elem_size: core::mem::size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ATTR_TAG_5.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"tags".as_ptr(),
                json_name_utf8: c"tags".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcReq, tags) as u32,
                elem_size: 4,
                flags: reflect_field_flag::IS_ARRAY,
                type_kind: reflect_type::INT,
                array_dims: 1,
                reserved: 0,
                attrs: ATTR_TAG_7.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"raw".as_ptr(),
                json_name_utf8: c"raw".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcReq, raw) as u32,
                elem_size: core::mem::size_of::<*mut u8>() as u32,
                flags: 0,
                type_kind: reflect_type::BIN,
                array_dims: 0,
                reserved: 0,
                attrs: ATTR_TAG_8.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
        ];

        let req_desc = ReflectStructDesc {
            name_utf8: c"CalcReq".as_ptr(),
            fields: req_fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: core::mem::size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0010,
            byte_size: core::mem::size_of::<CalcReq>() as u32,
            field_count: req_fields.len() as u32,
            flags: 0,
            attrs: core::ptr::null(),
            attr_count: 0,
            field_size: core::mem::size_of::<ReflectFieldDesc>() as u32,
        };

        let resp_fields = [
            ReflectFieldDesc {
                name_utf8: c"sum".as_ptr(),
                json_name_utf8: c"sum".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcResp, sum) as u32,
                elem_size: 8,
                flags: 0,
                type_kind: reflect_type::INT64,
                array_dims: 0,
                reserved: 0,
                attrs: ATTR_TAG_1.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"summary".as_ptr(),
                json_name_utf8: c"summary".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcResp, summary) as u32,
                elem_size: core::mem::size_of::<*mut c_char>() as u32,
                flags: 0,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ATTR_TAG_2.as_ptr(),
                attr_count: 1,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"doubled_tags".as_ptr(),
                json_name_utf8: c"doubled_tags".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcResp, doubled_tags) as u32,
                elem_size: 4,
                flags: reflect_field_flag::IS_ARRAY,
                type_kind: reflect_type::INT,
                array_dims: 1,
                reserved: 0,
                attrs: core::ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"echo_raw".as_ptr(),
                json_name_utf8: c"echo_raw".as_ptr(),
                sub_desc: core::ptr::null(),
                offset: core::mem::offset_of!(CalcResp, echo_raw) as u32,
                elem_size: core::mem::size_of::<*mut u8>() as u32,
                flags: 0,
                type_kind: reflect_type::BIN,
                array_dims: 0,
                reserved: 0,
                attrs: core::ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
        ];

        let resp_desc = ReflectStructDesc {
            name_utf8: c"CalcResp".as_ptr(),
            fields: resp_fields.as_ptr(),
            new_fn: None,
            release_fn: None,
            abi_version: REFLECT_ABI_VERSION,
            struct_size: core::mem::size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0011,
            byte_size: core::mem::size_of::<CalcResp>() as u32,
            field_count: resp_fields.len() as u32,
            flags: 0,
            attrs: core::ptr::null(),
            attr_count: 0,
            field_size: core::mem::size_of::<ReflectFieldDesc>() as u32,
        };

        // ---- 2. 定义 4 个模拟编译器生成的 PfnAttrHookInvoke Thunk ----

        // (a) 字节集 Echo + 第 2 参数读取请求元数据 JSON
        unsafe extern "C" fn echo_bin_thunk(
            argc: i32,
            args: *const MDataInf,
            out_ret: *mut MDataInf,
            _out_err: *mut c_void,
        ) -> i32 {
            if argc != 2 || args.is_null() {
                return -1;
            }
            let a0 = *args;
            let a1 = *args.add(1);
            let req = edk::marshal::bin_to_slice(a0.value.bin_ptr);
            let meta = if a1.value.text_ptr.is_null() {
                String::new()
            } else {
                CStr::from_ptr(a1.value.text_ptr).to_string_lossy().into_owned()
            };
            let meta_val: serde_json::Value =
                serde_json::from_str(&meta).unwrap_or(serde_json::Value::Null);
            let trace = meta_val["x-req-id"].as_str().unwrap_or("");
            let cli_hdr = meta_val["x-client"].as_str().unwrap_or("");
            let mut out = Vec::new();
            out.extend_from_slice(b"echo:");
            out.extend_from_slice(req);
            out.extend_from_slice(format!("|{cli_hdr}|{trace}").as_bytes());
            if !out_ret.is_null() {
                (*out_ret).dt_data_type = SDT_BIN;
                (*out_ret).value.bin_ptr = edk::host::clone_bin(&out);
            }
            0
        }

        // (b) 结构体请求 -> 结构体响应 Thunk
        unsafe extern "C" fn calc_struct_thunk(
            argc: i32,
            args: *const MDataInf,
            out_ret: *mut MDataInf,
            _out_err: *mut c_void,
        ) -> i32 {
            if argc != 1 || args.is_null() {
                return -1;
            }
            let a0 = *args;
            let req = &*(a0.value.compound_data as *const CalcReq);
            let label = if req.label.is_null() {
                String::new()
            } else {
                CStr::from_ptr(req.label).to_string_lossy().into_owned()
            };
            let sum = (req.a as i64) + req.b;
            let mut doubled = Vec::<i32>::new();
            if !req.tags.is_null() {
                let cnt = core::ptr::read_unaligned(req.tags.add(4) as *const i32).max(0) as usize;
                let base = req.tags.add(8) as *const i32;
                for i in 0..cnt {
                    doubled.push(core::ptr::read_unaligned(base.add(i)) * 2);
                }
            }
            let raw_in = edk::marshal::bin_to_slice(req.raw);

            // 分配响应结构体
            let resp_mem = edk::host::alloc(core::mem::size_of::<CalcResp>()) as *mut CalcResp;
            core::ptr::write_bytes(resp_mem as *mut u8, 0, core::mem::size_of::<CalcResp>());
            (*resp_mem).sum = sum;
            (*resp_mem).summary = edk::host::clone_text(&format!("计算:{label}({sum})"));
            let arr_bytes = 8 + doubled.len() * 4;
            let arr = edk::host::alloc(arr_bytes) as *mut u8;
            core::ptr::write_unaligned(arr as *mut i32, 1);
            core::ptr::write_unaligned(arr.add(4) as *mut i32, doubled.len() as i32);
            for (i, &v) in doubled.iter().enumerate() {
                core::ptr::write_unaligned(arr.add(8 + i * 4) as *mut i32, v);
            }
            (*resp_mem).doubled_tags = arr;
            (*resp_mem).echo_raw = edk::host::clone_bin(raw_in);

            if !out_ret.is_null() {
                (*out_ret).dt_data_type = 0x4100_0011;
                (*out_ret).value.compound_data = resp_mem as *mut c_void;
            }
            0
        }

        // (c) @可错误 同步处理器（返回标准 gRPC NOT_FOUND = 5 及 UTF-8 错误信息）
        unsafe extern "C" fn fallible_err_thunk(
            argc: i32,
            _args: *const MDataInf,
            _out_ret: *mut MDataInf,
            out_err: *mut c_void,
        ) -> i32 {
            if argc != 1 {
                return -1;
            }
            if !out_err.is_null() {
                let err = &mut *(out_err as *mut ErrorInfoData);
                err.code = grpc::GRPC_NOT_FOUND;
                err.msg = edk::host::clone_text("找不到计算任务: #404+retry");
                err.source = edk::host::clone_text("demo.Calc/FailCheck");
                err.trace = core::ptr::null_mut();
            }
            1
        }

        // (d) @异步 文本处理器（模拟协程在 Tokio 后台完成并返回 SDT_TEXT）
        unsafe extern "C" fn async_greet_thunk(
            argc: i32,
            args: *const MDataInf,
            out_ret: *mut MDataInf,
            _out_err: *mut c_void,
        ) -> i32 {
            if argc != 1 || args.is_null() {
                return -1;
            }
            let a0 = *args;
            let name = if a0.value.text_ptr.is_null() {
                String::new()
            } else {
                CStr::from_ptr(a0.value.text_ptr).to_string_lossy().into_owned()
            };
            let tid = mock_create_task();
            runtime::tokio_rt().spawn(async move {
                tokio::time::sleep(std::time::Duration::from_millis(10)).await;
                let reply = format!("你好异步gRPC:{name}");
                mock_complete_text(tid, reply.as_ptr(), reply.len());
            });
            if !out_ret.is_null() {
                (*out_ret).dt_data_type = SDT_INT64;
                (*out_ret).value.int64_val = tid;
            }
            0
        }

        // ---- 3. 通过真实 ABI 槽位 320 (`_gRPC钩子注册`) 注册以上 4 个处理器 ----
        let owner_attrs = [ReflectAttrKv {
            name_utf8: c"gRPC服务".as_ptr(),
            value_utf8: c"\"demo.Calc\"".as_ptr(),
        }];
        let echo_params = [
            AttrHookParamDesc {
                name_utf8: c"payload".as_ptr(),
                struct_desc: core::ptr::null(),
                attrs: core::ptr::null(),
                type_id: SDT_BIN,
                attr_count: 0,
            },
            AttrHookParamDesc {
                name_utf8: c"meta".as_ptr(),
                struct_desc: core::ptr::null(),
                attrs: core::ptr::null(),
                type_id: SDT_TEXT,
                attr_count: 0,
            },
        ];
        let struct_params = [AttrHookParamDesc {
            name_utf8: c"req".as_ptr(),
            struct_desc: &req_desc,
            attrs: core::ptr::null(),
            type_id: 0x4100_0010,
            attr_count: 0,
        }];
        let bin_params = [AttrHookParamDesc {
            name_utf8: c"req".as_ptr(),
            struct_desc: core::ptr::null(),
            attrs: core::ptr::null(),
            type_id: SDT_BIN,
            attr_count: 0,
        }];
        let text_params = [AttrHookParamDesc {
            name_utf8: c"name".as_ptr(),
            struct_desc: core::ptr::null(),
            attrs: core::ptr::null(),
            type_id: SDT_TEXT,
            attr_count: 0,
        }];

        let regs = [
            AttrHookRegistration {
                attr_name_utf8: c"gRPC方法".as_ptr(),
                attr_value_utf8: c"\"Echo\"".as_ptr(),
                owner_name_utf8: c"计算服务".as_ptr(),
                target_name_utf8: c"回显".as_ptr(),
                owner_attrs: owner_attrs.as_ptr(),
                target_attrs: core::ptr::null(),
                params: echo_params.as_ptr(),
                target_struct: core::ptr::null(),
                invoke_thunk: Some(echo_bin_thunk),
                reserved_ptr: core::ptr::null(),
                abi_version: ATTR_HOOK_ABI_VERSION,
                struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
                target_kind: attr_hook_target_kind::HANDLER,
                reg_flags: attr_hook_reg_flags::HAS_RETURN,
                target_id: 0x0400_0101,
                owner_attr_count: owner_attrs.len() as u32,
                target_attr_count: 0,
                param_count: echo_params.len() as u32,
                return_type: SDT_BIN,
                reserved_u32: 0,
            },
            AttrHookRegistration {
                attr_name_utf8: c"gRPC方法".as_ptr(),
                attr_value_utf8: c"\"Add\"".as_ptr(),
                owner_name_utf8: c"计算服务".as_ptr(),
                target_name_utf8: c"加法".as_ptr(),
                owner_attrs: owner_attrs.as_ptr(),
                target_attrs: core::ptr::null(),
                params: struct_params.as_ptr(),
                target_struct: &resp_desc,
                invoke_thunk: Some(calc_struct_thunk),
                reserved_ptr: core::ptr::null(),
                abi_version: ATTR_HOOK_ABI_VERSION,
                struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
                target_kind: attr_hook_target_kind::HANDLER,
                reg_flags: attr_hook_reg_flags::HAS_RETURN,
                target_id: 0x0400_0102,
                owner_attr_count: owner_attrs.len() as u32,
                target_attr_count: 0,
                param_count: struct_params.len() as u32,
                return_type: 0x4100_0011,
                reserved_u32: 0,
            },
            AttrHookRegistration {
                attr_name_utf8: c"gRPC方法".as_ptr(),
                attr_value_utf8: c"\"FailCheck\"".as_ptr(),
                owner_name_utf8: c"计算服务".as_ptr(),
                target_name_utf8: c"失败检查".as_ptr(),
                owner_attrs: owner_attrs.as_ptr(),
                target_attrs: core::ptr::null(),
                params: bin_params.as_ptr(),
                target_struct: core::ptr::null(),
                invoke_thunk: Some(fallible_err_thunk),
                reserved_ptr: core::ptr::null(),
                abi_version: ATTR_HOOK_ABI_VERSION,
                struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
                target_kind: attr_hook_target_kind::HANDLER,
                reg_flags: attr_hook_reg_flags::IS_FALLIBLE | attr_hook_reg_flags::HAS_RETURN,
                target_id: 0x0400_0103,
                owner_attr_count: owner_attrs.len() as u32,
                target_attr_count: 0,
                param_count: bin_params.len() as u32,
                return_type: SDT_BIN,
                reserved_u32: 0,
            },
            AttrHookRegistration {
                attr_name_utf8: c"gRPC方法".as_ptr(),
                attr_value_utf8: c"\"/demo.Async/Greet\"".as_ptr(),
                owner_name_utf8: c"异步服务".as_ptr(),
                target_name_utf8: c"异步问候".as_ptr(),
                owner_attrs: core::ptr::null(),
                target_attrs: core::ptr::null(),
                params: text_params.as_ptr(),
                target_struct: core::ptr::null(),
                invoke_thunk: Some(async_greet_thunk),
                reserved_ptr: core::ptr::null(),
                abi_version: ATTR_HOOK_ABI_VERSION,
                struct_size: core::mem::size_of::<AttrHookRegistration>() as u32,
                target_kind: attr_hook_target_kind::HANDLER,
                reg_flags: attr_hook_reg_flags::IS_ASYNC | attr_hook_reg_flags::HAS_RETURN,
                target_id: 0x0400_0104,
                owner_attr_count: 0,
                target_attr_count: 0,
                param_count: text_params.len() as u32,
                return_type: SDT_TEXT,
                reserved_u32: 0,
            },
        ];

        for (idx, reg) in regs.iter().enumerate() {
            let mut arg0 = MDataInf::zeroed();
            arg0.dt_data_type = SDT_PTR;
            arg0.value.uintptr_val = (reg as *const AttrHookRegistration) as usize;
            let mut ret = MDataInf::zeroed();
            unsafe {
                (commands::COMMANDS[commands::GRPC_HOOK_CMD_SLOT as usize].func)(
                    &mut ret,
                    1,
                    &mut arg0,
                );
            }
            assert_eq!(unsafe { ret.value.int_val }, (idx + 1) as i32);
        }

        // ---- 4. 启动原生 HTTP/2 (h2c) gRPC服务器并验证元数据 ----
        let srv = Arc::new(grpc::GrpcServerInner::new());
        assert!(srv.start("127.0.0.1:0", "", ""));
        assert!(srv.is_running());
        let port = srv.port();
        assert!(port > 0);
        assert_eq!(srv.method_count(), 4);
        let methods_json = srv.methods_json();
        assert!(methods_json.contains("/demo.Calc/Echo"));
        assert!(methods_json.contains("/demo.Calc/Add"));
        assert!(methods_json.contains("/demo.Calc/FailCheck"));
        assert!(methods_json.contains("/demo.Async/Greet"));

        // ---- 5. 连接 gRPC客户端并执行全链路集成测试 ----
        let cli = Arc::new(grpc::GrpcClientInner::new());
        cli.set_header("x-client", "openeasy-v31");
        assert!(cli.connect_sync(&format!("http://127.0.0.1:{port}"), Some(5000)));

        // A. 同步字节集调用 + 默认请求头 + 单次调用元数据 JSON
        let echo_resp = cli
            .call_bytes_sync("/demo.Calc/Echo", b"ping-123", "{\"x-req-id\":\"req-99\"}")
            .expect("Echo RPC should succeed");
        assert_eq!(echo_resp, b"echo:ping-123|openeasy-v31|req-99");
        assert_eq!(cli.last_status(), grpc::GRPC_OK);
        assert_eq!(cli.last_error(), "");
        assert!(cli.response_metadata_json().contains("\"grpc-status\":\"0\""));

        // B. 端到端结构体调用（调用结构 -> Protobuf Wire -> HTTP/2 -> 服务端解码 -> Thunk -> 编码 -> 客户端解码）
        unsafe {
            let label_ptr = edk::host::clone_text("测试订单");
            let tags_arr = edk::host::alloc(8 + 3 * 4) as *mut u8;
            core::ptr::write_unaligned(tags_arr as *mut i32, 1);
            core::ptr::write_unaligned(tags_arr.add(4) as *mut i32, 3);
            core::ptr::write_unaligned(tags_arr.add(8) as *mut i32, 10);
            core::ptr::write_unaligned(tags_arr.add(12) as *mut i32, 20);
            core::ptr::write_unaligned(tags_arr.add(16) as *mut i32, 30);
            let raw_bin = edk::host::clone_bin(&[0xDE, 0xAD, 0xBE, 0xEF]);

            let mut req_val = CalcReq {
                a: 15,
                _pad0: 0,
                b: 27,
                label: label_ptr,
                tags: tags_arr,
                raw: raw_bin,
            };
            let req_sarg = ReflectStructArg {
                desc: &req_desc,
                data: (&mut req_val as *mut CalcReq) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: core::mem::size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0010,
                flags: reflect_struct_arg_flag::NONE,
            };
            let mut req_md = MDataInf::zeroed();
            req_md.dt_data_type = SDT_PTR;
            req_md.value.uintptr_val = (&req_sarg as *const ReflectStructArg) as usize;

            let mut resp_slot: *mut c_void = core::ptr::null_mut();
            let resp_sarg = ReflectStructArg {
                desc: &resp_desc,
                data: (&mut resp_slot as *mut *mut c_void) as *mut c_void,
                abi_version: REFLECT_ABI_VERSION,
                struct_size: core::mem::size_of::<ReflectStructArg>() as u32,
                type_id: 0x4100_0011,
                flags: reflect_struct_arg_flag::BY_REF,
            };
            let mut resp_md = MDataInf::zeroed();
            resp_md.dt_data_type = SDT_PTR;
            resp_md.value.uintptr_val = (&resp_sarg as *const ReflectStructArg) as usize;

            assert!(
                cli.call_struct_sync("/demo.Calc/Add", &req_md, &resp_md, ""),
                "CallStruct failed: {}",
                cli.last_error()
            );
            assert_eq!(cli.last_status(), grpc::GRPC_OK);
            assert!(!resp_slot.is_null());

            let resp_ref = &*(resp_slot as *const CalcResp);
            assert_eq!(resp_ref.sum, 42);
            assert_eq!(
                CStr::from_ptr(resp_ref.summary).to_str().unwrap(),
                "计算:测试订单(42)"
            );
            let out_cnt = core::ptr::read_unaligned(resp_ref.doubled_tags.add(4) as *const i32);
            assert_eq!(out_cnt, 3);
            let out_tags = resp_ref.doubled_tags.add(8) as *const i32;
            assert_eq!(core::ptr::read_unaligned(out_tags.add(0)), 20);
            assert_eq!(core::ptr::read_unaligned(out_tags.add(1)), 40);
            assert_eq!(core::ptr::read_unaligned(out_tags.add(2)), 60);
            assert_eq!(edk::marshal::bin_to_slice(resp_ref.echo_raw), &[0xDE, 0xAD, 0xBE, 0xEF]);

            // 清理测试结构体资源
            edk::host::free(label_ptr as *mut c_void);
            edk::host::free(tags_arr as *mut c_void);
            edk::host::free(raw_bin as *mut c_void);
            grpc::release_pb_struct_ptr(
                edk::reflect::StructDescRef::from_ptr(&resp_desc).unwrap(),
                resp_slot,
            );
        }

        // C. 服务端 @异步 处理器 + 客户端异步调用（异步调用字节集）
        let async_tid = cli.call_bytes_async(
            "/demo.Async/Greet".to_string(),
            b"OpenEasy".to_vec(),
            String::new(),
        );
        let async_out = wait_mock_task_bin_or_err(async_tid).expect("async gRPC should succeed");
        assert_eq!(async_out, "你好异步gRPC:OpenEasy".as_bytes());
        assert_eq!(cli.last_status(), grpc::GRPC_OK);

        // D. 未注册路径 -> grpc-status = 12 (UNIMPLEMENTED)
        let unimpl = cli.call_bytes_sync("/demo.Calc/NoSuchMethod", b"", "");
        assert!(unimpl.is_err());
        assert_eq!(cli.last_status(), grpc::GRPC_UNIMPLEMENTED);
        assert!(cli.last_message().contains("/demo.Calc/NoSuchMethod"));

        // E. @可错误 处理器 -> 错误码与 UTF-8 错误信息经 Trailers 精确回传（同步 & 异步）
        let fail_sync = cli.call_bytes_sync("/demo.Calc/FailCheck", b"x", "");
        assert!(fail_sync.is_err());
        assert_eq!(cli.last_status(), grpc::GRPC_NOT_FOUND);
        assert_eq!(cli.last_message(), "找不到计算任务: #404+retry");

        let fail_tid = cli.call_bytes_async(
            "/demo.Calc/FailCheck".to_string(),
            b"x".to_vec(),
            String::new(),
        );
        let fail_async = wait_mock_task_bin_or_err(fail_tid);
        assert_eq!(
            fail_async,
            Err((grpc::GRPC_NOT_FOUND, "找不到计算任务: #404+retry".to_string()))
        );

        cli.close();
        srv.stop();
        assert!(!srv.is_running());
    }

    #[test]
    fn grpc_tls_h2_alpn_and_explicit_handler_precedence() {
        edk::host::set_notify_sys(Some(mock_notify_sys));

        let tmp_dir = std::env::temp_dir().join(format!(
            "internet_grpc_tls_test_{}",
            uuid::Uuid::new_v4().simple()
        ));
        let _ = std::fs::create_dir_all(&tmp_dir);
        let cert_path = tmp_dir.join("grpc_cert.pem");
        let key_path = tmp_dir.join("grpc_key.pem");
        http_server::generate_self_signed_cert(
            "localhost,127.0.0.1",
            cert_path.to_str().unwrap(),
            key_path.to_str().unwrap(),
        )
        .expect("generate self-signed cert for gRPC TLS");

        let srv = Arc::new(grpc::GrpcServerInner::new());
        srv.register_handler(
            "/tls.Demo/SecurePing",
            grpc::GrpcHandler::Custom(Arc::new(|payload, meta| {
                let tok = meta.get("authorization").cloned().unwrap_or_default();
                let mut out = format!("tls-ok:{tok}:").into_bytes();
                out.extend_from_slice(payload);
                Ok(out)
            })),
        );
        assert!(
            srv.start(
                ":0",
                cert_path.to_str().unwrap(),
                key_path.to_str().unwrap()
            ),
            "gRPC TLS start failed: {}",
            srv.last_error()
        );
        let port = srv.port();
        assert!(port > 0);

        let cli = Arc::new(grpc::GrpcClientInner::new());
        cli.set_insecure_tls(true);
        cli.set_header("authorization", "Bearer sec-42");
        assert!(
            cli.connect_sync(&format!("https://127.0.0.1:{port}"), Some(5000)),
            "gRPC TLS connect failed: {}",
            cli.last_error()
        );

        let got = cli
            .call_bytes_sync("/tls.Demo/SecurePing", b"secret-msg", "")
            .expect("gRPC TLS call failed");
        assert_eq!(got, b"tls-ok:Bearer sec-42:secret-msg");
        assert_eq!(cli.last_status(), grpc::GRPC_OK);

        cli.close();
        srv.stop();
        let _ = std::fs::remove_dir_all(&tmp_dir);
    }

    #[test]
    fn openapi_spec_generation_and_interactive_docs_mounting() {
        edk::host::set_notify_sys(Some(mock_notify_sys));
        runtime::clear_auto_routes_for_test();

        extern "system" fn manual_user_handler(req_ptr: isize, resp_ptr: isize) {
            let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
            let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
            let id = req.path_params.get("id").cloned().unwrap_or_default();
            resp.write_json(&format!("{{\"code\":0,\"msg\":\"ok\",\"data\":{{\"id\":\"{id}\"}}}}"));
        }

        extern "C" fn auto_secret_mw(ctx_id: i64) -> i64 {
            if let Some((req, resp)) = runtime::get_http_ctx(ctx_id) {
                if !req.get_header("Authorization").starts_with("Bearer ") {
                    resp.set_status(401);
                    resp.write_json("{\"code\":401,\"msg\":\"unauthorized\"}");
                    resp.mark_aborted();
                }
            }
            0
        }

        extern "C" fn auto_secret_handler(ctx_id: i64) -> i64 {
            if let Some((_, resp)) = runtime::get_http_ctx(ctx_id) {
                resp.write_json("{\"code\":0,\"msg\":\"ok\",\"data\":{\"secret\":true}}");
            }
            0
        }

        runtime::register_auto_middleware("/api/secret", auto_secret_mw, false, "account");
        runtime::register_auto_route("GET", "/api/secret/profile", auto_secret_handler, false, "account");
        runtime::register_auto_route("PUT", "/api/secret/profile/:field", auto_secret_handler, false, "account");

        let srv = Arc::new(http_server::HttpServerInner::new());
        srv.add_manual_route("GET", "/api/users/:id", manual_user_handler, "users");
        srv.add_manual_route("POST", "/api/users", manual_user_handler, "users");
        srv.add_manual_route(
            "DELETE",
            "/api/orders/{orderId}/items/:itemId",
            manual_user_handler,
            "orders",
        );
        srv.mount_auto_routes();

        // 1. Validate direct OpenAPI 3.0.3 JSON generation
        let spec_text = srv.generate_openapi_json(
            "电商核心服务",
            "2.1.0",
            "生产环境 REST 接口",
            "https://api.example.com",
        );
        let spec: serde_json::Value =
            serde_json::from_str(&spec_text).expect("generated OpenAPI JSON must be valid");
        assert_eq!(spec["openapi"], "3.0.3");
        assert_eq!(spec["info"]["title"], "电商核心服务");
        assert_eq!(spec["info"]["version"], "2.1.0");
        assert_eq!(spec["info"]["description"], "生产环境 REST 接口");
        assert_eq!(spec["servers"][0]["url"], "https://api.example.com");
        assert_eq!(spec["components"]["securitySchemes"]["BearerAuth"]["type"], "http");
        assert_eq!(spec["components"]["securitySchemes"]["BearerAuth"]["scheme"], "bearer");

        // `:id` converted to `{id}` with path parameter metadata
        let get_user = &spec["paths"]["/api/users/{id}"]["get"];
        assert!(get_user.is_object());
        assert_eq!(get_user["tags"][0], "users");
        assert_eq!(get_user["parameters"][0]["name"], "id");
        assert_eq!(get_user["parameters"][0]["in"], "path");
        assert_eq!(get_user["parameters"][0]["required"], true);
        assert!(get_user["responses"]["200"].is_object());
        assert!(get_user["responses"]["401"].is_null());

        // POST route gets requestBody
        let post_user = &spec["paths"]["/api/users"]["post"];
        assert!(post_user["requestBody"]["content"]["application/json"].is_object());

        // Multi-parameter mixed `{orderId}` + `:itemId` extraction
        let del_item = &spec["paths"]["/api/orders/{orderId}/items/{itemId}"]["delete"];
        assert_eq!(del_item["parameters"].as_array().unwrap().len(), 2);
        assert_eq!(del_item["parameters"][0]["name"], "orderId");
        assert_eq!(del_item["parameters"][1]["name"], "itemId");

        // Auth-middleware-protected routes get 401 response + BearerAuth security
        let secret_get = &spec["paths"]["/api/secret/profile"]["get"];
        assert!(secret_get["responses"]["401"].is_object());
        assert!(secret_get["security"][0]["BearerAuth"].is_array());
        let secret_put = &spec["paths"]["/api/secret/profile/{field}"]["put"];
        assert_eq!(secret_put["parameters"][0]["name"], "field");
        assert!(secret_put["requestBody"].is_object());
        assert!(secret_put["responses"]["401"].is_object());

        // 2. Mount OpenAPI interactive docs and verify real HTTP GET /openapi.json & /docs
        assert!(srv.mount_openapi_docs("/docs", "电商核心服务", "2.1.0", "在线离线交互文档"));
        assert!(srv.start(0, "127.0.0.1", false));
        let port = srv.port();
        let base = format!("http://127.0.0.1:{port}");

        let cli = Arc::new(http_client::HttpClientInner::new());
        let json_body = cli.request_sync("GET", &format!("{base}/openapi.json"), "", "", "");
        assert_eq!(cli.last_status(), 200);
        assert!(cli
            .last_header("content-type")
            .to_ascii_lowercase()
            .contains("application/json"));
        let live_spec: serde_json::Value =
            serde_json::from_str(&json_body).expect("/openapi.json must be valid JSON");
        assert_eq!(live_spec["openapi"], "3.0.3");
        assert!(live_spec["paths"]["/api/users/{id}"]["get"].is_object());
        assert!(live_spec["paths"]["/api/secret/profile"]["get"]["responses"]["401"].is_object());

        let html_body = cli.request_sync("GET", &format!("{base}/docs"), "", "", "");
        assert_eq!(cli.last_status(), 200);
        assert!(cli
            .last_header("content-type")
            .to_ascii_lowercase()
            .contains("text/html"));
        assert!(html_body.contains("<!DOCTYPE html>"));
        assert!(html_body.contains("/openapi.json"));
        assert!(html_body.contains("Try it out"));
        assert!(html_body.contains("电商核心服务"));
        // Verify zero external CDN dependencies for intranet/offline environments
        assert!(!html_body.contains("unpkg.com"));
        assert!(!html_body.contains("jsdelivr.net"));
        assert!(!html_body.contains("cdnjs.cloudflare.com"));

        // Verify regular routes continue working normally
        let user_resp = cli.request_sync("GET", &format!("{base}/api/users/99"), "", "", "");
        assert_eq!(cli.last_status(), 200);
        assert!(user_resp.contains("\"id\":\"99\""));

        srv.graceful_stop(1000);
    }

    /// 轻量级内存 Mock RESP2 Redis 服务器（用于端到端验证分布式 Session、分布式限流、EVAL/INCR 回退与断线降级）。
    struct MockRedisHandle {
        port: u16,
        disable_eval: Arc<std::sync::atomic::AtomicBool>,
        stop_tx: tokio::sync::watch::Sender<bool>,
    }

    impl MockRedisHandle {
        fn start(expected_pass: &'static str, tls: Option<tokio_rustls::TlsAcceptor>) -> Self {
            use tokio::io::{AsyncBufReadExt, AsyncReadExt, AsyncWriteExt, BufStream};
            use tokio::net::TcpListener;

            #[derive(Default)]
            struct Store {
                kv: HashMap<String, (String, Option<std::time::Instant>)>,
                buckets: HashMap<String, (f64, u64)>,
            }

            let store = Arc::new(Mutex::new(Store::default()));
            let disable_eval = Arc::new(std::sync::atomic::AtomicBool::new(false));
            let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);

            let rt = runtime::tokio_rt();
            let listener = rt
                .block_on(TcpListener::bind("127.0.0.1:0"))
                .expect("bind mock redis");
            let port = listener.local_addr().unwrap().port();

            let store_srv = Arc::clone(&store);
            let eval_flag = Arc::clone(&disable_eval);

            async fn read_resp_cmd<R: tokio::io::AsyncBufRead + Unpin>(
                r: &mut R,
            ) -> Option<Vec<String>> {
                let mut line = String::new();
                let n = r.read_line(&mut line).await.ok()?;
                if n == 0 {
                    return None;
                }
                let trimmed = line.trim();
                let count: usize = trimmed.strip_prefix('*')?.parse().ok()?;
                let mut args = Vec::with_capacity(count);
                for _ in 0..count {
                    line.clear();
                    r.read_line(&mut line).await.ok()?;
                    let len: usize = line.trim().strip_prefix('$')?.parse().ok()?;
                    let mut buf = vec![0u8; len];
                    if len > 0 {
                        r.read_exact(&mut buf).await.ok()?;
                    }
                    let mut crlf = [0u8; 2];
                    r.read_exact(&mut crlf).await.ok()?;
                    args.push(String::from_utf8_lossy(&buf).into_owned());
                }
                Some(args)
            }

            async fn serve_mock_stream<S>(
                stream: S,
                store: Arc<Mutex<Store>>,
                eval_flag: Arc<std::sync::atomic::AtomicBool>,
                expected_pass: &'static str,
                mut stop_rx: tokio::sync::watch::Receiver<bool>,
            ) where
                S: tokio::io::AsyncRead + tokio::io::AsyncWrite + Unpin,
            {
                let mut io = BufStream::new(stream);
                loop {
                    let args = tokio::select! {
                        changed = stop_rx.changed() => {
                            if changed.is_err() || *stop_rx.borrow() {
                                break;
                            }
                            continue;
                        }
                        cmd = read_resp_cmd(&mut io) => {
                            match cmd {
                                Some(a) => a,
                                None => break,
                            }
                        }
                    };
                    if args.is_empty() {
                        continue;
                    }
                    let cmd = args[0].to_ascii_uppercase();
                    let reply: Vec<u8> = match cmd.as_str() {
                        "PING" => b"+PONG\r\n".to_vec(),
                        "AUTH" => {
                            let provided = args.last().map(|s| s.as_str()).unwrap_or("");
                            if expected_pass.is_empty() || provided == expected_pass {
                                b"+OK\r\n".to_vec()
                            } else {
                                b"-WRONGPASS invalid password\r\n".to_vec()
                            }
                        }
                        "SELECT" => b"+OK\r\n".to_vec(),
                        "GET" => {
                            let key = args.get(1).cloned().unwrap_or_default();
                            let mut st = store.lock().unwrap();
                            let now = std::time::Instant::now();
                            if let Some((_, Some(exp))) = st.kv.get(&key) {
                                if now >= *exp {
                                    st.kv.remove(&key);
                                }
                            }
                            if let Some((val, _)) = st.kv.get(&key) {
                                format!("${}\r\n{}\r\n", val.len(), val).into_bytes()
                            } else {
                                b"$-1\r\n".to_vec()
                            }
                        }
                        "SETEX" => {
                            let key = args.get(1).cloned().unwrap_or_default();
                            let ttl: u64 = args
                                .get(2)
                                .and_then(|s| s.parse().ok())
                                .unwrap_or(60);
                            let val = args.get(3).cloned().unwrap_or_default();
                            let exp = std::time::Instant::now()
                                + std::time::Duration::from_secs(ttl.max(1));
                            store.lock().unwrap().kv.insert(key, (val, Some(exp)));
                            b"+OK\r\n".to_vec()
                        }
                        "DEL" => {
                            let key = args.get(1).cloned().unwrap_or_default();
                            let removed = store.lock().unwrap().kv.remove(&key).is_some();
                            format!(":{}\r\n", if removed { 1 } else { 0 }).into_bytes()
                        }
                        "INCR" => {
                            let key = args.get(1).cloned().unwrap_or_default();
                            let mut st = store.lock().unwrap();
                            let now = std::time::Instant::now();
                            if let Some((_, Some(exp))) = st.kv.get(&key) {
                                if now >= *exp {
                                    st.kv.remove(&key);
                                }
                            }
                            let cur: i64 = st
                                .kv
                                .get(&key)
                                .and_then(|(v, _)| v.parse().ok())
                                .unwrap_or(0);
                            let next = cur + 1;
                            let prev_exp = st.kv.get(&key).and_then(|(_, e)| *e);
                            st.kv.insert(key, (next.to_string(), prev_exp));
                            format!(":{next}\r\n").into_bytes()
                        }
                        "PEXPIRE" => {
                            let key = args.get(1).cloned().unwrap_or_default();
                            let ms: u64 = args
                                .get(2)
                                .and_then(|s| s.parse().ok())
                                .unwrap_or(1000);
                            let mut st = store.lock().unwrap();
                            if let Some(entry) = st.kv.get_mut(&key) {
                                entry.1 = Some(
                                    std::time::Instant::now()
                                        + std::time::Duration::from_millis(ms),
                                );
                                b":1\r\n".to_vec()
                            } else {
                                b":0\r\n".to_vec()
                            }
                        }
                        "PTTL" => {
                            let key = args.get(1).cloned().unwrap_or_default();
                            let st = store.lock().unwrap();
                            if let Some((_, Some(exp))) = st.kv.get(&key) {
                                let rem = exp
                                    .saturating_duration_since(std::time::Instant::now())
                                    .as_millis() as i64;
                                format!(":{}\r\n", rem.max(1)).into_bytes()
                            } else {
                                b":-1\r\n".to_vec()
                            }
                        }
                        "EVAL" => {
                            if eval_flag.load(Ordering::Acquire) {
                                b"-ERR unknown command 'EVAL'\r\n".to_vec()
                            } else {
                                // EVAL script numkeys key rate burst now_ms ttl_ms
                                let key = args.get(3).cloned().unwrap_or_default();
                                let rate: f64 = args
                                    .get(4)
                                    .and_then(|s| s.parse().ok())
                                    .unwrap_or(1.0);
                                let burst: f64 = args
                                    .get(5)
                                    .and_then(|s| s.parse().ok())
                                    .unwrap_or(1.0);
                                let now_ms: u64 = args
                                    .get(6)
                                    .and_then(|s| s.parse().ok())
                                    .unwrap_or(0);
                                let mut st = store.lock().unwrap();
                                let (mut tokens, last_ts) =
                                    st.buckets.get(&key).copied().unwrap_or((burst, now_ms));
                                let delta = now_ms.saturating_sub(last_ts) as f64 / 1000.0;
                                tokens = (tokens + delta * rate).min(burst);
                                let (allowed, retry_ms) = if tokens >= 1.0 {
                                    tokens -= 1.0;
                                    (1i64, 0i64)
                                } else {
                                    let r = (((1.0 - tokens) / rate) * 1000.0).ceil() as i64;
                                    (0i64, r.max(1))
                                };
                                st.buckets.insert(key, (tokens, now_ms));
                                format!("*2\r\n:{allowed}\r\n:{retry_ms}\r\n").into_bytes()
                            }
                        }
                        _ => b"-ERR unknown command\r\n".to_vec(),
                    };
                    if io.write_all(&reply).await.is_err() || io.flush().await.is_err() {
                        break;
                    }
                }
            }

            rt.spawn(async move {
                loop {
                    tokio::select! {
                        changed = stop_rx.changed() => {
                            if changed.is_err() || *stop_rx.borrow() {
                                break;
                            }
                        }
                        accepted = listener.accept() => {
                            let Ok((tcp, _)) = accepted else { break; };
                            let st = Arc::clone(&store_srv);
                            let ef = Arc::clone(&eval_flag);
                            let tls_c = tls.clone();
                            let conn_stop_rx = stop_rx.clone();
                            tokio::spawn(async move {
                                if let Some(acc) = tls_c {
                                    if let Ok(tls_s) = acc.accept(tcp).await {
                                        serve_mock_stream(tls_s, st, ef, expected_pass, conn_stop_rx).await;
                                    }
                                } else {
                                    serve_mock_stream(tcp, st, ef, expected_pass, conn_stop_rx).await;
                                }
                            });
                        }
                    }
                }
            });

            Self {
                port,
                disable_eval,
                stop_tx,
            }
        }

        fn stop(&self) {
            let _ = self.stop_tx.send(true);
        }
    }

    #[test]
    fn redis_distributed_session_and_rate_limit_with_fallback() {
        edk::host::set_notify_sys(Some(mock_notify_sys));

        // 0. Validate Redis URL parsing (plain, TLS, auth, db, IPv6, invalid)
        let cfg1 = redis_store::RedisConfig::parse("redis://:my%40pass@127.0.0.1:6380/3").unwrap();
        assert!(!cfg1.tls);
        assert_eq!(cfg1.host, "127.0.0.1");
        assert_eq!(cfg1.port, 6380);
        assert_eq!(cfg1.password.as_deref(), Some("my@pass"));
        assert_eq!(cfg1.db, 3);

        let cfg2 = redis_store::RedisConfig::parse("rediss://admin:pw@[::1]:6381/1?insecure=1").unwrap();
        assert!(cfg2.tls);
        assert!(cfg2.insecure_tls);
        assert_eq!(cfg2.host, "::1");
        assert_eq!(cfg2.port, 6381);
        assert_eq!(cfg2.username.as_deref(), Some("admin"));
        assert_eq!(cfg2.password.as_deref(), Some("pw"));
        assert_eq!(cfg2.db, 1);

        assert!(redis_store::RedisConfig::parse("http://127.0.0.1:6379").is_err());
        assert!(redis_store::RedisConfig::parse("redis://").is_err());

        // Start local mock RESP2 Redis server requiring password "secret"
        let mock_redis = MockRedisHandle::start("secret", None);
        let redis_url = format!("redis://:secret@127.0.0.1:{}/2?timeout=800", mock_redis.port);

        // Shared route handlers for TWO independent HttpServerInner instances
        extern "system" fn sess_set_h(req_ptr: isize, resp_ptr: isize) {
            let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
            let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
            let k = req.query_params.get("k").cloned().unwrap_or_default();
            let v = req.query_params.get("v").cloned().unwrap_or_default();
            req.set_session(&k, &v);
            resp.write_text("ok", "");
        }
        extern "system" fn sess_get_h(req_ptr: isize, resp_ptr: isize) {
            let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
            let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
            let k = req.query_params.get("k").cloned().unwrap_or_default();
            let v = req.get_session(&k).unwrap_or_default();
            resp.write_text(&v, "");
        }
        extern "system" fn sess_del_h(req_ptr: isize, resp_ptr: isize) {
            let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
            let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
            let k = req.query_params.get("k").cloned().unwrap_or_default();
            let ok = req.remove_session_key(&k);
            resp.write_text(if ok { "deleted" } else { "missing" }, "");
        }
        extern "system" fn sess_destroy_h(req_ptr: isize, resp_ptr: isize) {
            let req = unsafe { &*(req_ptr as *const runtime::HttpRequestInner) };
            let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
            let _ = req.destroy_session();
            resp.write_text("destroyed", "");
        }
        extern "system" fn ping_h(_req_ptr: isize, resp_ptr: isize) {
            let resp = unsafe { &*(resp_ptr as *const runtime::HttpResponseInner) };
            resp.write_text("pong", "");
        }

        let srv1 = Arc::new(http_server::HttpServerInner::new());
        let srv2 = Arc::new(http_server::HttpServerInner::new());

        // Invalid URL must be rejected cleanly
        assert!(!srv1.enable_redis_session("invalid://bad", "DIST_SID", 600, "sess:"));
        assert!(!srv1.enable_redis_rate_limit("invalid://bad", 1.0, 2.0, "rl:"));

        for srv in [&srv1, &srv2] {
            srv.add_manual_route("GET", "/sess/set", sess_set_h, "session");
            srv.add_manual_route("GET", "/sess/get", sess_get_h, "session");
            srv.add_manual_route("GET", "/sess/del", sess_del_h, "session");
            srv.add_manual_route("GET", "/sess/destroy", sess_destroy_h, "session");
            srv.add_manual_route("GET", "/ping", ping_h, "health");
            assert!(srv.enable_redis_session(&redis_url, "DIST_SID", 600, "sess:"));
            assert!(srv.start(0, "127.0.0.1", false));
        }

        let base1 = format!("http://127.0.0.1:{}", srv1.port());
        let base2 = format!("http://127.0.0.1:{}", srv2.port());

        // 1. Verify two separate HTTP服务器 instances share the SAME Session via Redis!
        let cli1 = Arc::new(http_client::HttpClientInner::new());
        cli1.enable_cookies(false);
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/set?k=role&v=admin"), "", "", ""),
            "ok"
        );
        let set_cookie = cli1.last_header("set-cookie");
        let sid_cookie = set_cookie
            .split(';')
            .next()
            .expect("Set-Cookie header should contain DIST_SID")
            .trim()
            .to_string();
        assert!(sid_cookie.starts_with("DIST_SID="));

        // Completely fresh client reads session from srv2 (which never saw the first request!)
        let cli2 = Arc::new(http_client::HttpClientInner::new());
        cli2.enable_cookies(false);
        let cookie_hdr = format!("Cookie: {sid_cookie}");
        assert_eq!(
            cli2.request_sync("GET", &format!("{base2}/sess/get?k=role"), "", "", &cookie_hdr),
            "admin"
        );

        // Update another key on srv2, read it back on srv1
        assert_eq!(
            cli2.request_sync("GET", &format!("{base2}/sess/set?k=theme&v=dark"), "", "", &cookie_hdr),
            "ok"
        );
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/get?k=theme"), "", "", &cookie_hdr),
            "dark"
        );
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/get?k=role"), "", "", &cookie_hdr),
            "admin"
        );

        // Delete a single key on srv2 -> gone on srv1, other key intact
        assert_eq!(
            cli2.request_sync("GET", &format!("{base2}/sess/del?k=role"), "", "", &cookie_hdr),
            "deleted"
        );
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/get?k=role"), "", "", &cookie_hdr),
            ""
        );
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/get?k=theme"), "", "", &cookie_hdr),
            "dark"
        );

        // Destroy whole session on srv1 -> gone on srv2
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/destroy"), "", "", &cookie_hdr),
            "destroyed"
        );
        assert_eq!(
            cli2.request_sync("GET", &format!("{base2}/sess/get?k=theme"), "", "", &cookie_hdr),
            ""
        );

        // 2. Verify Distributed Rate Limiter across BOTH instances (EVAL Lua token bucket)
        assert!(srv1.enable_redis_rate_limit(&redis_url, 0.5, 2.0, "rl:"));
        assert!(srv2.enable_redis_rate_limit(&redis_url, 0.5, 2.0, "rl:"));

        let ip_a = "X-Forwarded-For: 10.20.30.40";
        assert_eq!(cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_a), "pong");
        assert_eq!(cli1.last_status(), 200);
        assert_eq!(cli2.request_sync("GET", &format!("{base2}/ping"), "", "", ip_a), "pong");
        assert_eq!(cli2.last_status(), 200);
        // 3rd request for same IP hits srv1 -> cluster-wide burst=2 exhausted -> 429 + Retry-After!
        let _ = cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_a);
        assert_eq!(cli1.last_status(), 429);
        assert!(!cli1.last_header("retry-after").is_empty());

        // Different IP is unaffected
        let ip_b = "X-Forwarded-For: 10.20.30.41";
        assert_eq!(cli2.request_sync("GET", &format!("{base2}/ping"), "", "", ip_b), "pong");
        assert_eq!(cli2.last_status(), 200);

        // 3. Verify automatic INCR+PEXPIRE fallback when Redis server does not support EVAL
        mock_redis.disable_eval.store(true, Ordering::Release);
        let ip_c = "X-Forwarded-For: 10.20.30.50";
        assert_eq!(cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_c), "pong");
        assert_eq!(cli1.last_status(), 200);
        assert_eq!(cli2.request_sync("GET", &format!("{base2}/ping"), "", "", ip_c), "pong");
        assert_eq!(cli2.last_status(), 200);
        let _ = cli1.request_sync("GET", &format!("{base1}/ping"), "", "", ip_c);
        assert_eq!(cli1.last_status(), 429);
        assert!(!cli1.last_header("retry-after").is_empty());

        // 4. Disconnect live mock Redis mid-flight -> verify srv1 (with pooled connections!)
        //    gracefully falls back to local DashMap for BOTH Session & RateLimit without crashing!
        mock_redis.stop();
        std::thread::sleep(std::time::Duration::from_millis(60));

        let mid_ip = "X-Forwarded-For: 10.88.0.1";
        assert_eq!(
            cli1.request_sync("GET", &format!("{base1}/sess/set?k=mid&v=survived"), "", "", mid_ip),
            "ok"
        );
        assert_eq!(cli1.last_status(), 200);
        let mid_cookie = cli1
            .last_header("set-cookie")
            .split(';')
            .next()
            .unwrap()
            .trim()
            .to_string();
        assert_eq!(
            cli1.request_sync(
                "GET",
                &format!("{base1}/sess/get?k=mid"),
                "",
                "",
                &format!("Cookie: {mid_cookie}\r\n{mid_ip}")
            ),
            "survived"
        );
        assert_eq!(cli1.last_status(), 200);
        // 3rd request on srv1 from mid_ip triggers local fallback rate limiter -> 429!
        let _ = cli1.request_sync("GET", &format!("{base1}/ping"), "", "", mid_ip);
        assert_eq!(cli1.last_status(), 429);
        assert!(!cli1.last_header("retry-after").is_empty());

        // Also verify initial-startup unreachable Redis fallback
        let dead_port = {
            let l = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
            l.local_addr().unwrap().port()
        };
        let dead_url = format!("redis://127.0.0.1:{dead_port}/0?timeout=250");
        let srv_fallback = Arc::new(http_server::HttpServerInner::new());
        srv_fallback.add_manual_route("GET", "/sess/set", sess_set_h, "");
        srv_fallback.add_manual_route("GET", "/sess/get", sess_get_h, "");
        srv_fallback.add_manual_route("GET", "/ping", ping_h, "");
        assert!(srv_fallback.enable_redis_session(&dead_url, "FB_SID", 600, "fb:"));
        assert!(srv_fallback.enable_redis_rate_limit(&dead_url, 0.5, 2.0, "fbrl:"));
        assert!(srv_fallback.start(0, "127.0.0.1", false));
        let base_fb = format!("http://127.0.0.1:{}", srv_fallback.port());

        // Session gracefully falls back to local DashMap without crashing
        let fb_ip1 = "X-Forwarded-For: 10.99.0.1";
        assert_eq!(
            cli1.request_sync("GET", &format!("{base_fb}/sess/set?k=mode&v=local_fb"), "", "", fb_ip1),
            "ok"
        );
        assert_eq!(cli1.last_status(), 200);
        let fb_cookie = cli1
            .last_header("set-cookie")
            .split(';')
            .next()
            .unwrap()
            .trim()
            .to_string();
        assert_eq!(
            cli1.request_sync(
                "GET",
                &format!("{base_fb}/sess/get?k=mode"),
                "",
                "",
                &format!("Cookie: {fb_cookie}\r\n{fb_ip1}")
            ),
            "local_fb"
        );
        assert_eq!(cli1.last_status(), 200);
        // 3rd request from fb_ip1 triggers local fallback rate limiter -> 429!
        let _ = cli1.request_sync("GET", &format!("{base_fb}/ping"), "", "", fb_ip1);
        assert_eq!(cli1.last_status(), 429);
        assert!(!cli1.last_header("retry-after").is_empty());

        // 5. Verify rediss:// TLS client transport against mock TLS RESP2 server
        let tmp_dir = std::env::temp_dir().join(format!(
            "internet_rediss_test_{}",
            uuid::Uuid::new_v4().simple()
        ));
        let _ = std::fs::create_dir_all(&tmp_dir);
        let cert_path = tmp_dir.join("redis_cert.pem");
        let key_path = tmp_dir.join("redis_key.pem");
        http_server::generate_self_signed_cert(
            "localhost,127.0.0.1",
            cert_path.to_str().unwrap(),
            key_path.to_str().unwrap(),
        )
        .expect("gen tls cert for mock rediss");
        runtime::ensure_rustls_provider();
        let certs: Vec<_> = rustls_pemfile::certs(&mut std::io::BufReader::new(
            std::fs::File::open(&cert_path).unwrap(),
        ))
        .collect::<Result<_, _>>()
        .unwrap();
        let key = rustls_pemfile::private_key(&mut std::io::BufReader::new(
            std::fs::File::open(&key_path).unwrap(),
        ))
        .unwrap()
        .unwrap();
        let tls_srv_cfg = rustls::ServerConfig::builder()
            .with_no_client_auth()
            .with_single_cert(certs, key)
            .unwrap();
        let tls_acceptor = tokio_rustls::TlsAcceptor::from(Arc::new(tls_srv_cfg));
        let mock_rediss = MockRedisHandle::start("tlspass", Some(tls_acceptor));
        let rediss_url = format!(
            "rediss://:tlspass@127.0.0.1:{}/0?insecure=1&timeout=1500",
            mock_rediss.port
        );
        let tls_cli = redis_store::RedisClient::from_url(&rediss_url).unwrap();
        runtime::tokio_rt().block_on(async {
            tls_cli.ping().await.expect("rediss PING");
            tls_cli.setex("k_tls", 60, "v_tls").await.expect("rediss SETEX");
            assert_eq!(
                tls_cli.get("k_tls").await.expect("rediss GET").as_deref(),
                Some("v_tls")
            );
            assert_eq!(tls_cli.del("k_tls").await.expect("rediss DEL"), 1);
        });
        mock_rediss.stop();

        // 6. Verify EDK C ABI dispatch for slots 321..=324 directly via COMMANDS[]
        unsafe {
            let mut obj_slot: *mut c_void = core::ptr::null_mut();
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = 0x0001_0001; // library compound data type (HttpServer)
            self_arg.value.compound_data = (&mut obj_slot as *mut *mut c_void) as *mut c_void;

            // Construct HttpServer via slot 25
            let mut ret = MDataInf::zeroed();
            (commands::COMMANDS[25].func)(&mut ret, 1, &mut self_arg);
            assert!(!obj_slot.is_null());

            // Slot 322: 挂载OpenAPI文档("/api-docs", "ABI Spec", "3.2.0", "desc")
            let p_path = edk::host::clone_text("/api-docs");
            let p_title = edk::host::clone_text("ABI Spec");
            let p_ver = edk::host::clone_text("3.2.0");
            let p_desc = edk::host::clone_text("desc");
            let mut args_322 = [self_arg, MDataInf::zeroed(), MDataInf::zeroed(), MDataInf::zeroed(), MDataInf::zeroed()];
            args_322[1].dt_data_type = SDT_TEXT;
            args_322[1].value.text_ptr = p_path;
            args_322[2].dt_data_type = SDT_TEXT;
            args_322[2].value.text_ptr = p_title;
            args_322[3].dt_data_type = SDT_TEXT;
            args_322[3].value.text_ptr = p_ver;
            args_322[4].dt_data_type = SDT_TEXT;
            args_322[4].value.text_ptr = p_desc;
            let mut ret_322 = MDataInf::zeroed();
            (commands::COMMANDS[322].func)(&mut ret_322, 5, args_322.as_mut_ptr());
            assert_eq!({ ret_322.value.bool_val }, 1);

            // Slot 321: 生成OpenAPIJSON("ABI Spec", "3.2.0", "desc", "https://abi.test")
            let p_url = edk::host::clone_text("https://abi.test");
            let mut args_321 = [self_arg, args_322[2], args_322[3], args_322[4], MDataInf::zeroed()];
            args_321[4].dt_data_type = SDT_TEXT;
            args_321[4].value.text_ptr = p_url;
            let mut ret_321 = MDataInf::zeroed();
            (commands::COMMANDS[321].func)(&mut ret_321, 5, args_321.as_mut_ptr());
            assert_eq!({ ret_321.dt_data_type }, SDT_TEXT);
            let spec_ptr = { ret_321.value.text_ptr };
            let spec_str = CStr::from_ptr(spec_ptr).to_str().unwrap();
            let parsed: serde_json::Value = serde_json::from_str(spec_str).unwrap();
            assert_eq!(parsed["openapi"], "3.0.3");
            assert_eq!(parsed["info"]["title"], "ABI Spec");
            assert_eq!(parsed["servers"][0]["url"], "https://abi.test");
            edk::host::free(spec_ptr as *mut c_void);

            // Slot 323 & 324: reject invalid URL via ABI -> returns false (0)
            let p_bad = edk::host::clone_text("bad://url");
            let mut args_323 = [self_arg, MDataInf::zeroed()];
            args_323[1].dt_data_type = SDT_TEXT;
            args_323[1].value.text_ptr = p_bad;
            let mut ret_323 = MDataInf::zeroed();
            (commands::COMMANDS[323].func)(&mut ret_323, 2, args_323.as_mut_ptr());
            assert_eq!({ ret_323.value.bool_val }, 0);

            let mut args_324 = [self_arg, args_323[1], MDataInf::zeroed(), MDataInf::zeroed()];
            args_324[2].dt_data_type = SDT_DOUBLE;
            args_324[2].value.double_val = 10.0;
            args_324[3].dt_data_type = SDT_DOUBLE;
            args_324[3].value.double_val = 20.0;
            let mut ret_324 = MDataInf::zeroed();
            (commands::COMMANDS[324].func)(&mut ret_324, 4, args_324.as_mut_ptr());
            assert_eq!({ ret_324.value.bool_val }, 0);

            // Destruct HttpServer via slot 26
            (commands::COMMANDS[26].func)(&mut ret, 1, &mut self_arg);
            edk::host::free(p_path as *mut c_void);
            edk::host::free(p_title as *mut c_void);
            edk::host::free(p_ver as *mut c_void);
            edk::host::free(p_desc as *mut c_void);
            edk::host::free(p_url as *mut c_void);
            edk::host::free(p_bad as *mut c_void);
        }

        srv_fallback.graceful_stop(1000);
        srv1.graceful_stop(1000);
        srv2.graceful_stop(1000);
        let _ = std::fs::remove_dir_all(&tmp_dir);
    }

    fn wait_mock_task_i64(tid: i64) -> i64 {
        let map = MOCK_TASKS.get().unwrap();
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = map.lock().unwrap();
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            g = cond.wait(g).unwrap();
        }
        g.get(&tid).and_then(|t| t.i64_val).unwrap_or(0)
    }

    #[test]
    fn test_ws_client_wss_auto_heartbeat_and_mass_concurrency() {
        use futures_util::{SinkExt, StreamExt};
        use std::sync::atomic::AtomicUsize;
        use tokio_tungstenite::tungstenite::Message;

        edk::host::set_notify_sys(Some(mock_notify_sys));
        runtime::ensure_rustls_provider();

        // 1. Verify TLS ClientConfig global OnceLock caching (shared Arc pointer)
        assert!(Arc::ptr_eq(
            &ws_client::secure_tls_config(),
            &ws_client::secure_tls_config()
        ));
        assert!(Arc::ptr_eq(
            &ws_client::insecure_tls_config(),
            &ws_client::insecure_tls_config()
        ));

        // 2. Spin up a local real TLS wss:// server using rcgen self-signed cert
        let certified = rcgen::generate_simple_self_signed(vec![
            "localhost".to_string(),
            "127.0.0.1".to_string(),
        ])
        .expect("generate self-signed cert");
        let cert_der = certified.cert.der().clone();
        let key_der = rustls::pki_types::PrivateKeyDer::Pkcs8(
            certified.key_pair.serialize_der().into(),
        );
        let tls_cfg = rustls::ServerConfig::builder()
            .with_no_client_auth()
            .with_single_cert(vec![cert_der], key_der)
            .expect("build ServerConfig");
        let tls_acceptor = tokio_rustls::TlsAcceptor::from(Arc::new(tls_cfg));

        let ping_count = Arc::new(AtomicUsize::new(0));
        let text_hb_count = Arc::new(AtomicUsize::new(0));
        let active_conns = Arc::new(AtomicUsize::new(0));
        let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);

        let rt = runtime::tokio_rt();
        let listener = rt
            .block_on(tokio::net::TcpListener::bind("127.0.0.1:0"))
            .expect("bind wss listener");
        let port = listener.local_addr().unwrap().port();
        let url = format!("wss://127.0.0.1:{port}/ws");

        let ping_srv = Arc::clone(&ping_count);
        let text_srv = Arc::clone(&text_hb_count);
        let active_srv = Arc::clone(&active_conns);
        rt.spawn(async move {
            loop {
                tokio::select! {
                    _ = stop_rx.changed() => break,
                    acc = listener.accept() => {
                        let Ok((tcp, _)) = acc else { break };
                        let _ = tcp.set_nodelay(true);
                        let acceptor = tls_acceptor.clone();
                        let p_cnt = Arc::clone(&ping_srv);
                        let t_cnt = Arc::clone(&text_srv);
                        let a_cnt = Arc::clone(&active_srv);
                        tokio::spawn(async move {
                            let Ok(tls_stream) = acceptor.accept(tcp).await else { return };
                            let Ok(mut ws) = tokio_tungstenite::accept_async_with_config(
                                tls_stream,
                                Some(ws_client::compact_ws_config()),
                            ).await else { return };
                            a_cnt.fetch_add(1, Ordering::Relaxed);
                            while let Some(Ok(msg)) = ws.next().await {
                                match msg {
                                    Message::Ping(p) => {
                                        p_cnt.fetch_add(1, Ordering::Relaxed);
                                        if ws.send(Message::Pong(p)).await.is_err() {
                                            break;
                                        }
                                    }
                                    Message::Text(t) => {
                                        if t.as_str() == "{\"op\":\"ping\"}" {
                                            t_cnt.fetch_add(1, Ordering::Relaxed);
                                            if ws.send(Message::Text("{\"op\":\"pong\"}".into())).await.is_err() {
                                                break;
                                            }
                                        } else if ws.send(Message::Text(t)).await.is_err() {
                                            break;
                                        }
                                    }
                                    Message::Close(_) => break,
                                    _ => {}
                                }
                            }
                            a_cnt.fetch_sub(1, Ordering::Relaxed);
                        });
                    }
                }
            }
        });

        // 3. Single wss:// connection: Ping auto-heartbeat -> live switch to Text heartbeat -> Drop auto-close
        {
            let cli = Arc::new(ws_client::WsClientInner::new());
            cli.set_insecure_tls(true);
            cli.set_auto_heartbeat(100, "hb-ping", false);
            assert!(cli.connect_sync(&url, "", 5000), "wss connect failed: {}", cli.last_error());
            assert!(cli.is_connected());

            std::thread::sleep(std::time::Duration::from_millis(360));
            assert!(
                ping_count.load(Ordering::Relaxed) >= 2,
                "expected >=2 Ping heartbeats, got {}",
                ping_count.load(Ordering::Relaxed)
            );

            // Live hot-switch to JSON text heartbeat while connected
            cli.set_auto_heartbeat(100, "{\"op\":\"ping\"}", true);
            let reply = cli.recv_text_sync(1500);
            assert_eq!(reply, "{\"op\":\"pong\"}");

            // Drop without explicit close() -> Weak refcount must allow immediate shutdown
            drop(cli);
        }
        for _ in 0..40 {
            if active_conns.load(Ordering::Relaxed) == 0 {
                break;
            }
            std::thread::sleep(std::time::Duration::from_millis(25));
        }
        assert_eq!(
            active_conns.load(Ordering::Relaxed),
            0,
            "dropping WsClientInner must cleanly close underlying wss task"
        );

        // 4. Mass concurrency stress: 256 concurrent wss:// connections with native auto-heartbeat
        text_hb_count.store(0, Ordering::Relaxed);
        const CONNS: usize = 256;
        let mut clients = Vec::with_capacity(CONNS);
        let mut connect_tids = Vec::with_capacity(CONNS);
        for _ in 0..CONNS {
            let cli = Arc::new(ws_client::WsClientInner::new());
            cli.set_insecure_tls(true);
            cli.set_auto_heartbeat(150, "{\"op\":\"ping\"}", true);
            let tid = cli.connect_async(&url, "", 10_000);
            assert!(tid > 0);
            clients.push(cli);
            connect_tids.push(tid);
        }
        for (i, tid) in connect_tids.into_iter().enumerate() {
            assert_eq!(
                wait_mock_task_i64(tid),
                1,
                "wss conn #{i} failed: {}",
                clients[i].last_error()
            );
            assert!(clients[i].is_connected());
        }

        // Wait for native auto-heartbeats across all 256 wss connections, then read via recv_text_async
        std::thread::sleep(std::time::Duration::from_millis(320));
        let mut recv_tids = Vec::with_capacity(CONNS);
        for cli in &clients {
            recv_tids.push(cli.recv_text_async(3000));
        }
        for (i, tid) in recv_tids.into_iter().enumerate() {
            assert_eq!(
                wait_mock_task_text(tid),
                "{\"op\":\"pong\"}",
                "wss conn #{i} missing pong heartbeat reply"
            );
        }
        assert!(
            text_hb_count.load(Ordering::Relaxed) >= CONNS,
            "expected >= {CONNS} text heartbeats, got {}",
            text_hb_count.load(Ordering::Relaxed)
        );

        // Verify EDK C ABI dispatch for slot 326 (置自动心跳)
        unsafe {
            let mut obj_slot: *mut c_void = core::ptr::null_mut();
            let mut self_arg = MDataInf::zeroed();
            self_arg.dt_data_type = 0x0001_0006; // WsClient
            self_arg.value.compound_data = (&mut obj_slot as *mut *mut c_void) as *mut c_void;
            let mut ret = MDataInf::zeroed();
            (commands::COMMANDS[157].func)(&mut ret, 1, &mut self_arg); // ctor
            assert!(!obj_slot.is_null());

            let p_hb = edk::host::clone_text("{\"op\":\"ping\"}");
            let mut args_326 = [self_arg, MDataInf::zeroed(), MDataInf::zeroed(), MDataInf::zeroed()];
            args_326[1].dt_data_type = SDT_INT;
            args_326[1].value.int_val = 15000;
            args_326[2].dt_data_type = SDT_TEXT;
            args_326[2].value.text_ptr = p_hb;
            args_326[3].dt_data_type = SDT_BOOL;
            args_326[3].value.bool_val = 1;
            let mut ret_326 = MDataInf::zeroed();
            (commands::COMMANDS[326].func)(&mut ret_326, 4, args_326.as_mut_ptr());
            assert_eq!({ ret_326.value.bool_val }, 1);

            (commands::COMMANDS[158].func)(&mut ret, 1, &mut self_arg); // dtor
            edk::host::free(p_hb as *mut c_void);
        }

        for cli in &clients {
            cli.close();
            assert!(!cli.is_connected());
        }
        drop(clients);
        let _ = stop_tx.send(true);
    }

    fn wait_mock_task_arc_or_err<T>(tid: i64) -> Result<Arc<T>, (i32, String)> {
        let map = MOCK_TASKS.get().unwrap();
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = map.lock().unwrap();
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            g = cond.wait(g).unwrap();
        }
        let Some(t) = g.get(&tid) else {
            return Err((-1, "missing task".to_string()));
        };
        if let Some((code, msg)) = &t.err {
            return Err((*code, msg.clone()));
        }
        let box_addr = t.raw_ptr.unwrap_or(0);
        assert!(box_addr != 0, "expected non-null compound box pointer");
        unsafe {
            let box_ptr = box_addr as *mut *mut c_void;
            let raw_arc = core::ptr::read_unaligned(box_ptr) as *const T;
            edk::host::free(box_ptr as *mut c_void);
            Ok(Arc::from_raw(raw_arc))
        }
    }

    #[test]
    fn test_http_client_concurrent_async_and_sync_request_response() {
        use tokio::io::{AsyncReadExt, AsyncWriteExt};

        edk::host::set_notify_sys(Some(mock_notify_sys));
        runtime::ensure_rustls_provider();

        let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);
        let rt = runtime::tokio_rt();
        let listener = rt
            .block_on(tokio::net::TcpListener::bind("127.0.0.1:0"))
            .expect("bind test http listener");
        let port = listener.local_addr().unwrap().port();

        // Keep-alive HTTP/1.1 test server:
        // - /item/<3k>   -> 200 OK JSON body
        // - /item/<3k+1> -> 201 Created raw binary body with NUL & non-UTF8 bytes
        // - /item/<3k+2> -> 404 Not Found text body (HTTP error, NOT transport error)
        // - /slow        -> sleeps 600ms to test client timeout (408 FALLIBLE)
        rt.spawn(async move {
            loop {
                tokio::select! {
                    _ = stop_rx.changed() => break,
                    acc = listener.accept() => {
                        let Ok((mut tcp, _)) = acc else { break };
                        let _ = tcp.set_nodelay(true);
                        tokio::spawn(async move {
                            let mut buf = vec![0u8; 4096];
                            loop {
                                let n = match tcp.read(&mut buf).await {
                                    Ok(0) | Err(_) => break,
                                    Ok(n) => n,
                                };
                                let req_str = String::from_utf8_lossy(&buf[..n]);
                                let first_line = req_str.lines().next().unwrap_or("");
                                let path = first_line.split_whitespace().nth(1).unwrap_or("/");
                                if path == "/slow" {
                                    tokio::time::sleep(std::time::Duration::from_millis(600)).await;
                                    let _ = tcp
                                        .write_all(b"HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nslow")
                                        .await;
                                    break;
                                }
                                let id_str = path.trim_start_matches("/item/");
                                let id: usize = id_str.parse().unwrap_or(0);
                                let (code, reason, ct, body): (u16, &str, &str, Vec<u8>) = match id % 3 {
                                    0 => (
                                        200,
                                        "OK",
                                        "application/json",
                                        format!("{{\"id\":{id},\"ok\":true}}").into_bytes(),
                                    ),
                                    1 => (
                                        201,
                                        "Created",
                                        "application/octet-stream",
                                        vec![0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF, (id & 0xFF) as u8],
                                    ),
                                    _ => (
                                        404,
                                        "Not Found",
                                        "text/plain",
                                        format!("not-found-{id}").into_bytes(),
                                    ),
                                };
                                let head = format!(
                                    "HTTP/1.1 {code} {reason}\r\nContent-Type: {ct}\r\nX-Req-Id: {id}\r\nContent-Length: {}\r\nConnection: keep-alive\r\n\r\n",
                                    body.len()
                                );
                                if tcp.write_all(head.as_bytes()).await.is_err()
                                    || tcp.write_all(&body).await.is_err()
                                {
                                    break;
                                }
                            }
                        });
                    }
                }
            }
        });

        // 1. Share ONE HttpClientInner across 64 concurrent async requests -> zero clobbering, exact binary/JSON/404!
        let cli = Arc::new(http_client::HttpClientInner::new());
        cli.set_timeout(5000);
        cli.set_default_header("X-Client", "openeasy-test");

        const N: usize = 64;
        let mut tids = Vec::with_capacity(N);
        for i in 0..N {
            let url = format!("http://127.0.0.1:{port}/item/{i}");
            let tid = cli.request_response_async("GET", &url, Vec::new(), "", "");
            assert!(tid > 0);
            tids.push((i, tid));
        }

        for (i, tid) in tids {
            let resp = wait_mock_task_arc_or_err::<http_client::HttpClientResponseInner>(tid)
                .unwrap_or_else(|e| panic!("req #{i} unexpected transport err: {e:?}"));
            assert_eq!(resp.header("X-Req-Id"), i.to_string());
            assert_eq!(resp.protocol(), "HTTP/1.1");
            assert_eq!(resp.error(), "");
            match i % 3 {
                0 => {
                    assert!(resp.is_ok());
                    assert_eq!(resp.status(), 200);
                    let v: serde_json::Value = serde_json::from_slice(resp.bytes()).unwrap();
                    assert_eq!(v["id"].as_u64(), Some(i as u64));
                    assert_eq!(v["ok"].as_bool(), Some(true));
                }
                1 => {
                    assert!(resp.is_ok());
                    assert_eq!(resp.status(), 201);
                    assert_eq!(
                        resp.bytes(),
                        &[0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF, (i & 0xFF) as u8]
                    );
                }
                _ => {
                    // HTTP 404 is returned normally as HttpClientResponseInner (NOT a transport error!)
                    assert!(!resp.is_ok());
                    assert_eq!(resp.status(), 404);
                    assert_eq!(resp.text().as_ref(), format!("not-found-{i}"));
                }
            }
        }

        // 2. Transport failure (unreachable port) triggers FALLIBLE complete_error(503)
        let err_tid = cli.request_response_async("GET", "http://127.0.0.1:1/unreachable", Vec::new(), "", "");
        let (err_code, err_msg) =
            wait_mock_task_arc_or_err::<http_client::HttpClientResponseInner>(err_tid)
                .expect_err("unreachable port must trigger FALLIBLE error");
        assert_eq!(err_code, 503);
        assert!(!err_msg.is_empty());

        // 3. Timeout triggers FALLIBLE complete_error(408)
        let fast_cli = Arc::new(http_client::HttpClientInner::new());
        fast_cli.set_timeout(180);
        let to_tid = fast_cli.request_response_async("GET", &format!("http://127.0.0.1:{port}/slow"), Vec::new(), "", "");
        let (to_code, to_msg) =
            wait_mock_task_arc_or_err::<http_client::HttpClientResponseInner>(to_tid)
                .expect_err("slow endpoint must trigger 408 timeout error");
        assert_eq!(to_code, 408);
        assert!(to_msg.contains("请求超时"), "unexpected timeout msg: {to_msg}");

        // 4. Synchronous request_response_sync: OK + transport error without throwing
        let sync_ok = cli.request_response_sync("GET", &format!("http://127.0.0.1:{port}/item/1"), Vec::new(), "", "");
        assert!(sync_ok.is_ok());
        assert_eq!(sync_ok.status(), 201);
        assert_eq!(sync_ok.bytes(), &[0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF, 1]);

        let sync_err = cli.request_response_sync("GET", "http://127.0.0.1:1/unreachable", Vec::new(), "", "");
        assert!(!sync_err.is_ok());
        assert_eq!(sync_err.status(), 0);
        assert!(!sync_err.error().is_empty());

        // 5. Verify EDK C ABI dispatch for slots 340 (sync 请求响应) and 330..=339 (HTTP客户端响应 getters)
        unsafe {
            let mut cli_slot: *mut c_void = core::ptr::null_mut();
            let mut cli_arg = MDataInf::zeroed();
            cli_arg.dt_data_type = local_type(3); // HttpClient
            cli_arg.value.compound_data = (&mut cli_slot as *mut *mut c_void) as *mut c_void;
            let mut ret = MDataInf::zeroed();
            (commands::COMMANDS[66].func)(&mut ret, 1, &mut cli_arg); // ctor
            assert!(!cli_slot.is_null());

            let p_m = edk::host::clone_text("GET");
            let p_u = edk::host::clone_text(&format!("http://127.0.0.1:{port}/item/0"));
            let mut args_340 = [cli_arg, MDataInf::zeroed(), MDataInf::zeroed()];
            args_340[1].dt_data_type = SDT_TEXT;
            args_340[1].value.text_ptr = p_m;
            args_340[2].dt_data_type = SDT_TEXT;
            args_340[2].value.text_ptr = p_u;
            let mut ret_340 = MDataInf::zeroed();
            (commands::COMMANDS[340].func)(&mut ret_340, 3, args_340.as_mut_ptr());
            assert_eq!({ ret_340.dt_data_type }, http_client::HTTP_CLIENT_RESP_TYPE);
            let resp_box = { ret_340.value.compound_data };
            assert!(!resp_box.is_null());

            let mut resp_arg = MDataInf::zeroed();
            resp_arg.dt_data_type = http_client::HTTP_CLIENT_RESP_TYPE;
            resp_arg.value.compound_data = resp_box;

            // Slot 330: 是否成功 -> true
            let mut r_ok = MDataInf::zeroed();
            (commands::COMMANDS[330].func)(&mut r_ok, 1, &mut resp_arg);
            assert_eq!({ r_ok.value.bool_val }, 1);

            // Slot 331: 取状态码 -> 200
            let mut r_st = MDataInf::zeroed();
            (commands::COMMANDS[331].func)(&mut r_st, 1, &mut resp_arg);
            assert_eq!({ r_st.value.int_val }, 200);

            // Slot 332: 取正文 -> {"id":0,"ok":true}
            let mut r_txt = MDataInf::zeroed();
            (commands::COMMANDS[332].func)(&mut r_txt, 1, &mut resp_arg);
            let s = CStr::from_ptr(r_txt.value.text_ptr).to_str().unwrap();
            assert_eq!(s, "{\"id\":0,\"ok\":true}");
            edk::host::free({ r_txt.value.text_ptr } as *mut c_void);

            // Slot 335: 取响应头("x-req-id") -> "0"
            let p_hk = edk::host::clone_text("x-req-id");
            let mut args_335 = [resp_arg, MDataInf::zeroed()];
            args_335[1].dt_data_type = SDT_TEXT;
            args_335[1].value.text_ptr = p_hk;
            let mut r_hv = MDataInf::zeroed();
            (commands::COMMANDS[335].func)(&mut r_hv, 2, args_335.as_mut_ptr());
            assert_eq!(CStr::from_ptr(r_hv.value.text_ptr).to_str().unwrap(), "0");
            edk::host::free({ r_hv.value.text_ptr } as *mut c_void);
            edk::host::free(p_hk as *mut c_void);

            // Destruct response via slot 328 and free box + destruct client via slot 67
            (commands::COMMANDS[328].func)(&mut ret, 1, &mut resp_arg);
            edk::host::free(resp_box);
            (commands::COMMANDS[67].func)(&mut ret, 1, &mut cli_arg);
            edk::host::free(p_m as *mut c_void);
            edk::host::free(p_u as *mut c_void);
        }

        let _ = stop_tx.send(true);
    }

    #[test]
    fn test_http_client_smart_headers_auto_content_type_and_form_encoding() {
        use tokio::io::{AsyncReadExt, AsyncWriteExt};

        edk::host::set_notify_sys(Some(mock_notify_sys));
        runtime::ensure_rustls_provider();

        // 1. Unit-check parse_header_pairs (JSON & classic text) + encode_json_to_form_urlencoded
        let j_pairs = runtime::parse_header_pairs(
            r#"{"Authorization":"Bearer tok","X-Num":42,"X-Flag":true,"X-Skip":null}"#,
        );
        assert!(j_pairs.iter().any(|(k, v)| k == "Authorization" && v == "Bearer tok"));
        assert!(j_pairs.iter().any(|(k, v)| k == "X-Num" && v == "42"));
        assert!(j_pairs.iter().any(|(k, v)| k == "X-Flag" && v == "true"));
        assert!(!j_pairs.iter().any(|(k, _)| k == "X-Skip"));

        let t_pairs = runtime::parse_header_pairs("Authorization: Bearer raw\r\nX-One: 1\n");
        assert_eq!(t_pairs.len(), 2);
        assert_eq!(t_pairs[0], ("Authorization".to_string(), "Bearer raw".to_string()));

        let form_bytes = runtime::encode_json_to_form_urlencoded(
            r#"{"name":"张三","age":18,"tags":["a","b"],"skip":null}"#.as_bytes(),
        )
        .expect("encode json to form");
        let form_str = String::from_utf8(form_bytes).unwrap();
        assert!(form_str.contains("name=%E5%BC%A0%E4%B8%89"), "got {form_str}");
        assert!(form_str.contains("age=18"), "got {form_str}");
        assert!(form_str.contains("tags=a&tags=b"), "got {form_str}");
        assert!(!form_str.contains("skip"), "got {form_str}");

        // 2. Live HTTP echo server returning {"ct": ..., "x_hdr": ..., "body": ...}
        let (stop_tx, mut stop_rx) = tokio::sync::watch::channel(false);
        let rt = runtime::tokio_rt();
        let listener = rt
            .block_on(tokio::net::TcpListener::bind("127.0.0.1:0"))
            .expect("bind echo listener");
        let port = listener.local_addr().unwrap().port();
        rt.spawn(async move {
            loop {
                tokio::select! {
                    _ = stop_rx.changed() => break,
                    acc = listener.accept() => {
                        let Ok((mut tcp, _)) = acc else { break };
                        let _ = tcp.set_nodelay(true);
                        tokio::spawn(async move {
                            let mut raw = Vec::new();
                            let mut tmp = [0u8; 2048];
                            let mut header_end = None;
                            let mut content_len = 0usize;
                            while let Ok(n) = tcp.read(&mut tmp).await {
                                if n == 0 { break; }
                                raw.extend_from_slice(&tmp[..n]);
                                if header_end.is_none() {
                                    if let Some(pos) = raw.windows(4).position(|w| w == b"\r\n\r\n") {
                                        header_end = Some(pos + 4);
                                        let hdr_str = String::from_utf8_lossy(&raw[..pos]);
                                        for l in hdr_str.lines() {
                                            if let Some((k, v)) = l.split_once(':') {
                                                if k.trim().eq_ignore_ascii_case("content-length") {
                                                    content_len = v.trim().parse().unwrap_or(0);
                                                }
                                            }
                                        }
                                    }
                                }
                                if let Some(he) = header_end {
                                    if raw.len() >= he + content_len {
                                        break;
                                    }
                                }
                            }
                            let Some(he) = header_end else { return };
                            let hdr_str = String::from_utf8_lossy(&raw[..he - 4]);
                            let mut ct = String::new();
                            let mut x_hdr = String::new();
                            for l in hdr_str.lines().skip(1) {
                                if let Some((k, v)) = l.split_once(':') {
                                    if k.trim().eq_ignore_ascii_case("content-type") {
                                        ct = v.trim().to_string();
                                    } else if k.trim().eq_ignore_ascii_case("x-custom") {
                                        x_hdr = v.trim().to_string();
                                    }
                                }
                            }
                            let body_str = String::from_utf8_lossy(&raw[he..he + content_len]).into_owned();
                            let json_out = serde_json::json!({
                                "ct": ct,
                                "x_custom": x_hdr,
                                "body": body_str,
                            })
                            .to_string();
                            let resp = format!(
                                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                                json_out.len(),
                                json_out
                            );
                            let _ = tcp.write_all(resp.as_bytes()).await;
                        });
                    }
                }
            }
        });

        let cli = Arc::new(http_client::HttpClientInner::new());
        let url = format!("http://127.0.0.1:{port}/echo");

        // A. Text body + JSON headers -> auto text/plain; charset=utf-8
        let r_txt = cli.request_response_sync_kind(
            "POST",
            &url,
            b"hello world".to_vec(),
            runtime::BodyKind::Text,
            "",
            r#"{"X-Custom":"from-json-hdr"}"#,
        );
        let j_txt: serde_json::Value = serde_json::from_slice(r_txt.bytes()).unwrap();
        assert_eq!(j_txt["ct"], "text/plain; charset=utf-8");
        assert_eq!(j_txt["x_custom"], "from-json-hdr");
        assert_eq!(j_txt["body"], "hello world");

        // B. JSON body without CT -> auto application/json; charset=utf-8
        let r_json = cli.request_response_sync_kind(
            "POST",
            &url,
            br#"{"sku":"PRO"}"#.to_vec(),
            runtime::BodyKind::Json,
            "",
            "X-Custom: from-text-hdr",
        );
        let j_json: serde_json::Value = serde_json::from_slice(r_json.bytes()).unwrap();
        assert_eq!(j_json["ct"], "application/json; charset=utf-8");
        assert_eq!(j_json["x_custom"], "from-text-hdr");
        assert_eq!(j_json["body"], r#"{"sku":"PRO"}"#);

        // C. Binary body without CT -> auto application/octet-stream
        let r_bin = cli.request_response_sync_kind(
            "POST",
            &url,
            vec![1u8, 2, 3, 4],
            runtime::BodyKind::Binary,
            "",
            "",
        );
        let j_bin: serde_json::Value = serde_json::from_slice(r_bin.bytes()).unwrap();
        assert_eq!(j_bin["ct"], "application/octet-stream");

        // D. JSON body + Content-Type: application/x-www-form-urlencoded (passed via JSON headers!) -> auto & form encoding
        let r_form = cli.request_response_sync_kind(
            "POST",
            &url,
            r#"{"user":"张三","role":"admin"}"#.as_bytes().to_vec(),
            runtime::BodyKind::Json,
            "",
            r#"{"Content-Type":"application/x-www-form-urlencoded","X-Custom":"form-mode"}"#,
        );
        let j_form: serde_json::Value = serde_json::from_slice(r_form.bytes()).unwrap();
        assert_eq!(j_form["ct"], "application/x-www-form-urlencoded");
        assert_eq!(j_form["x_custom"], "form-mode");
        let b = j_form["body"].as_str().unwrap();
        assert!(b.contains("user=%E5%BC%A0%E4%B8%89") && b.contains("role=admin"), "got {b}");

        let _ = stop_tx.send(true);
    }
}
