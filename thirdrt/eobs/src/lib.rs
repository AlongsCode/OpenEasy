//! 可观测性支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libeobs_static.a` 同源编译）。

pub mod commands;
pub mod logger;
pub mod metrics;
pub mod runtime;
pub mod types;

fn eobs_on_notify(
    msg: edk::abi::NotifyLib,
    _p1: edk::abi::NotifyParam,
    _p2: edk::abi::NotifyParam,
) -> edk::abi::NotifyRet {
    if msg == edk::abi::NotifyLib::FREE_LIB_DATA {
        logger::shutdown_all_loggers();
        return edk::abi::notify_result::OK;
    }
    edk::abi::notify_result::ERR
}

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "eobs_ProcessNotifyLib",
    guid: "b4d7c2905f3a4e189a6c8e2d1b7f4a04",
    name: "可观测性支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台可观测性支持库（v1.0）：提供结构化滚动日志记录器（JSON/文本、有界通道后台写盘、按天与按大小滚动清理、线程级 trace_id 自动注入）以及无锁并发 Prometheus 指标注册表（Counter/Gauge/Histogram、Prometheus 0.0.4 文本导出直挂 /metrics、原生 JSON 快照导出）。",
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
        "advapi32.lib"
    ],
    categories: (1, "0000可观测性\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
    on_notify: eobs_on_notify,
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::size_of;
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::HashMap;
    use std::ffi::CString;
    use std::fs;
    use std::path::{Path, PathBuf};
    use std::sync::{Arc, Mutex, OnceLock};
    use std::thread;

    use chrono::{Local, TimeZone};
    use edk::abi::*;
    use serde_json::Value;

    use crate::logger::{
        clear_trace_id, format_log_line, generate_trace_id, get_trace_id, parse_log_filename,
        set_trace_id, LogFormat, LogLevel, LoggerConfig, LoggerInner,
    };
    use crate::metrics::{MetricsRegistryInner, DEFAULT_HTTP_BUCKETS};

    // ========================================================================
    // Mock Host Allocator + Mock JsonVTable
    // ========================================================================

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    #[repr(C)]
    struct MockJsonNode {
        header: JsonHandle,
        raw: String,
    }

    unsafe extern "C" fn mock_json_create_null() -> *mut JsonHandle {
        let b = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            raw: "null".to_owned(),
        });
        Box::into_raw(b) as *mut JsonHandle
    }

    unsafe extern "C" fn mock_json_retain(h: *mut JsonHandle) -> *mut JsonHandle {
        if h.is_null() {
            return ptr::null_mut();
        }
        let node = &*(h as *const MockJsonNode);
        let cloned = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            raw: node.raw.clone(),
        });
        Box::into_raw(cloned) as *mut JsonHandle
    }

    unsafe extern "C" fn mock_json_release(h: *mut JsonHandle) {
        if !h.is_null() {
            drop(Box::from_raw(h as *mut MockJsonNode));
        }
    }

    unsafe extern "C" fn mock_json_deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
        mock_json_retain(h as *mut JsonHandle)
    }

    unsafe extern "C" fn mock_json_detach(h: *mut JsonHandle) -> *mut JsonHandle {
        h
    }

    unsafe extern "C" fn mock_json_kind(_h: *const JsonHandle) -> JsonKind {
        JsonKind::OBJECT
    }

    unsafe extern "C" fn mock_json_size(_h: *const JsonHandle) -> usize {
        0
    }

    unsafe extern "C" fn mock_json_equals(_a: *const JsonHandle, _b: *const JsonHandle) -> Bool {
        0
    }

    unsafe extern "C" fn mock_json_parse(
        slot: *mut *mut JsonHandle,
        utf8: *const c_char,
        len: usize,
        _err_cb: Option<PfnJsonSink>,
        _err_ctx: *mut c_void,
    ) -> Bool {
        if slot.is_null() || utf8.is_null() {
            return 0;
        }
        let s = String::from_utf8_lossy(core::slice::from_raw_parts(utf8 as *const u8, len))
            .into_owned();
        if serde_json::from_str::<Value>(&s).is_err() {
            return 0;
        }
        if !(*slot).is_null() {
            mock_json_release(*slot);
        }
        let node = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            raw: s,
        });
        *slot = Box::into_raw(node) as *mut JsonHandle;
        1
    }

    unsafe extern "C" fn mock_json_stringify(
        h: *const JsonHandle,
        _indent: i32,
        out_cb: Option<PfnJsonSink>,
        out_ctx: *mut c_void,
    ) -> Bool {
        if h.is_null() {
            return 0;
        }
        let node = &*(h as *const MockJsonNode);
        if let Some(cb) = out_cb {
            cb(node.raw.as_ptr() as *const c_char, node.raw.len(), out_ctx);
        }
        1
    }

    unsafe extern "C" fn stub_set_slot(_slot: *mut *mut JsonHandle) {}
    unsafe extern "C" fn stub_set_bool(_slot: *mut *mut JsonHandle, _v: Bool) {}
    unsafe extern "C" fn stub_set_i64(_slot: *mut *mut JsonHandle, _v: i64) {}
    unsafe extern "C" fn stub_set_u64(_slot: *mut *mut JsonHandle, _v: u64) {}
    unsafe extern "C" fn stub_set_f64(_slot: *mut *mut JsonHandle, _v: f64) {}
    unsafe extern "C" fn stub_set_str(_slot: *mut *mut JsonHandle, _s: *const c_char, _l: usize) {}
    unsafe extern "C" fn stub_set_bytes(_slot: *mut *mut JsonHandle, _b: *const Byte, _l: usize) {}
    unsafe extern "C" fn stub_get_bool(_h: *const JsonHandle, _o: *mut Bool) -> Bool {
        0
    }
    unsafe extern "C" fn stub_get_i64(_h: *const JsonHandle, _o: *mut i64) -> Bool {
        0
    }
    unsafe extern "C" fn stub_get_u64(_h: *const JsonHandle, _o: *mut u64) -> Bool {
        0
    }
    unsafe extern "C" fn stub_get_f64(_h: *const JsonHandle, _o: *mut f64) -> Bool {
        0
    }
    unsafe extern "C" fn stub_get_sink(
        _h: *const JsonHandle,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_obj_has(_h: *const JsonHandle, _k: *const c_char, _l: usize) -> Bool {
        0
    }
    unsafe extern "C" fn stub_obj_get(
        _h: *const JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn stub_obj_set(
        _slot: *mut *mut JsonHandle,
        _k: *const c_char,
        _l: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_obj_remove(
        _slot: *mut *mut JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_obj_key_at(
        _h: *const JsonHandle,
        _idx: usize,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_obj_val_at(
        _h: *const JsonHandle,
        _idx: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn stub_obj_merge(
        _slot: *mut *mut JsonHandle,
        _src: *const JsonHandle,
        _ow: Bool,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_arr_get(_h: *const JsonHandle, _idx: usize) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn stub_arr_set(
        _slot: *mut *mut JsonHandle,
        _idx: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_arr_push(_slot: *mut *mut JsonHandle, _v: *const JsonHandle) -> Bool {
        0
    }
    unsafe extern "C" fn stub_arr_insert(
        _slot: *mut *mut JsonHandle,
        _idx: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_arr_remove(_slot: *mut *mut JsonHandle, _idx: usize) -> Bool {
        0
    }
    unsafe extern "C" fn stub_path_get(
        _h: *const JsonHandle,
        _p: *const c_char,
        _l: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn stub_path_set(
        _slot: *mut *mut JsonHandle,
        _p: *const c_char,
        _l: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn stub_path_remove(
        _slot: *mut *mut JsonHandle,
        _p: *const c_char,
        _l: usize,
    ) -> Bool {
        0
    }

    static MOCK_JSON_VTABLE: JsonVTable = JsonVTable {
        abi_version: JSON_ABI_VERSION,
        struct_size: size_of::<JsonVTable>() as u32,
        create_null: mock_json_create_null,
        retain: mock_json_retain,
        release: mock_json_release,
        deep_clone: mock_json_deep_clone,
        detach: mock_json_detach,
        kind: mock_json_kind,
        size: mock_json_size,
        equals: mock_json_equals,
        parse: mock_json_parse,
        stringify: mock_json_stringify,
        set_null: stub_set_slot,
        set_bool: stub_set_bool,
        set_i64: stub_set_i64,
        set_u64: stub_set_u64,
        set_double: stub_set_f64,
        set_string: stub_set_str,
        set_bytes: stub_set_bytes,
        set_empty_array: stub_set_slot,
        set_empty_object: stub_set_slot,
        get_bool: stub_get_bool,
        get_i64: stub_get_i64,
        get_u64: stub_get_u64,
        get_double: stub_get_f64,
        get_string: stub_get_sink,
        get_bytes: stub_get_sink,
        obj_has: stub_obj_has,
        obj_get: stub_obj_get,
        obj_set: stub_obj_set,
        obj_remove: stub_obj_remove,
        obj_key_at: stub_obj_key_at,
        obj_val_at: stub_obj_val_at,
        obj_merge: stub_obj_merge,
        arr_get: stub_arr_get,
        arr_set: stub_arr_set,
        arr_push: stub_arr_push,
        arr_insert: stub_arr_insert,
        arr_remove: stub_arr_remove,
        path_get: stub_path_get,
        path_set: stub_path_set,
        path_remove: stub_path_remove,
    };

    unsafe extern "system" fn mock_notify_sys(
        msg: NotifySys,
        p1: NotifyParam,
        _p2: NotifyParam,
    ) -> NotifyRet {
        if msg == NotifySys::NAS_GET_JSON_VTABLE {
            return notify_ptr(&MOCK_JSON_VTABLE);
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

    fn make_null_arg() -> MDataInf {
        MDataInf::zeroed()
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

    fn make_f64_arg(v: f64) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_DOUBLE;
        m.value.double_val = v;
        m
    }

    fn make_bool_arg(v: bool) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BOOL;
        m.value.bool_val = if v { 1 } else { 0 };
        m
    }

    fn take_ret_text(ret: &MDataInf) -> String {
        let slot = unsafe { ptr::read_unaligned(ret as *const MDataInf) };
        let p = unsafe { slot.value.text_ptr };
        if p.is_null() {
            return String::new();
        }
        let s = unsafe { CStr::from_ptr(p).to_string_lossy().into_owned() };
        edk::host::free(p as *mut c_void);
        s
    }

    fn take_ret_bool(ret: &MDataInf) -> bool {
        let slot = unsafe { ptr::read_unaligned(ret as *const MDataInf) };
        unsafe { slot.value.bool_val != 0 }
    }

    fn take_ret_json(ret: &MDataInf) -> String {
        let slot = unsafe { ptr::read_unaligned(ret as *const MDataInf) };
        let dt = slot.dt_data_type;
        assert_eq!(dt, JSON_DATA_TYPE);
        let box_ptr = unsafe { slot.value.compound_data as *mut JsonBox };
        assert!(!box_ptr.is_null());
        let h = unsafe { (*box_ptr).handle };
        assert!(!h.is_null());
        let node = unsafe { &*(h as *const MockJsonNode) };
        let s = node.raw.clone();
        unsafe { mock_json_release(h) };
        edk::host::free(box_ptr as *mut c_void);
        s
    }

    struct TempDirGuard(PathBuf);

    impl TempDirGuard {
        fn new(label: &str) -> Self {
            let dir = std::env::temp_dir()
                .join(format!("eobs_test_{}_{}", label, uuid::Uuid::new_v4().simple()));
            fs::create_dir_all(&dir).unwrap();
            Self(dir)
        }

        fn path(&self) -> &Path {
            &self.0
        }
    }

    impl Drop for TempDirGuard {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    // ========================================================================
    // Test 1: Metadata, Android Flags & commands.tsv 1-to-1 Parity
    // ========================================================================

    #[test]
    fn verify_metadata_types_and_commands_tsv_parity() {
        let info = unsafe { &*edk_lib_info() };
        let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
        let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
        assert_eq!(guid, "b4d7c2905f3a4e189a6c8e2d1b7f4a04");
        assert_eq!(name, "可观测性支持库");
        assert_eq!(
            (info.major_version, info.minor_version, info.build_number),
            (1, 0, 0)
        );
        assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
        assert_eq!(
            (info.rq_sys_krnl_lib_major_ver, info.rq_sys_krnl_lib_minor_ver),
            (1, 0)
        );
        assert!(info.state.contains(LibState::OS_WIN));
        assert!(info.state.contains(LibState::OS_LINUX));
        assert!(info.state.contains(LibState::OS_ANDROID));
        assert_eq!(info.data_type_count, 2);
        assert_eq!(info.cmd_count, 29);
        assert_eq!(commands::COMMANDS.len(), 29);

        // Verify Android opt-in on all exported types and commands
        for ty in &EXPORTED_TYPES {
            assert!(ty.state.contains(DataTypeState::OS_WIN));
            assert!(ty.state.contains(DataTypeState::OS_LINUX));
            assert!(ty.state.contains(DataTypeState::OS_ANDROID));
            assert_eq!(ty.element_count, 1);
            unsafe {
                assert_eq!((*ty.element_begin).data_type, SDT_INT_PTR);
            }
        }
        for cmd in &EXPORTED_COMMANDS {
            assert!(cmd.info.state.contains(CommandState::OS_WIN));
            assert!(cmd.info.state.contains(CommandState::OS_LINUX));
            assert!(cmd.info.state.contains(CommandState::OS_ANDROID));
        }

        // Type 0: 日志记录器 (slots 0..=11)
        let log_ty = &EXPORTED_TYPES[0];
        assert_eq!(
            unsafe { CStr::from_ptr(log_ty.name).to_str().unwrap() },
            "日志记录器"
        );
        assert_eq!(log_ty.cmd_count, 12);
        unsafe {
            let slots = core::slice::from_raw_parts(log_ty.cmds_index, log_ty.cmd_count as usize);
            for (i, &slot) in slots.iter().enumerate() {
                assert_eq!(slot, i as i32);
            }
        }
        assert!(commands::COMMANDS[0].info.state.contains(CommandState::OBJECT_CONSTRUCT));
        assert!(commands::COMMANDS[1].info.state.contains(CommandState::OBJECT_FREE));
        assert!(commands::COMMANDS[2].info.state.contains(CommandState::OBJECT_COPY));

        // Type 1: 指标注册表 (slots 12..=24)
        let met_ty = &EXPORTED_TYPES[1];
        assert_eq!(
            unsafe { CStr::from_ptr(met_ty.name).to_str().unwrap() },
            "指标注册表"
        );
        assert_eq!(met_ty.cmd_count, 13);
        unsafe {
            let slots = core::slice::from_raw_parts(met_ty.cmds_index, met_ty.cmd_count as usize);
            for (i, &slot) in slots.iter().enumerate() {
                assert_eq!(slot, (12 + i) as i32);
            }
        }
        assert!(commands::COMMANDS[12].info.state.contains(CommandState::OBJECT_CONSTRUCT));
        assert!(commands::COMMANDS[13].info.state.contains(CommandState::OBJECT_FREE));
        assert!(commands::COMMANDS[14].info.state.contains(CommandState::OBJECT_COPY));

        // Verify commands.tsv 1-to-1 symbol & metadata parity
        let tsv_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("commands.tsv");
        let tsv = fs::read_to_string(&tsv_path).expect("read commands.tsv");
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
            let eg = unsafe { CStr::from_ptr(cmd.info.eg_name).to_str().unwrap() };
            assert!(sym.starts_with("eobs_fn"), "symbol {sym} must start with eobs_fn");
            assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
            assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
            assert_eq!(rows[idx][2], eg, "eg_name mismatch at {idx}");
            assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
            let expected_owner = if idx <= 11 {
                "0"
            } else if idx <= 24 {
                "1"
            } else {
                "-"
            };
            assert_eq!(rows[idx][5], expected_owner, "owner_type mismatch at {idx}");
        }
    }

    // ========================================================================
    // Test 2: Logger JSON & Text Formatting, Level Filtering, Trace Injection
    // ========================================================================

    #[test]
    fn logger_formatting_levels_and_trace_context() {
        // Level parsing (case-insensitive English + Chinese)
        assert_eq!(LogLevel::parse("debug"), Some(LogLevel::Debug));
        assert_eq!(LogLevel::parse("DEBUG"), Some(LogLevel::Debug));
        assert_eq!(LogLevel::parse("调试"), Some(LogLevel::Debug));
        assert_eq!(LogLevel::parse("info"), Some(LogLevel::Info));
        assert_eq!(LogLevel::parse("信息"), Some(LogLevel::Info));
        assert_eq!(LogLevel::parse("WARN"), Some(LogLevel::Warn));
        assert_eq!(LogLevel::parse("warning"), Some(LogLevel::Warn));
        assert_eq!(LogLevel::parse("警告"), Some(LogLevel::Warn));
        assert_eq!(LogLevel::parse("error"), Some(LogLevel::Error));
        assert_eq!(LogLevel::parse("错误"), Some(LogLevel::Error));
        assert_eq!(LogLevel::parse("bogus"), None);

        // JSON format (single-line NDJSON with extra fields & trace_id)
        let ts = Local::now();
        let json_line = format_log_line(
            LogFormat::Json,
            ts,
            LogLevel::Warn,
            Some("trace-abc-123"),
            "line1\nline2",
            Some(r#"{"user_id":42,"path":"/api/orders","ok":true}"#),
        );
        assert!(json_line.ends_with('\n'));
        assert_eq!(
            json_line.matches('\n').count(),
            1,
            "JSON log entry must be strictly single-line"
        );
        let parsed: Value = serde_json::from_str(json_line.trim()).unwrap();
        assert_eq!(parsed["level"], "warn");
        assert_eq!(parsed["trace_id"], "trace-abc-123");
        assert_eq!(parsed["msg"], "line1\nline2");
        assert_eq!(parsed["user_id"], 42);
        assert_eq!(parsed["path"], "/api/orders");
        assert_eq!(parsed["ok"], true);
        assert!(parsed["timestamp"].as_str().unwrap().contains('T'));

        // Non-JSON extra fields fallback safely into raw_fields
        let bad_extra_line = format_log_line(
            LogFormat::Json,
            ts,
            LogLevel::Error,
            None,
            "oops",
            Some("not-json"),
        );
        let parsed_bad: Value = serde_json::from_str(bad_extra_line.trim()).unwrap();
        assert_eq!(parsed_bad["raw_fields"], "not-json");
        assert!(parsed_bad.get("trace_id").is_none());

        // Text format
        let text_line = format_log_line(
            LogFormat::Text,
            ts,
            LogLevel::Info,
            Some("tid-99"),
            "hello world",
            Some(r#"{"b":"has space","a":7}"#),
        );
        assert!(text_line.contains("[INFO]"));
        assert!(text_line.contains("[trace=tid-99]"));
        assert!(text_line.contains("hello world"));
        assert!(text_line.contains("a=7"));
        assert!(text_line.contains("b=\"has space\""));
        assert!(text_line.ends_with('\n'));

        // Thread-local trace_id isolation + file logging level filtering
        let tmp = TempDirGuard::new("level_trace");
        let logger = LoggerInner::new_arc();
        assert!(logger.configure(
            Some(tmp.path().to_str().unwrap()),
            Some("svc"),
            Some("json"),
            Some("警告"),
            Some(10),
            Some(5),
            Some(false),
        ));

        clear_trace_id();
        assert_eq!(get_trace_id(), "");
        let tid = generate_trace_id();
        assert_eq!(tid.len(), 32);
        assert!(tid.chars().all(|c| c.is_ascii_hexdigit()));
        set_trace_id(&tid);
        assert_eq!(get_trace_id(), tid);

        // Debug & Info should be filtered out at WARN level
        logger.log(LogLevel::Debug, "filtered-debug", None);
        logger.log(LogLevel::Info, "filtered-info", None);
        logger.log(LogLevel::Warn, "kept-warn", Some(r#"{"step":1}"#));

        // Spawn another thread with its own independent trace_id
        let logger_clone = Arc::clone(&logger);
        let h = thread::spawn(move || {
            assert_eq!(get_trace_id(), "");
            set_trace_id("worker-trace-001");
            logger_clone.log(LogLevel::Error, "from-worker", None);
            clear_trace_id();
        });
        h.join().unwrap();

        // Dynamically lower level to debug and verify debug now passes
        assert!(logger.set_level("debug"));
        logger.log(LogLevel::Debug, "now-kept-debug", None);
        clear_trace_id();
        logger.log(LogLevel::Info, "no-trace", None);

        logger.flush();
        logger.close();

        let today = Local::now().format("%Y-%m-%d").to_string();
        let content = fs::read_to_string(tmp.path().join(format!("svc-{today}.log"))).unwrap();
        let lines: Vec<Value> = content
            .lines()
            .map(|l| serde_json::from_str(l).unwrap())
            .collect();
        assert_eq!(lines.len(), 4);
        assert!(lines.iter().all(|v| v["msg"] != "filtered-debug" && v["msg"] != "filtered-info"));
        let warn_entry = lines.iter().find(|v| v["msg"] == "kept-warn").unwrap();
        assert_eq!(warn_entry["trace_id"], tid);
        assert_eq!(warn_entry["step"], 1);
        let worker_entry = lines.iter().find(|v| v["msg"] == "from-worker").unwrap();
        assert_eq!(worker_entry["trace_id"], "worker-trace-001");
        let debug_entry = lines.iter().find(|v| v["msg"] == "now-kept-debug").unwrap();
        assert_eq!(debug_entry["level"], "debug");
        assert_eq!(debug_entry["trace_id"], tid);
        let no_trace = lines.iter().find(|v| v["msg"] == "no-trace").unwrap();
        assert!(no_trace.get("trace_id").is_none());
    }

    // ========================================================================
    // Test 3: Size & Daily Rolling Rotation, Pruning, Flush, Close & FREE_LIB_DATA
    // ========================================================================

    #[test]
    fn logger_size_and_daily_rotation_pruning_and_shutdown() {
        assert_eq!(
            parse_log_filename("app-2026-12-30.log", "app"),
            Some(("2026-12-30".to_owned(), 0))
        );
        assert_eq!(
            parse_log_filename("app-2026-12-30.2.log", "app"),
            Some(("2026-12-30".to_owned(), 2))
        );
        assert_eq!(parse_log_filename("other-2026-12-30.log", "app"), None);
        assert_eq!(parse_log_filename("app-2026-12-30.0.log", "app"), None);
        assert_eq!(parse_log_filename("README.txt", "app"), None);

        // 1) Size-based rotation + pruning (keep max 3 files) + preserve unrelated file
        let tmp = TempDirGuard::new("size_roll");
        let unrelated = tmp.path().join("keep_me.txt");
        fs::write(&unrelated, "do not touch").unwrap();

        let logger = LoggerInner::new_arc();
        assert!(logger.apply_config(LoggerConfig {
            log_dir: Some(tmp.path().to_path_buf()),
            prefix: "roll".to_owned(),
            format: LogFormat::Json,
            min_level: LogLevel::Debug,
            max_file_bytes: 300,
            max_files: 3,
            console: false,
        }));

        // Write 30 messages (~100B each => ~3000B total => ~10 rotations)
        for i in 0..30 {
            logger.log(
                LogLevel::Info,
                &format!("rotation-event-{i:02}-payload-padding-xxxxxxxxxxxx"),
                Some(r#"{"kind":"roll_test"}"#),
            );
        }
        logger.flush();

        let today = Local::now().format("%Y-%m-%d").to_string();
        let mut log_files: Vec<String> = fs::read_dir(tmp.path())
            .unwrap()
            .filter_map(|e| e.ok())
            .filter_map(|e| e.file_name().to_str().map(ToOwned::to_owned))
            .filter(|n| n.starts_with("roll-") && n.ends_with(".log"))
            .collect();
        log_files.sort();
        assert_eq!(
            log_files,
            vec![
                format!("roll-{today}.1.log"),
                format!("roll-{today}.2.log"),
                format!("roll-{today}.log"),
            ],
            "must keep exactly active + .1 + .2 and prune .3+"
        );
        assert!(unrelated.exists(), "unrelated file must not be pruned");

        // Every line in every kept file must be valid JSON, and latest message is in active file
        let active_text = fs::read_to_string(tmp.path().join(format!("roll-{today}.log"))).unwrap();
        assert!(active_text.contains("rotation-event-29"));
        for fname in &log_files {
            let body = fs::read_to_string(tmp.path().join(fname)).unwrap();
            assert!(!body.is_empty());
            for line in body.lines() {
                let _: Value = serde_json::from_str(line).expect("valid NDJSON line");
            }
        }

        // Verify FREE_LIB_DATA drains and shuts down active logger cleanly
        logger.log(LogLevel::Info, "final-before-free", None);
        assert_eq!(
            eobs_on_notify(NotifyLib::FREE_LIB_DATA, 0, 0),
            notify_result::OK
        );
        let active_after =
            fs::read_to_string(tmp.path().join(format!("roll-{today}.log"))).unwrap();
        assert!(active_after.contains("final-before-free"));

        // 2) Daily rotation + pruning across 4 dates (keep max 2 files)
        let tmp_daily = TempDirGuard::new("daily_roll");
        let daily_logger = LoggerInner::new_arc();
        assert!(daily_logger.apply_config(LoggerConfig {
            log_dir: Some(tmp_daily.path().to_path_buf()),
            prefix: "day".to_owned(),
            format: LogFormat::Text,
            min_level: LogLevel::Info,
            max_file_bytes: 1024 * 1024,
            max_files: 2,
            console: false,
        }));

        for day in 26..=29 {
            let ts = Local
                .with_ymd_and_hms(2026, 12, day, 12, 0, 0)
                .single()
                .unwrap();
            daily_logger.log_at(LogLevel::Info, &format!("msg-day-{day}"), None, ts);
        }
        daily_logger.close();
        // Idempotent second close
        daily_logger.close();

        let mut day_files: Vec<String> = fs::read_dir(tmp_daily.path())
            .unwrap()
            .filter_map(|e| e.ok())
            .filter_map(|e| e.file_name().to_str().map(ToOwned::to_owned))
            .filter(|n| n.starts_with("day-") && n.ends_with(".log"))
            .collect();
        day_files.sort();
        // Note: initial open creates today's file; if today > 2026-12-29 it stays newest,
        // otherwise 2026-12-28 & 2026-12-29 stay newest. In all cases total <= 2!
        assert!(
            day_files.len() <= 2,
            "daily pruning must retain at most 2 files, got: {day_files:?}"
        );
        assert!(
            day_files.iter().any(|f| f.contains("2026-12-29")),
            "latest logged date 2026-12-29 must be retained: {day_files:?}"
        );
    }

    // ========================================================================
    // Test 4: Prometheus Counter / Gauge / Histogram, 0.0.4 Format & JSON Export
    // ========================================================================

    #[test]
    fn metrics_counter_gauge_histogram_prometheus_004_and_json() {
        let reg = MetricsRegistryInner::new();

        // Validation & type-conflict checks
        assert!(!reg.register_counter("", Some("empty")));
        assert!(!reg.register_counter("bad name!", Some("invalid")));
        assert!(reg.register_counter("http_requests_total", Some("Total HTTP\nrequests \\ count")));
        assert!(reg.register_counter("http_requests_total", Some("Total HTTP\nrequests \\ count"))); // idempotent
        assert!(!reg.register_gauge("http_requests_total", Some("conflict")));
        assert!(!reg.register_histogram("http_requests_total", None, None));

        // Counter increments with canonical label ordering + escaping
        reg.counter_inc(
            "http_requests_total",
            1.0,
            Some(r#"{"status":"200","method":"GET","path":"/a\"b\\c\nd"}"#),
        );
        reg.counter_inc(
            "http_requests_total",
            2.5,
            Some(r#"{"path":"/a\"b\\c\nd","method":"GET","status":200}"#),
        );
        // Negative / NaN increments are ignored for monotonic counter
        reg.counter_inc(
            "http_requests_total",
            -5.0,
            Some(r#"{"method":"GET","status":"200","path":"/a\"b\\c\nd"}"#),
        );
        reg.counter_inc("http_requests_total", f64::NAN, None);

        // Gauge set + add/sub
        assert!(reg.register_gauge("active_connections", Some("Current active connections")));
        reg.gauge_set("active_connections", 10.0, None);
        reg.gauge_add("active_connections", -3.5, None);
        reg.gauge_add("active_connections", 1.5, Some(r#"{"pool":"main"}"#));

        // Histogram with custom unsorted/duplicate buckets + invalid bucket rejection
        assert!(!reg.register_histogram("bad_hist", None, Some("not-json")));
        assert!(reg.register_histogram(
            "http_latency_seconds",
            Some("Request latency"),
            Some("[0.5, 0.1, 0.5, 1.0]"),
        ));
        // Observations: 0.05 (<=0.1), 0.1 (<=0.1), 0.3 (<=0.5), 2.0 (>1.0)
        // Also ensure user "le" label is stripped so it never collides with bucket le
        for v in [0.05, 0.1, 0.3, 2.0] {
            reg.histogram_observe(
                "http_latency_seconds",
                v,
                Some(r#"{"route":"/pay","le":"bogus"}"#),
            );
        }

        // Default HTTP buckets histogram
        assert!(reg.register_histogram("default_http_dur", Some("Default buckets"), None));
        reg.histogram_observe("default_http_dur", 0.02, None);

        // Verify strict Prometheus 0.0.4 exposition text
        let prom = reg.export_prometheus();
        assert!(!prom.contains('\r'), "Prometheus 0.0.4 requires LF only");
        assert!(prom.ends_with('\n'));

        // Exact lines check
        assert!(prom.contains("# HELP active_connections Current active connections\n"));
        assert!(prom.contains("# TYPE active_connections gauge\n"));
        assert!(prom.contains("active_connections 6.5\n"));
        assert!(prom.contains("active_connections{pool=\"main\"} 1.5\n"));

        assert!(prom.contains("# HELP http_requests_total Total HTTP\\nrequests \\\\ count\n"));
        assert!(prom.contains("# TYPE http_requests_total counter\n"));
        assert!(prom.contains(
            "http_requests_total{method=\"GET\",path=\"/a\\\"b\\\\c\\nd\",status=\"200\"} 3.5\n"
        ));

        let expected_hist = concat!(
            "# HELP http_latency_seconds Request latency\n",
            "# TYPE http_latency_seconds histogram\n",
            "http_latency_seconds_bucket{route=\"/pay\",le=\"0.1\"} 2\n",
            "http_latency_seconds_bucket{route=\"/pay\",le=\"0.5\"} 3\n",
            "http_latency_seconds_bucket{route=\"/pay\",le=\"1\"} 3\n",
            "http_latency_seconds_bucket{route=\"/pay\",le=\"+Inf\"} 4\n",
            "http_latency_seconds_sum{route=\"/pay\"} 2.45\n",
            "http_latency_seconds_count{route=\"/pay\"} 4\n",
        );
        assert!(
            prom.contains(expected_hist),
            "histogram output mismatch:\n{prom}"
        );

        // Verify default HTTP buckets appear
        for b in DEFAULT_HTTP_BUCKETS {
            assert!(prom.contains(&format!("default_http_dur_bucket{{le=\"{b}\"}}")));
        }
        assert!(prom.contains("default_http_dur_bucket{le=\"0.01\"} 0\n"));
        assert!(prom.contains("default_http_dur_bucket{le=\"0.025\"} 1\n"));
        assert!(prom.contains("default_http_dur_bucket{le=\"+Inf\"} 1\n"));
        assert!(prom.contains("default_http_dur_count 1\n"));

        // Verify structured JSON snapshot
        let snap: Value = serde_json::from_str(&reg.export_json_string()).unwrap();
        assert_eq!(snap["counters"]["http_requests_total"]["series"][0]["value"], 3.5);
        assert_eq!(
            snap["counters"]["http_requests_total"]["series"][0]["labels"]["status"],
            "200"
        );
        assert_eq!(snap["gauges"]["active_connections"]["series"][0]["value"], 6.5);
        assert_eq!(snap["gauges"]["active_connections"]["series"][1]["value"], 1.5);
        let h_series = &snap["histograms"]["http_latency_seconds"]["series"][0];
        assert_eq!(h_series["count"], 4);
        assert!((h_series["sum"].as_f64().unwrap() - 2.45).abs() < 1e-9);
        assert_eq!(h_series["buckets"][0]["le"], "0.1");
        assert_eq!(h_series["buckets"][0]["count"], 2);
        assert_eq!(h_series["buckets"][3]["le"], "+Inf");
        assert_eq!(h_series["buckets"][3]["count"], 4);

        // Reset clears all metrics
        reg.reset();
        assert_eq!(reg.export_prometheus(), "");
        assert_eq!(
            reg.export_json_string(),
            r#"{"counters":{},"gauges":{},"histograms":{}}"#
        );
    }

    // ========================================================================
    // Test 5: High-Concurrency Multi-Thread Metrics Updates
    // ========================================================================

    #[test]
    fn metrics_concurrent_multithread_updates() {
        let reg = Arc::new(MetricsRegistryInner::new());
        assert!(reg.register_counter("conc_req", Some("concurrent counter")));
        assert!(reg.register_gauge("conc_gauge", Some("concurrent gauge")));
        assert!(reg.register_histogram("conc_hist", Some("concurrent hist"), Some("[0.1, 0.5, 1.0]")));

        let mut handles = Vec::new();
        for t in 0..8 {
            let r = Arc::clone(&reg);
            handles.push(thread::spawn(move || {
                for i in 0..500 {
                    r.counter_inc("conc_req", 1.0, Some(r#"{"svc":"api"}"#));
                    r.gauge_add("conc_gauge", 1.0, None);
                    r.gauge_add("conc_gauge", -1.0, None);
                    let sample = match (t + i) % 4 {
                        0 => 0.05,
                        1 => 0.25,
                        2 => 0.75,
                        _ => 2.0,
                    };
                    r.histogram_observe("conc_hist", sample, Some(r#"{"svc":"api"}"#));
                }
            }));
        }
        for h in handles {
            h.join().unwrap();
        }

        let snap: Value = serde_json::from_str(&reg.export_json_string()).unwrap();
        assert_eq!(snap["counters"]["conc_req"]["series"][0]["value"], 4000.0);
        assert_eq!(snap["gauges"]["conc_gauge"]["series"][0]["value"], 0.0);
        let hs = &snap["histograms"]["conc_hist"]["series"][0];
        assert_eq!(hs["count"], 4000);
        assert_eq!(hs["buckets"][0]["count"], 1000); // 0.05 <= 0.1
        assert_eq!(hs["buckets"][1]["count"], 2000); // <= 0.5
        assert_eq!(hs["buckets"][2]["count"], 3000); // <= 1.0
        assert_eq!(hs["buckets"][3]["count"], 4000); // +Inf
    }

    // ========================================================================
    // Test 6: Raw EDK ABI End-to-End (Logger + Trace + Metrics + Native JSON)
    // ========================================================================

    #[test]
    fn edk_abi_end_to_end_logger_metrics_trace_and_native_json() {
        init_mock_host();
        let tmp = TempDirGuard::new("edk_abi");

        // --- Part A: Trace ID Global Commands (slots 25..=28) ---
        let mut ret = MDataInf::zeroed();
        unsafe {
            (commands::COMMANDS[25].func)(&mut ret, 0, ptr::null_mut());
            let gen_tid = take_ret_text(&ret);
            assert_eq!(gen_tid.len(), 32);

            let tid_cs = CString::new(gen_tid.clone()).unwrap();
            let mut set_arg = make_text_arg(&tid_cs);
            (commands::COMMANDS[26].func)(&mut ret, 1, &mut set_arg);

            (commands::COMMANDS[27].func)(&mut ret, 0, ptr::null_mut());
            assert_eq!(take_ret_text(&ret), gen_tid);

            // --- Part B: 日志记录器 (slots 0..=11) ---
            let mut log_slot_a: *mut c_void = ptr::null_mut();
            let mut log_ptr_a: *mut c_void = (&mut log_slot_a as *mut *mut c_void) as *mut c_void;
            let mut self_a = MDataInf::zeroed();
            self_a.dt_data_type = DT_IS_VAR | local_type(0);
            self_a.value.pp_compound_data = &mut log_ptr_a as *mut *mut c_void;

            // Ctor (slot 0)
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_a);
            assert!(!log_slot_a.is_null());

            // Copy (slot 2) — shares same Arc
            let mut log_slot_b: *mut c_void = log_slot_a; // simulates shallow memcpy before OBJECT_COPY
            let mut log_ptr_b: *mut c_void = (&mut log_slot_b as *mut *mut c_void) as *mut c_void;
            let mut self_b = MDataInf::zeroed();
            self_b.dt_data_type = DT_IS_VAR | local_type(0);
            self_b.value.pp_compound_data = &mut log_ptr_b as *mut *mut c_void;
            let mut copy_args = [self_b, self_a];
            (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
            assert_eq!(log_slot_a, log_slot_b);

            // Configure (slot 3) on handle A
            let dir_cs = CString::new(tmp.path().to_str().unwrap()).unwrap();
            let pfx_cs = CString::new("abi").unwrap();
            let fmt_cs = CString::new("json").unwrap();
            let lvl_cs = CString::new("info").unwrap();
            let mut cfg_args = [
                self_a,
                make_text_arg(&dir_cs),
                make_text_arg(&pfx_cs),
                make_text_arg(&fmt_cs),
                make_text_arg(&lvl_cs),
                make_i32_arg(10),
                make_i32_arg(5),
                make_bool_arg(false),
            ];
            (commands::COMMANDS[3].func)(&mut ret, cfg_args.len() as i32, cfg_args.as_mut_ptr());
            assert!(take_ret_bool(&ret));

            // Log via copied handle B (slot 6 = 信息, slot 9 = 记录)
            let msg1 = CString::new("via-copy-handle").unwrap();
            let extra1 = CString::new(r#"{"via":"abi"}"#).unwrap();
            let mut info_args = [self_b, make_text_arg(&msg1), make_text_arg(&extra1)];
            (commands::COMMANDS[6].func)(&mut ret, 3, info_args.as_mut_ptr());

            let lvl_err = CString::new("错误").unwrap();
            let msg2 = CString::new("via-generic-log").unwrap();
            let mut log_args = [self_a, make_text_arg(&lvl_err), make_text_arg(&msg2)];
            (commands::COMMANDS[9].func)(&mut ret, 3, log_args.as_mut_ptr());

            // Flush (slot 10) & Close (slot 11)
            (commands::COMMANDS[10].func)(&mut ret, 1, &mut self_a);
            (commands::COMMANDS[11].func)(&mut ret, 1, &mut self_a);

            // Dtor both handles cleanly (slot 1)
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_b);
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_a);
            assert!(log_slot_a.is_null());
            assert!(log_slot_b.is_null());

            // Clear trace ID (slot 28)
            (commands::COMMANDS[28].func)(&mut ret, 0, ptr::null_mut());
            (commands::COMMANDS[27].func)(&mut ret, 0, ptr::null_mut());
            assert_eq!(take_ret_text(&ret), "");

            let today = Local::now().format("%Y-%m-%d").to_string();
            let log_txt = fs::read_to_string(tmp.path().join(format!("abi-{today}.log"))).unwrap();
            let entries: Vec<Value> = log_txt
                .lines()
                .map(|l| serde_json::from_str(l).unwrap())
                .collect();
            assert_eq!(entries.len(), 2);
            assert_eq!(entries[0]["msg"], "via-copy-handle");
            assert_eq!(entries[0]["trace_id"], gen_tid);
            assert_eq!(entries[0]["via"], "abi");
            assert_eq!(entries[1]["level"], "error");
            assert_eq!(entries[1]["msg"], "via-generic-log");

            // --- Part C: 指标注册表 (slots 12..=24) including native JSON_DATA_TYPE ---
            let mut met_slot: *mut c_void = ptr::null_mut();
            let mut met_ptr: *mut c_void = (&mut met_slot as *mut *mut c_void) as *mut c_void;
            let mut self_m = MDataInf::zeroed();
            self_m.dt_data_type = DT_IS_VAR | local_type(1);
            self_m.value.pp_compound_data = &mut met_ptr as *mut *mut c_void;

            // Ctor (slot 12)
            (commands::COMMANDS[12].func)(&mut ret, 1, &mut self_m);
            assert!(!met_slot.is_null());

            // 注册计数器 (slot 15)
            let cname = CString::new("abi_hits_total").unwrap();
            let chelp = CString::new("ABI hits").unwrap();
            let mut rc_args = [self_m, make_text_arg(&cname), make_text_arg(&chelp)];
            (commands::COMMANDS[15].func)(&mut ret, 3, rc_args.as_mut_ptr());
            assert!(take_ret_bool(&ret));

            // 计数器递增 (slot 16) with omitted increment (default 1.0) & native JSON_DATA_TYPE labels!
            let mut lbl_handle: *mut JsonHandle = ptr::null_mut();
            let lbl_src = br#"{"env":"prod"}"#;
            assert_eq!(
                mock_json_parse(
                    &mut lbl_handle,
                    lbl_src.as_ptr() as *const c_char,
                    lbl_src.len(),
                    None,
                    ptr::null_mut()
                ),
                1
            );
            let mut lbl_box = JsonBox { handle: lbl_handle };
            let mut lbl_arg = MDataInf::zeroed();
            lbl_arg.dt_data_type = JSON_DATA_TYPE;
            lbl_arg.value.compound_data = (&mut lbl_box as *mut JsonBox) as *mut c_void;

            let mut inc_args = [self_m, make_text_arg(&cname), make_null_arg(), lbl_arg];
            (commands::COMMANDS[16].func)(&mut ret, 4, inc_args.as_mut_ptr());
            mock_json_release(lbl_handle);

            // 注册仪表盘 (slot 17) + 仪表盘置值 (slot 18) + 仪表盘增减 (slot 19)
            let gname = CString::new("abi_mem_mb").unwrap();
            let mut rg_args = [self_m, make_text_arg(&gname)];
            (commands::COMMANDS[17].func)(&mut ret, 2, rg_args.as_mut_ptr());
            assert!(take_ret_bool(&ret));

            let mut gs_args = [self_m, make_text_arg(&gname), make_f64_arg(128.0)];
            (commands::COMMANDS[18].func)(&mut ret, 3, gs_args.as_mut_ptr());
            let mut ga_args = [self_m, make_text_arg(&gname), make_f64_arg(32.5)];
            (commands::COMMANDS[19].func)(&mut ret, 3, ga_args.as_mut_ptr());

            // 注册直方图 (slot 20) + 直方图观测 (slot 21)
            let hname = CString::new("abi_dur_s").unwrap();
            let mut rh_args = [self_m, make_text_arg(&hname)];
            (commands::COMMANDS[20].func)(&mut ret, 2, rh_args.as_mut_ptr());
            assert!(take_ret_bool(&ret));

            let mut ho_args = [self_m, make_text_arg(&hname), make_f64_arg(0.08)];
            (commands::COMMANDS[21].func)(&mut ret, 3, ho_args.as_mut_ptr());

            // 导出Prometheus文本 (slot 22)
            (commands::COMMANDS[22].func)(&mut ret, 1, &mut self_m);
            let prom = take_ret_text(&ret);
            assert!(prom.contains("abi_hits_total{env=\"prod\"} 1\n"));
            assert!(prom.contains("abi_mem_mb 160.5\n"));
            assert!(prom.contains("abi_dur_s_bucket{le=\"0.1\"} 1\n"));
            assert!(prom.contains("abi_dur_s_count 1\n"));

            // 导出JSON (slot 23) — native JSON_DATA_TYPE via JsonVTable
            (commands::COMMANDS[23].func)(&mut ret, 1, &mut self_m);
            let json_out = take_ret_json(&ret);
            let parsed_out: Value = serde_json::from_str(&json_out).unwrap();
            assert_eq!(parsed_out["counters"]["abi_hits_total"]["series"][0]["value"], 1.0);
            assert_eq!(
                parsed_out["counters"]["abi_hits_total"]["series"][0]["labels"]["env"],
                "prod"
            );
            assert_eq!(parsed_out["gauges"]["abi_mem_mb"]["series"][0]["value"], 160.5);
            assert_eq!(parsed_out["histograms"]["abi_dur_s"]["series"][0]["count"], 1);

            // 重置 (slot 24)
            (commands::COMMANDS[24].func)(&mut ret, 1, &mut self_m);
            (commands::COMMANDS[22].func)(&mut ret, 1, &mut self_m);
            assert_eq!(take_ret_text(&ret), "");

            // Dtor (slot 13)
            (commands::COMMANDS[13].func)(&mut ret, 1, &mut self_m);
            assert!(met_slot.is_null());
        }
    }
}
