//! 对象存储支持库入口与元数据注册（动态 `.fne` 与静态 `_static.lib` / `libes3_static.a` 同源编译）。

pub mod client;
pub mod commands;
pub mod sigv4;
pub mod types;
pub mod xml;

const EXPORTED_COMMANDS: [edk::CmdEntry; commands::COMMANDS.len()] =
    edk::library::with_android_commands(commands::COMMANDS);
static EXPORTED_TYPES: [edk::abi::LibDataTypeInfo; types::TYPES.len()] =
    edk::library::with_android_types(types::TYPES);

edk::edk_scaffold_library! {
    notify_name: "es3_ProcessNotifyLib",
    guid: "a8e1f4536b2c4d978c4a1d5e9f3b2c05",
    name: "对象存储支持库",
    version: (1, 0, 0),
    rq_sys_ver: (6, 0),
    rq_krnl_ver: (1, 0),
    explain: "跨平台 S3 v4 兼容对象存储支持库（v1.0）：纯 Rust AWS SigV4 签名与预签名引擎，兼容 AWS S3 / 阿里云 OSS / 腾讯云 COS / 华为云 OBS / 七牛云 / Cloudflare R2 / MinIO，支持 Path-Style 与 Virtual-Hosted-Style、同步与 @异步/@可错误 协程接口、大文件自动分片上传（异常自动 Abort）及流式下载。",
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
    categories: (1, "0000对象存储\0"),
    commands: EXPORTED_COMMANDS,
    data_types: EXPORTED_TYPES,
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::ffi::{c_char, c_void, CStr};
    use core::mem::size_of;
    use core::ptr;
    use std::alloc::{alloc_zeroed, dealloc, Layout};
    use std::collections::{BTreeMap, HashMap, HashSet};
    use std::ffi::CString;
    use std::net::SocketAddr;
    use std::sync::atomic::{AtomicI64, AtomicU32, AtomicUsize, Ordering};
    use std::sync::{Arc, Condvar, Mutex, OnceLock};
    use std::time::{Duration, Instant};

    use bytes::Bytes;
    use chrono::{TimeZone, Utc};
    use edk::abi::*;
    use http::{Method, Request, Response, StatusCode};
    use http_body_util::{BodyExt, Full};
    use hyper::body::Incoming;
    use hyper::server::conn::http1;
    use hyper::service::service_fn;
    use hyper_util::rt::TokioIo;
    use serde_json::Value;
    use tokio::net::TcpListener;

    // ========================================================================
    // Mock Host Allocator + Mock AsyncVTable + Mock JsonVTable
    // ========================================================================

    static MOCK_HEAP: OnceLock<Mutex<HashMap<usize, Layout>>> = OnceLock::new();

    #[repr(C)]
    struct MockJsonNode {
        header: JsonHandle,
        raw_json: String,
    }

    #[derive(Default)]
    struct MockTask {
        done: bool,
        bool_val: Option<bool>,
        text_val: Option<String>,
        bin_val: Option<Vec<u8>>,
        json_val: Option<String>,
        i64_val: Option<i64>,
        err_code: i32,
        err_msg: Option<String>,
        released: bool,
        cbs: Vec<(PfnTaskCompleteCb, usize)>,
    }

    static MOCK_TASKS: OnceLock<Mutex<HashMap<i64, MockTask>>> = OnceLock::new();
    static MOCK_TASK_COND: OnceLock<Condvar> = OnceLock::new();
    static MOCK_NEXT_TID: AtomicI64 = AtomicI64::new(2000);
    static RELEASED_TASK_COUNT: AtomicUsize = AtomicUsize::new(0);

    fn tasks_map() -> &'static Mutex<HashMap<i64, MockTask>> {
        MOCK_TASKS.get_or_init(|| Mutex::new(HashMap::new()))
    }

    unsafe extern "C" fn mock_json_create_null() -> *mut JsonHandle {
        let node = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            raw_json: "null".to_string(),
        });
        Box::into_raw(node) as *mut JsonHandle
    }

    unsafe extern "C" fn mock_json_retain(h: *mut JsonHandle) -> *mut JsonHandle {
        if h.is_null() {
            return ptr::null_mut();
        }
        let orig = &*(h as *const MockJsonNode);
        let cloned = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            raw_json: orig.raw_json.clone(),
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
        JsonKind::NULL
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
        let slice = core::slice::from_raw_parts(utf8 as *const u8, len);
        let text = String::from_utf8_lossy(slice).into_owned();
        if serde_json::from_str::<Value>(&text).is_err() {
            return 0;
        }
        if !(*slot).is_null() {
            mock_json_release(*slot);
        }
        let node = Box::new(MockJsonNode {
            header: JsonHandle {
                vtable: &MOCK_JSON_VTABLE,
            },
            raw_json: text,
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
            cb(
                node.raw_json.as_ptr() as *const c_char,
                node.raw_json.len(),
                out_ctx,
            );
        }
        1
    }

    unsafe extern "C" fn mock_json_set_null(_s: *mut *mut JsonHandle) {}
    unsafe extern "C" fn mock_json_set_bool(_s: *mut *mut JsonHandle, _v: Bool) {}
    unsafe extern "C" fn mock_json_set_i64(_s: *mut *mut JsonHandle, _v: i64) {}
    unsafe extern "C" fn mock_json_set_u64(_s: *mut *mut JsonHandle, _v: u64) {}
    unsafe extern "C" fn mock_json_set_double(_s: *mut *mut JsonHandle, _v: f64) {}
    unsafe extern "C" fn mock_json_set_string(
        _s: *mut *mut JsonHandle,
        _u: *const c_char,
        _l: usize,
    ) {
    }
    unsafe extern "C" fn mock_json_set_bytes(
        _s: *mut *mut JsonHandle,
        _d: *const Byte,
        _l: usize,
    ) {
    }
    unsafe extern "C" fn mock_json_get_bool(_h: *const JsonHandle, _o: *mut Bool) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_get_i64(_h: *const JsonHandle, _o: *mut i64) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_get_u64(_h: *const JsonHandle, _o: *mut u64) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_get_double(_h: *const JsonHandle, _o: *mut f64) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_get_sink(
        _h: *const JsonHandle,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_obj_has(
        _h: *const JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_obj_get(
        _h: *const JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn mock_json_obj_set(
        _s: *mut *mut JsonHandle,
        _k: *const c_char,
        _l: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_obj_remove(
        _s: *mut *mut JsonHandle,
        _k: *const c_char,
        _l: usize,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_obj_key_at(
        _h: *const JsonHandle,
        _i: usize,
        _cb: Option<PfnJsonSink>,
        _ctx: *mut c_void,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_obj_val_at(
        _h: *const JsonHandle,
        _i: usize,
    ) -> *const JsonHandle {
        ptr::null()
    }
    unsafe extern "C" fn mock_json_obj_merge(
        _s: *mut *mut JsonHandle,
        _src: *const JsonHandle,
        _ow: Bool,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_arr_set(
        _s: *mut *mut JsonHandle,
        _i: usize,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_arr_push(
        _s: *mut *mut JsonHandle,
        _v: *const JsonHandle,
    ) -> Bool {
        0
    }
    unsafe extern "C" fn mock_json_arr_remove(_s: *mut *mut JsonHandle, _i: usize) -> Bool {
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
        set_null: mock_json_set_null,
        set_bool: mock_json_set_bool,
        set_i64: mock_json_set_i64,
        set_u64: mock_json_set_u64,
        set_double: mock_json_set_double,
        set_string: mock_json_set_string,
        set_bytes: mock_json_set_bytes,
        set_empty_array: mock_json_set_null,
        set_empty_object: mock_json_set_null,
        get_bool: mock_json_get_bool,
        get_i64: mock_json_get_i64,
        get_u64: mock_json_get_u64,
        get_double: mock_json_get_double,
        get_string: mock_json_get_sink,
        get_bytes: mock_json_get_sink,
        obj_has: mock_json_obj_has,
        obj_get: mock_json_obj_get,
        obj_set: mock_json_obj_set,
        obj_remove: mock_json_obj_remove,
        obj_key_at: mock_json_obj_key_at,
        obj_val_at: mock_json_obj_val_at,
        obj_merge: mock_json_obj_merge,
        arr_get: mock_json_obj_val_at,
        arr_set: mock_json_arr_set,
        arr_push: mock_json_arr_push,
        arr_insert: mock_json_arr_set,
        arr_remove: mock_json_arr_remove,
        path_get: mock_json_obj_get,
        path_set: mock_json_obj_set,
        path_remove: mock_json_obj_remove,
    };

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
        let json_str = if dt == JSON_DATA_TYPE && !slot.value.compound_data.is_null() {
            let jb = &*(slot.value.compound_data as *const JsonBox);
            if !jb.handle.is_null() {
                let node = &*(jb.handle as *const MockJsonNode);
                Some(node.raw_json.clone())
            } else {
                None
            }
        } else {
            None
        };
        finish_task(tid, |t| {
            if dt == SDT_BOOL {
                t.bool_val = Some(slot.value.bool_val != 0);
            } else if dt == SDT_INT64 {
                t.i64_val = Some(slot.value.int64_val);
            } else if dt == JSON_DATA_TYPE {
                t.json_val = json_str;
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

    unsafe extern "C" fn mock_complete_bin(tid: i64, ptr_u8: *const u8, len: usize) {
        let data = if ptr_u8.is_null() || len == 0 {
            Vec::new()
        } else {
            core::slice::from_raw_parts(ptr_u8, len).to_vec()
        };
        finish_task(tid, |t| t.bin_val = Some(data));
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

    struct TaskSnapshot {
        bool_val: Option<bool>,
        bin_val: Option<Vec<u8>>,
        json_val: Option<String>,
        err_code: i32,
        err_msg: Option<String>,
    }

    fn wait_task(tid: i64) -> TaskSnapshot {
        let cond = MOCK_TASK_COND.get_or_init(Condvar::new);
        let mut g = tasks_map().lock().unwrap();
        let deadline = Instant::now() + Duration::from_secs(10);
        while !g.get(&tid).map(|t| t.done).unwrap_or(true) {
            let rem = deadline.saturating_duration_since(Instant::now());
            if rem.is_zero() {
                panic!("timed out waiting for async task {tid}");
            }
            let (ng, _) = cond.wait_timeout(g, rem).unwrap();
            g = ng;
        }
        let t = g.get(&tid).expect("task exists");
        TaskSnapshot {
            bool_val: t.bool_val,
            bin_val: t.bin_val.clone(),
            json_val: t.json_val.clone(),
            err_code: t.err_code,
            err_msg: t.err_msg.clone(),
        }
    }

    fn make_text_arg(cs: &CString) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_TEXT;
        m.value.text_ptr = cs.as_ptr() as *mut c_char;
        m
    }

    fn make_bool_arg(v: bool) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BOOL;
        m.value.bool_val = if v { 1 } else { 0 };
        m
    }

    fn make_i32_arg(v: i32) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_INT;
        m.value.int_val = v;
        m
    }

    fn make_null_arg() -> MDataInf {
        MDataInf::zeroed()
    }

    fn make_bin_buf(data: &[u8]) -> Vec<u8> {
        let mut buf = Vec::with_capacity(8 + data.len());
        buf.extend_from_slice(&1i32.to_ne_bytes());
        buf.extend_from_slice(&(data.len() as i32).to_ne_bytes());
        buf.extend_from_slice(data);
        buf
    }

    fn make_bin_arg(buf: &[u8]) -> MDataInf {
        let mut m = MDataInf::zeroed();
        m.dt_data_type = SDT_BIN;
        m.value.bin_ptr = buf.as_ptr() as *mut u8;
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

    fn take_ret_bin(ret: &MDataInf) -> Vec<u8> {
        let p = unsafe { ret.value.bin_ptr };
        if p.is_null() {
            return Vec::new();
        }
        let len = unsafe { ptr::read_unaligned(p.add(4) as *const i32) };
        let data = if len <= 0 {
            Vec::new()
        } else {
            unsafe { core::slice::from_raw_parts(p.add(8), len as usize).to_vec() }
        };
        edk::host::free(p as *mut c_void);
        data
    }

    fn take_ret_json(ret: &MDataInf) -> Value {
        assert_eq!({ ret.dt_data_type }, JSON_DATA_TYPE);
        let box_ptr = unsafe { ret.value.compound_data as *mut JsonBox };
        assert!(!box_ptr.is_null());
        let h = unsafe { (*box_ptr).handle };
        assert!(!h.is_null());
        let text = unsafe {
            let node = &*(h as *const MockJsonNode);
            node.raw_json.clone()
        };
        unsafe { mock_json_release(h) };
        edk::host::free(box_ptr as *mut c_void);
        serde_json::from_str(&text).expect("valid json in JsonBox")
    }

    // ========================================================================
    // Mock S3 HTTP Server (Hyper 1.x + Real SigV4 Signature Verifier)
    // ========================================================================

    #[derive(Clone)]
    struct StoredObj {
        data: Vec<u8>,
        content_type: String,
        etag: String,
        last_modified: String,
    }

    struct MultipartState {
        bucket: String,
        key: String,
        content_type: String,
        parts: BTreeMap<u32, (String, Vec<u8>)>,
    }

    #[derive(Default)]
    struct MockS3Store {
        buckets: HashSet<String>,
        bucket_regions: HashMap<String, String>,
        objects: HashMap<String, BTreeMap<String, StoredObj>>,
        uploads: HashMap<String, MultipartState>,
        aborted_uploads: Vec<String>,
        next_upload_seq: u64,
    }

    struct MockS3Server {
        addr: SocketAddr,
        store: Arc<Mutex<MockS3Store>>,
        fail_part_number: Arc<AtomicU32>,
    }

    impl MockS3Server {
        const ACCESS_KEY: &'static str = "TESTAKIA123456";
        const SECRET_KEY: &'static str = "testSecretKey/987654321+ABC";

        fn start() -> Self {
            let store = Arc::new(Mutex::new(MockS3Store::default()));
            let fail_part_number = Arc::new(AtomicU32::new(0));
            let store_srv = Arc::clone(&store);
            let fail_srv = Arc::clone(&fail_part_number);

            let addr = client::block_on(async move {
                let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
                let local_addr = listener.local_addr().unwrap();
                tokio::spawn(async move {
                    loop {
                        let Ok((stream, _)) = listener.accept().await else {
                            break;
                        };
                        let io = TokioIo::new(stream);
                        let st = Arc::clone(&store_srv);
                        let fp = Arc::clone(&fail_srv);
                        tokio::spawn(async move {
                            let svc = service_fn(move |req| {
                                handle_mock_s3_req(req, Arc::clone(&st), Arc::clone(&fp))
                            });
                            let _ = http1::Builder::new().serve_connection(io, svc).await;
                        });
                    }
                });
                local_addr
            });

            Self {
                addr,
                store,
                fail_part_number,
            }
        }

        fn endpoint(&self) -> String {
            format!("http://{}", self.addr)
        }
    }

    fn parse_raw_query(query: &str) -> Vec<(String, String)> {
        if query.is_empty() {
            return Vec::new();
        }
        query
            .split('&')
            .filter(|s| !s.is_empty())
            .map(|pair| {
                if let Some((k, v)) = pair.split_once('=') {
                    (
                        urlencoding::decode(k).unwrap_or_default().into_owned(),
                        urlencoding::decode(v).unwrap_or_default().into_owned(),
                    )
                } else {
                    (
                        urlencoding::decode(pair).unwrap_or_default().into_owned(),
                        String::new(),
                    )
                }
            })
            .collect()
    }

    fn xml_error_resp(status: StatusCode, code: &str, msg: &str) -> Response<Full<Bytes>> {
        let body = format!(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Error><Code>{}</Code><Message>{}</Message></Error>",
            xml::xml_escape(code),
            xml::xml_escape(msg)
        );
        Response::builder()
            .status(status)
            .header("content-type", "application/xml")
            .body(Full::new(Bytes::from(body)))
            .unwrap()
    }

    fn verify_sigv4_request(
        method: &str,
        raw_path: &str,
        query_pairs: &[(String, String)],
        headers: &http::HeaderMap,
        body: &[u8],
    ) -> Result<(), String> {
        let host = headers
            .get("host")
            .and_then(|v| v.to_str().ok())
            .ok_or_else(|| "missing Host header".to_string())?;

        // Branch 1: Query-String Presigned URL
        if let Some((_, algo)) = query_pairs.iter().find(|(k, _)| k == "X-Amz-Algorithm") {
            if algo != "AWS4-HMAC-SHA256" {
                return Err(format!("unsupported algorithm: {algo}"));
            }
            let cred = query_pairs
                .iter()
                .find(|(k, _)| k == "X-Amz-Credential")
                .map(|(_, v)| v.as_str())
                .ok_or("missing X-Amz-Credential")?;
            let amz_date = query_pairs
                .iter()
                .find(|(k, _)| k == "X-Amz-Date")
                .map(|(_, v)| v.as_str())
                .ok_or("missing X-Amz-Date")?;
            let expires: u32 = query_pairs
                .iter()
                .find(|(k, _)| k == "X-Amz-Expires")
                .and_then(|(_, v)| v.parse().ok())
                .ok_or("missing X-Amz-Expires")?;
            let signed_hdrs = query_pairs
                .iter()
                .find(|(k, _)| k == "X-Amz-SignedHeaders")
                .map(|(_, v)| v.as_str())
                .ok_or("missing X-Amz-SignedHeaders")?;
            let got_sig = query_pairs
                .iter()
                .find(|(k, _)| k == "X-Amz-Signature")
                .map(|(_, v)| v.as_str())
                .ok_or("missing X-Amz-Signature")?;

            let parts: Vec<&str> = cred.split('/').collect();
            if parts.len() != 5 || parts[0] != MockS3Server::ACCESS_KEY {
                return Err(format!("invalid credential: {cred}"));
            }
            let region = parts[2];
            let dt = chrono::NaiveDateTime::parse_from_str(amz_date, "%Y%m%dT%H%M%SZ")
                .map_err(|e| format!("bad X-Amz-Date: {e}"))?;
            let now = Utc.from_utc_datetime(&dt);

            let extra_query: Vec<(&str, &str)> = query_pairs
                .iter()
                .filter(|(k, _)| !k.starts_with("X-Amz-"))
                .map(|(k, v)| (k.as_str(), v.as_str()))
                .collect();

            let mut extra_signed: Vec<(&str, &str)> = Vec::new();
            for hname in signed_hdrs.split(';') {
                if hname == "host" {
                    continue;
                }
                let val = headers
                    .get(hname)
                    .and_then(|v| v.to_str().ok())
                    .ok_or_else(|| format!("missing signed header {hname}"))?;
                extra_signed.push((hname, val));
            }

            let expected = sigv4::presign_url(
                method,
                "http",
                host,
                raw_path,
                &extra_query,
                &extra_signed,
                expires,
                MockS3Server::ACCESS_KEY,
                MockS3Server::SECRET_KEY,
                region,
                now,
            );
            if expected.signature != got_sig {
                return Err(format!(
                    "presign signature mismatch: expected {}, got {}",
                    expected.signature, got_sig
                ));
            }
            return Ok(());
        }

        // Branch 2: Authorization Header SigV4
        let auth = headers
            .get("authorization")
            .and_then(|v| v.to_str().ok())
            .ok_or("missing Authorization header")?;
        let rest = auth
            .strip_prefix("AWS4-HMAC-SHA256 ")
            .ok_or("bad Authorization prefix")?;
        let mut cred = "";
        let mut signed_hdrs = "";
        let mut got_sig = "";
        for part in rest.split(',') {
            let p = part.trim();
            if let Some(v) = p.strip_prefix("Credential=") {
                cred = v;
            } else if let Some(v) = p.strip_prefix("SignedHeaders=") {
                signed_hdrs = v;
            } else if let Some(v) = p.strip_prefix("Signature=") {
                got_sig = v;
            }
        }
        let cparts: Vec<&str> = cred.split('/').collect();
        if cparts.len() != 5 || cparts[0] != MockS3Server::ACCESS_KEY {
            return Err(format!("invalid credential: {cred}"));
        }
        let region = cparts[2];
        let amz_date = headers
            .get("x-amz-date")
            .and_then(|v| v.to_str().ok())
            .ok_or("missing x-amz-date")?;
        let payload_hash = headers
            .get("x-amz-content-sha256")
            .and_then(|v| v.to_str().ok())
            .ok_or("missing x-amz-content-sha256")?;
        let actual_hash = sigv4::sha256_hex(body);
        if payload_hash != sigv4::UNSIGNED_PAYLOAD && payload_hash != actual_hash {
            return Err(format!(
                "payload sha256 mismatch: header {payload_hash} != actual {actual_hash}"
            ));
        }

        let dt = chrono::NaiveDateTime::parse_from_str(amz_date, "%Y%m%dT%H%M%SZ")
            .map_err(|e| format!("bad x-amz-date: {e}"))?;
        let now = Utc.from_utc_datetime(&dt);

        let q_refs: Vec<(&str, &str)> = query_pairs
            .iter()
            .map(|(k, v)| (k.as_str(), v.as_str()))
            .collect();
        let mut extra_signed: Vec<(&str, &str)> = Vec::new();
        for hname in signed_hdrs.split(';') {
            if matches!(hname, "host" | "x-amz-content-sha256" | "x-amz-date") {
                continue;
            }
            let val = headers
                .get(hname)
                .and_then(|v| v.to_str().ok())
                .ok_or_else(|| format!("missing signed header {hname}"))?;
            extra_signed.push((hname, val));
        }

        let expected = sigv4::sign_request_headers(
            method,
            "http",
            host,
            raw_path,
            &q_refs,
            &extra_signed,
            payload_hash,
            MockS3Server::ACCESS_KEY,
            MockS3Server::SECRET_KEY,
            region,
            now,
        );
        if expected.signature != got_sig {
            return Err(format!(
                "header signature mismatch: expected {}, got {}",
                expected.signature, got_sig
            ));
        }
        Ok(())
    }

    async fn handle_mock_s3_req(
        req: Request<Incoming>,
        store: Arc<Mutex<MockS3Store>>,
        fail_part_number: Arc<AtomicU32>,
    ) -> Result<Response<Full<Bytes>>, hyper::Error> {
        let method = req.method().clone();
        let uri = req.uri().clone();
        let raw_path = uri.path().to_string();
        let raw_query = uri.query().unwrap_or("").to_string();
        let headers = req.headers().clone();
        let body_bytes = req.into_body().collect().await?.to_bytes().to_vec();

        let query_pairs = parse_raw_query(&raw_query);
        if let Err(err) = verify_sigv4_request(
            method.as_str(),
            &raw_path,
            &query_pairs,
            &headers,
            &body_bytes,
        ) {
            return Ok(xml_error_resp(
                StatusCode::FORBIDDEN,
                "SignatureDoesNotMatch",
                &err,
            ));
        }

        // Parse path-style: /{bucket} or /{bucket}/{key...}
        let trimmed = raw_path.strip_prefix('/').unwrap_or(&raw_path);
        let (bucket_enc, key_enc_opt) = match trimmed.split_once('/') {
            Some((b, k)) if !k.is_empty() => (b, Some(k)),
            Some((b, _)) => (b, None),
            None => (trimmed, None),
        };
        let bucket = urlencoding::decode(bucket_enc)
            .unwrap_or_default()
            .into_owned();
        let key_opt = key_enc_opt.map(|k| {
            k.split('/')
                .map(|seg| urlencoding::decode(seg).unwrap_or_default().into_owned())
                .collect::<Vec<_>>()
                .join("/")
        });

        let query_val = |name: &str| -> Option<String> {
            query_pairs
                .iter()
                .find(|(k, _)| k == name)
                .map(|(_, v)| v.clone())
        };
        let has_query = |name: &str| -> bool { query_pairs.iter().any(|(k, _)| k == name) };

        let mut st = store.lock().unwrap();

        // Bucket-level operations
        if key_opt.is_none() {
            if method == Method::PUT {
                let body_text = String::from_utf8_lossy(&body_bytes);
                let loc = xml::find_tag_text(&body_text, "LocationConstraint")
                    .unwrap_or_else(|| "us-east-1".to_string());
                st.buckets.insert(bucket.clone());
                st.bucket_regions.insert(bucket.clone(), loc);
                st.objects.entry(bucket).or_default();
                return Ok(Response::builder()
                    .status(StatusCode::OK)
                    .body(Full::new(Bytes::new()))
                    .unwrap());
            }
            if method == Method::GET && query_val("list-type").as_deref() == Some("2") {
                if !st.buckets.contains(&bucket) {
                    return Ok(xml_error_resp(
                        StatusCode::NOT_FOUND,
                        "NoSuchBucket",
                        "The specified bucket does not exist",
                    ));
                }
                let prefix = query_val("prefix").unwrap_or_default();
                let max_keys: usize = query_val("max-keys")
                    .and_then(|s| s.parse().ok())
                    .unwrap_or(1000);
                let start_idx: usize = query_val("continuation-token")
                    .and_then(|s| s.strip_prefix("tok:").and_then(|n| n.parse().ok()))
                    .unwrap_or(0);

                let matching: Vec<(&String, &StoredObj)> = st
                    .objects
                    .get(&bucket)
                    .into_iter()
                    .flat_map(|m| m.iter())
                    .filter(|(k, _)| k.starts_with(&prefix))
                    .collect();

                let end_idx = (start_idx + max_keys).min(matching.len());
                let is_truncated = end_idx < matching.len();
                let page = if start_idx < matching.len() {
                    &matching[start_idx..end_idx]
                } else {
                    &[]
                };

                let mut xml_out = String::from(
                    "<?xml version=\"1.0\" encoding=\"UTF-8\"?><ListBucketResult xmlns=\"http://s3.amazonaws.com/doc/2006-03-01/\">",
                );
                xml_out.push_str(&format!("<Name>{}</Name>", xml::xml_escape(&bucket)));
                xml_out.push_str(&format!("<Prefix>{}</Prefix>", xml::xml_escape(&prefix)));
                xml_out.push_str(&format!("<KeyCount>{}</KeyCount>", page.len()));
                xml_out.push_str(&format!("<MaxKeys>{max_keys}</MaxKeys>"));
                xml_out.push_str(&format!("<IsTruncated>{is_truncated}</IsTruncated>"));
                if is_truncated {
                    xml_out.push_str(&format!(
                        "<NextContinuationToken>tok:{end_idx}</NextContinuationToken>"
                    ));
                }
                for (k, obj) in page {
                    xml_out.push_str("<Contents>");
                    xml_out.push_str(&format!("<Key>{}</Key>", xml::xml_escape(k)));
                    xml_out.push_str(&format!(
                        "<LastModified>{}</LastModified>",
                        xml::xml_escape(&obj.last_modified)
                    ));
                    xml_out.push_str(&format!(
                        "<ETag>&quot;{}&quot;</ETag>",
                        xml::xml_escape(&obj.etag)
                    ));
                    xml_out.push_str(&format!("<Size>{}</Size>", obj.data.len()));
                    xml_out.push_str("</Contents>");
                }
                xml_out.push_str("</ListBucketResult>");
                return Ok(Response::builder()
                    .status(StatusCode::OK)
                    .header("content-type", "application/xml")
                    .body(Full::new(Bytes::from(xml_out)))
                    .unwrap());
            }
            return Ok(xml_error_resp(
                StatusCode::BAD_REQUEST,
                "InvalidRequest",
                "unsupported bucket request",
            ));
        }

        let key = key_opt.unwrap();
        if !st.buckets.contains(&bucket) {
            return Ok(xml_error_resp(
                StatusCode::NOT_FOUND,
                "NoSuchBucket",
                "The specified bucket does not exist",
            ));
        }

        // Multipart Upload Initiate: POST /{bucket}/{key}?uploads
        if method == Method::POST && has_query("uploads") {
            st.next_upload_seq += 1;
            let upload_id = format!("upload-{}", st.next_upload_seq);
            let ct = headers
                .get("content-type")
                .and_then(|v| v.to_str().ok())
                .unwrap_or("application/octet-stream")
                .to_string();
            st.uploads.insert(
                upload_id.clone(),
                MultipartState {
                    bucket: bucket.clone(),
                    key: key.clone(),
                    content_type: ct,
                    parts: BTreeMap::new(),
                },
            );
            let body = format!(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?><InitiateMultipartUploadResult><Bucket>{}</Bucket><Key>{}</Key><UploadId>{}</UploadId></InitiateMultipartUploadResult>",
                xml::xml_escape(&bucket),
                xml::xml_escape(&key),
                xml::xml_escape(&upload_id)
            );
            return Ok(Response::builder()
                .status(StatusCode::OK)
                .header("content-type", "application/xml")
                .body(Full::new(Bytes::from(body)))
                .unwrap());
        }

        // Multipart Upload Part: PUT /{bucket}/{key}?partNumber=N&uploadId=ID
        if method == Method::PUT && has_query("uploadId") && has_query("partNumber") {
            let upload_id = query_val("uploadId").unwrap_or_default();
            let part_num: u32 = query_val("partNumber")
                .and_then(|s| s.parse().ok())
                .unwrap_or(0);
            if fail_part_number.load(Ordering::SeqCst) == part_num && part_num > 0 {
                return Ok(xml_error_resp(
                    StatusCode::INTERNAL_SERVER_ERROR,
                    "InternalError",
                    &format!("injected failure on part {part_num}"),
                ));
            }
            let Some(up) = st.uploads.get_mut(&upload_id) else {
                return Ok(xml_error_resp(
                    StatusCode::NOT_FOUND,
                    "NoSuchUpload",
                    "uploadId not found",
                ));
            };
            let etag = sigv4::sha256_hex(&body_bytes)[..32].to_string();
            up.parts.insert(part_num, (etag.clone(), body_bytes));
            return Ok(Response::builder()
                .status(StatusCode::OK)
                .header("etag", format!("\"{etag}\""))
                .body(Full::new(Bytes::new()))
                .unwrap());
        }

        // Multipart Complete: POST /{bucket}/{key}?uploadId=ID
        if method == Method::POST && has_query("uploadId") {
            let upload_id = query_val("uploadId").unwrap_or_default();
            let Some(up) = st.uploads.remove(&upload_id) else {
                return Ok(xml_error_resp(
                    StatusCode::NOT_FOUND,
                    "NoSuchUpload",
                    "uploadId not found",
                ));
            };
            let req_xml = String::from_utf8_lossy(&body_bytes);
            let part_blocks = xml::find_all_tag_blocks(&req_xml, "Part");
            let mut combined = Vec::new();
            for pb in &part_blocks {
                let pn: u32 = xml::find_tag_text(pb, "PartNumber")
                    .and_then(|s| s.trim().parse().ok())
                    .unwrap_or(0);
                let req_etag = xml::find_tag_text(pb, "ETag")
                    .map(|s| xml::strip_etag_quotes(&s))
                    .unwrap_or_default();
                let Some((stored_etag, part_data)) = up.parts.get(&pn) else {
                    return Ok(xml_error_resp(
                        StatusCode::BAD_REQUEST,
                        "InvalidPart",
                        &format!("missing part {pn}"),
                    ));
                };
                if stored_etag != &req_etag {
                    return Ok(xml_error_resp(
                        StatusCode::BAD_REQUEST,
                        "InvalidPart",
                        "ETag mismatch",
                    ));
                }
                combined.extend_from_slice(part_data);
            }
            let final_etag = format!("{}-{}", &sigv4::sha256_hex(&combined)[..16], part_blocks.len());
            st.objects.entry(up.bucket.clone()).or_default().insert(
                up.key.clone(),
                StoredObj {
                    data: combined,
                    content_type: up.content_type,
                    etag: final_etag.clone(),
                    last_modified: "Wed, 30 Dec 2026 05:00:00 GMT".to_string(),
                },
            );
            let body = format!(
                "<CompleteMultipartUploadResult><Bucket>{}</Bucket><Key>{}</Key><ETag>&quot;{}&quot;</ETag></CompleteMultipartUploadResult>",
                xml::xml_escape(&up.bucket),
                xml::xml_escape(&up.key),
                xml::xml_escape(&final_etag)
            );
            return Ok(Response::builder()
                .status(StatusCode::OK)
                .header("content-type", "application/xml")
                .body(Full::new(Bytes::from(body)))
                .unwrap());
        }

        // Multipart Abort: DELETE /{bucket}/{key}?uploadId=ID
        if method == Method::DELETE && has_query("uploadId") {
            let upload_id = query_val("uploadId").unwrap_or_default();
            st.uploads.remove(&upload_id);
            st.aborted_uploads.push(upload_id);
            return Ok(Response::builder()
                .status(StatusCode::NO_CONTENT)
                .body(Full::new(Bytes::new()))
                .unwrap());
        }

        // Standard Object Operations: PUT / HEAD / GET / DELETE
        match method {
            Method::PUT => {
                let ct = headers
                    .get("content-type")
                    .and_then(|v| v.to_str().ok())
                    .unwrap_or("application/octet-stream")
                    .to_string();
                let etag = sigv4::sha256_hex(&body_bytes)[..32].to_string();
                st.objects.entry(bucket).or_default().insert(
                    key,
                    StoredObj {
                        data: body_bytes,
                        content_type: ct,
                        etag: etag.clone(),
                        last_modified: "Wed, 30 Dec 2026 05:00:00 GMT".to_string(),
                    },
                );
                Ok(Response::builder()
                    .status(StatusCode::OK)
                    .header("etag", format!("\"{etag}\""))
                    .body(Full::new(Bytes::new()))
                    .unwrap())
            }
            Method::HEAD => {
                if let Some(obj) = st.objects.get(&bucket).and_then(|m| m.get(&key)) {
                    Ok(Response::builder()
                        .status(StatusCode::OK)
                        .header("content-length", obj.data.len().to_string())
                        .header("content-type", obj.content_type.as_str())
                        .header("etag", format!("\"{}\"", obj.etag))
                        .header("last-modified", obj.last_modified.as_str())
                        .body(Full::new(Bytes::new()))
                        .unwrap())
                } else {
                    Ok(Response::builder()
                        .status(StatusCode::NOT_FOUND)
                        .body(Full::new(Bytes::new()))
                        .unwrap())
                }
            }
            Method::GET => {
                if let Some(obj) = st.objects.get(&bucket).and_then(|m| m.get(&key)) {
                    Ok(Response::builder()
                        .status(StatusCode::OK)
                        .header("content-type", obj.content_type.as_str())
                        .header("etag", format!("\"{}\"", obj.etag))
                        .header("last-modified", obj.last_modified.as_str())
                        .body(Full::new(Bytes::from(obj.data.clone())))
                        .unwrap())
                } else {
                    Ok(xml_error_resp(
                        StatusCode::NOT_FOUND,
                        "NoSuchKey",
                        "The specified key does not exist.",
                    ))
                }
            }
            Method::DELETE => {
                if let Some(m) = st.objects.get_mut(&bucket) {
                    m.remove(&key);
                }
                Ok(Response::builder()
                    .status(StatusCode::NO_CONTENT)
                    .body(Full::new(Bytes::new()))
                    .unwrap())
            }
            _ => Ok(xml_error_resp(
                StatusCode::METHOD_NOT_ALLOWED,
                "MethodNotAllowed",
                "method not allowed",
            )),
        }
    }

    // ========================================================================
    // Test 1: Metadata, Android Promotion, commands.tsv 1-to-1 Parity & Runtime
    // ========================================================================

    #[test]
    fn verify_metadata_and_commands_tsv_parity() {
        let info = unsafe { &*edk_lib_info() };
        let guid = unsafe { CStr::from_ptr(info.guid).to_str().unwrap() };
        let name = unsafe { CStr::from_ptr(info.name).to_str().unwrap() };
        assert_eq!(guid, "a8e1f4536b2c4d978c4a1d5e9f3b2c05");
        assert_eq!(name, "对象存储支持库");
        assert_eq!(
            (info.major_version, info.minor_version, info.build_number),
            (1, 0, 0)
        );
        assert_eq!((info.rq_sys_major_ver, info.rq_sys_minor_ver), (6, 0));
        assert_eq!(
            (
                info.rq_sys_krnl_lib_major_ver,
                info.rq_sys_krnl_lib_minor_ver
            ),
            (1, 0)
        );
        assert_ne!(info.state.raw() & LibState::OS_WIN.raw(), 0);
        assert_ne!(info.state.raw() & LibState::OS_LINUX.raw(), 0);
        assert_ne!(info.state.raw() & LibState::OS_ANDROID.raw(), 0);
        assert_eq!(info.data_type_count, 1);
        assert_eq!(info.cmd_count, 27);
        assert_eq!(commands::COMMANDS.len(), 27);

        // Verify 对象存储客户端 type metadata & Android promotion
        let ty = &EXPORTED_TYPES[0];
        assert_eq!(unsafe { CStr::from_ptr(ty.name).to_str().unwrap() }, "对象存储客户端");
        assert_eq!(ty.cmd_count, 27);
        assert_eq!(ty.element_count, 1);
        assert_ne!(ty.state.raw() & DataTypeState::OS_ANDROID.raw(), 0);
        unsafe {
            assert_eq!((*ty.element_begin).data_type, SDT_INT_PTR);
            let slots = core::slice::from_raw_parts(ty.cmds_index, ty.cmd_count as usize);
            for (i, &slot) in slots.iter().enumerate() {
                assert_eq!(slot, i as i32);
            }
        }
        assert!(EXPORTED_COMMANDS[0].info.state.contains(CommandState::OBJECT_CONSTRUCT));
        assert!(EXPORTED_COMMANDS[1].info.state.contains(CommandState::OBJECT_FREE));
        assert!(EXPORTED_COMMANDS[2].info.state.contains(CommandState::OBJECT_COPY));
        for cmd in &EXPORTED_COMMANDS {
            assert_ne!(cmd.info.state.raw() & CommandState::OS_ANDROID.raw(), 0);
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
            let eg = unsafe { CStr::from_ptr(cmd.info.eg_name).to_str().unwrap() };
            assert!(sym.starts_with("es3_fn"), "symbol {sym} must start with es3_fn");
            assert_eq!(rows[idx][0], idx.to_string(), "slot mismatch at {idx}");
            assert_eq!(rows[idx][1], cname, "name mismatch at {idx}");
            assert_eq!(rows[idx][2], eg, "eg_name mismatch at {idx}");
            assert_eq!(rows[idx][3], sym, "symbol mismatch at {idx}");
            assert_eq!(rows[idx][4], "src/commands.rs", "source mismatch at {idx}");
            assert_eq!(rows[idx][5], "0", "owner type mismatch at {idx}");
        }

        // Verify Tokio singleton & Rustls provider idempotency
        let rt1 = client::tokio_rt();
        let rt2 = client::tokio_rt();
        assert!(core::ptr::eq(rt1, rt2));
        client::ensure_rustls_provider();
        client::ensure_rustls_provider();
    }

    // ========================================================================
    // Test 2: Official AWS S3 SigV4 Golden Vectors + Presigned URL + Addressing
    // ========================================================================

    #[test]
    fn official_aws_sigv4_vectors_and_presign() {
        let ak = "AKIAIOSFODNN7EXAMPLE";
        let sk = "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY";
        let now = Utc.with_ymd_and_hms(2013, 5, 24, 0, 0, 0).unwrap();

        // Official AWS S3 SigV4 Vector 1: GET Object with Range header
        let v1 = sigv4::sign_request_headers(
            "GET",
            "https",
            "examplebucket.s3.amazonaws.com",
            "/test.txt",
            &[],
            &[("range", "bytes=0-9")],
            sigv4::EMPTY_PAYLOAD_SHA256,
            ak,
            sk,
            "us-east-1",
            now,
        );
        assert_eq!(
            v1.signature,
            "f0e8bdb87c964420e857bd35b5d6ed310bd44f0170aba48dd91039c6036bdb41"
        );
        assert_eq!(v1.signed_headers, "host;range;x-amz-content-sha256;x-amz-date");

        // Official AWS S3 SigV4 Vector 2: PUT Object with special '$' in key & payload
        let payload = b"Welcome to Amazon S3.";
        let payload_hash = sigv4::sha256_hex(payload);
        assert_eq!(
            payload_hash,
            "44ce7dd67c959e0d3524ffac1771dfbba87d2b6b4b4e99e42034a8b803f8b072"
        );
        let v2 = sigv4::sign_request_headers(
            "PUT",
            "https",
            "examplebucket.s3.amazonaws.com",
            &sigv4::uri_encode_path("/test$file.text"),
            &[],
            &[
                ("date", "Fri, 24 May 2013 00:00:00 GMT"),
                ("x-amz-storage-class", "REDUCED_REDUNDANCY"),
            ],
            &payload_hash,
            ak,
            sk,
            "us-east-1",
            now,
        );
        assert_eq!(
            v2.signature,
            "98ad721746da40c64f1a55b78f14c238d841ea1380cd77a1b5971af0ece108bd"
        );

        // Official AWS S3 SigV4 Vector 3: GET Bucket (ListObjects with query params)
        let v3 = sigv4::sign_request_headers(
            "GET",
            "https",
            "examplebucket.s3.amazonaws.com",
            "/",
            &[("prefix", "J"), ("max-keys", "2")],
            &[],
            sigv4::EMPTY_PAYLOAD_SHA256,
            ak,
            sk,
            "us-east-1",
            now,
        );
        assert_eq!(
            v3.signature,
            "34b48302e7b5fa45bde8084f4b7868a86f0a534bc59db6670ed5711ef69dc6f7"
        );
        assert_eq!(v3.signed_headers, "host;x-amz-content-sha256;x-amz-date");

        // Official AWS S3 SigV4 Vector 4: Query-String Presigned GET URL
        let v4 = sigv4::presign_url(
            "GET",
            "https",
            "examplebucket.s3.amazonaws.com",
            "/test.txt",
            &[],
            &[],
            86400,
            ak,
            sk,
            "us-east-1",
            now,
        );
        assert_eq!(
            v4.signature,
            "aeeed9bbccd4d02ee5c0109b86d86835f995330da4c265957d157751f604d404"
        );
        assert!(v4.url.starts_with("https://examplebucket.s3.amazonaws.com/test.txt?"));
        assert!(v4.url.contains("X-Amz-Algorithm=AWS4-HMAC-SHA256"));
        assert!(v4.url.contains("X-Amz-SignedHeaders=host"));
        assert!(v4.url.ends_with(
            "&X-Amz-Signature=aeeed9bbccd4d02ee5c0109b86d86835f995330da4c265957d157751f604d404"
        ));

        // Path-Style vs Virtual-Hosted-Style endpoint addressing
        let ep_oss = sigv4::ParsedEndpoint::parse("oss-cn-hangzhou.aliyuncs.com:443/").unwrap();
        assert_eq!(ep_oss.scheme, "https");
        assert_eq!(ep_oss.port, None);
        assert_eq!(
            ep_oss.host_header(Some("demo-bkt"), false),
            "demo-bkt.oss-cn-hangzhou.aliyuncs.com"
        );
        assert_eq!(
            ep_oss.canonical_uri(Some("demo-bkt"), Some("报告/2026 年+100%.pdf"), false),
            "/%E6%8A%A5%E5%91%8A/2026%20%E5%B9%B4%2B100%25.pdf"
        );

        let ep_minio = sigv4::ParsedEndpoint::parse("http://127.0.0.1:9000").unwrap();
        assert_eq!(ep_minio.host_header(Some("bkt"), true), "127.0.0.1:9000");
        assert_eq!(
            ep_minio.canonical_uri(Some("bkt"), Some("/a/b c.txt"), true),
            "/bkt/a/b%20c.txt"
        );

        // Presigned PUT with Content-Type includes content-type;host in signed headers
        let put_presign = sigv4::presign_url(
            "PUT",
            "https",
            "demo-bkt.oss-cn-hangzhou.aliyuncs.com",
            "/img/logo.png",
            &[],
            &[("content-type", "image/png")],
            1800,
            ak,
            sk,
            "cn-hangzhou",
            now,
        );
        assert!(put_presign
            .url
            .contains("X-Amz-SignedHeaders=content-type%3Bhost"));

        // S3ClientInner virtual-hosted-style (path_style = false) end-to-end presign URL format
        let vh_cli = client::S3ClientInner::new();
        assert!(vh_cli.configure(
            "https://oss-cn-hangzhou.aliyuncs.com",
            ak,
            sk,
            "demo-bkt",
            Some("cn-hangzhou"),
            Some(false),
            Some(15_000),
        ));
        let vh_get = vh_cli.presign_get_url("folder/测试.txt", Some(900));
        assert!(vh_get.starts_with(
            "https://demo-bkt.oss-cn-hangzhou.aliyuncs.com/folder/%E6%B5%8B%E8%AF%95.txt?"
        ));
        assert!(vh_get.contains("X-Amz-Expires=900"));
        assert!(vh_get.contains("X-Amz-SignedHeaders=host"));
        assert!(vh_get.contains("cn-hangzhou%2Fs3%2Faws4_request"));

        let vh_put = vh_cli.presign_put_url("folder/pic.png", None, Some("image/png"));
        assert!(vh_put.starts_with("https://demo-bkt.oss-cn-hangzhou.aliyuncs.com/folder/pic.png?"));
        assert!(vh_put.contains("X-Amz-Expires=3600"));
        assert!(vh_put.contains("X-Amz-SignedHeaders=content-type%3Bhost"));
    }

    // ========================================================================
    // Test 3: Zero-Dep XML Parser & Builder Edge Cases
    // ========================================================================

    #[test]
    fn xml_parser_and_builder_edge_cases() {
        // Single-pass XML unescape prevents double-unescaping
        assert_eq!(xml::xml_unescape("&amp;lt;&gt;&quot;&apos;&#65;&#x42;"), "&lt;>\"'AB");
        assert_eq!(xml::strip_etag_quotes("  \"abc123\"  "), "abc123");

        let list_xml = r#"<?xml version="1.0" encoding="UTF-8"?>
        <ListBucketResult xmlns="http://s3.amazonaws.com/doc/2006-03-01/">
            <Name>test-bucket</Name>
            <KeyCount>2</KeyCount>
            <IsTruncated>true</IsTruncated>
            <NextContinuationToken>next&amp;tok==1</NextContinuationToken>
            <Contents>
                <Key>dir/a&amp;b &lt;1&gt;.txt</Key>
                <LastModified>2026-12-30T05:00:00.000Z</LastModified>
                <ETag>&quot;deadbeef&quot;</ETag>
                <Size>4096</Size>
            </Contents>
            <Contents>
                <s3:Key><![CDATA[raw/key&verbatim.bin]]></s3:Key>
                <s3:LastModified>2026-12-30T06:00:00.000Z</s3:LastModified>
                <s3:ETag>"cafe0001"</s3:ETag>
                <s3:Size>12</s3:Size>
            </Contents>
        </ListBucketResult>"#;

        let parsed = xml::parse_list_objects_v2(list_xml);
        assert!(parsed.is_truncated);
        assert_eq!(parsed.next_token, "next&tok==1");
        assert_eq!(parsed.items.len(), 2);
        assert_eq!(parsed.items[0].key, "dir/a&b <1>.txt");
        assert_eq!(parsed.items[0].size, 4096);
        assert_eq!(parsed.items[0].etag, "deadbeef");
        assert_eq!(parsed.items[1].key, "raw/key&verbatim.bin");
        assert_eq!(parsed.items[1].etag, "cafe0001");
        assert_eq!(parsed.items[1].size, 12);

        let init_xml = "<InitiateMultipartUploadResult><UploadId>up-999</UploadId></InitiateMultipartUploadResult>";
        assert_eq!(xml::parse_initiate_multipart_upload(init_xml).unwrap(), "up-999");

        let comp = xml::build_complete_multipart_upload(&[
            (1, "\"e1\"".to_string()),
            (2, "\"e2\"".to_string()),
        ]);
        assert!(comp.contains("<PartNumber>1</PartNumber><ETag>&quot;e1&quot;</ETag>"));
        assert!(comp.contains("<PartNumber>2</PartNumber><ETag>&quot;e2&quot;</ETag>"));

        let err_xml = "<Error><Code>AccessDenied</Code><Message>Access Denied</Message></Error>";
        assert_eq!(
            xml::parse_s3_error(err_xml),
            Some(("AccessDenied".to_string(), "Access Denied".to_string()))
        );
    }

    // ========================================================================
    // Test 4: End-to-End Mock S3 Server (PUT/HEAD/GET/LIST/MULTIPART/PRESIGN/DELETE)
    // ========================================================================

    #[test]
    fn e2e_mock_s3_server_full_lifecycle() {
        let srv = MockS3Server::start();
        let cli = client::S3ClientInner::new();

        // Validation failures produce descriptive errors
        assert!(!cli.configure("", "ak", "sk", "bkt", None, None, None));
        assert!(!cli.last_error().is_empty());

        // Configure client (path-style, custom region to exercise CreateBucketConfiguration XML)
        assert!(cli.configure(
            &srv.endpoint(),
            MockS3Server::ACCESS_KEY,
            MockS3Server::SECRET_KEY,
            "my-bucket",
            Some("ap-east-1"),
            Some(true),
            Some(10_000),
        ));
        assert!(cli.last_error().is_empty());

        // 1. CreateBucket (default bucket + explicit bucket)
        assert!(cli.create_bucket_sync(None));
        assert!(cli.create_bucket_sync(Some("extra-bucket")));
        {
            let st = srv.store.lock().unwrap();
            assert!(st.buckets.contains("my-bucket"));
            assert!(st.buckets.contains("extra-bucket"));
            assert_eq!(
                st.bucket_regions.get("my-bucket").map(String::as_str),
                Some("ap-east-1")
            );
        }

        // 2. PutBytes with binary payload + Chinese/space/special characters in key
        let special_key = "文档/测试 文件+100%.bin";
        let bin_data = vec![0u8, 1, 2, b'\r', b'\n', 0xFF, 0xFE, 42, 0];
        assert!(cli.put_bytes_sync(special_key, &bin_data, Some("application/x-custom")));
        assert!(cli.object_exists_sync(special_key));
        assert!(!cli.object_exists_sync("does/not/exist.bin"));
        assert!(cli.last_error().is_empty(), "404 on ObjectExists should not set error");

        // 3. HeadObject (existing + missing)
        let meta = cli.head_object_sync(special_key);
        assert_eq!(meta["exists"], true);
        assert_eq!(meta["size"], bin_data.len() as u64);
        assert_eq!(meta["content_type"], "application/x-custom");
        assert!(!meta["etag"].as_str().unwrap().is_empty());
        assert!(!meta["last_modified"].as_str().unwrap().is_empty());

        let meta_missing = cli.head_object_sync("no-such-key");
        assert_eq!(meta_missing["exists"], false);
        assert_eq!(meta_missing["size"], 0);

        // 4. GetBytes round-trip
        assert_eq!(cli.get_bytes_sync(special_key), bin_data);

        // 5. PutFile & GetFile round-trip (including auto Content-Type detection)
        let tmp_dir = std::env::temp_dir().join(format!(
            "es3_test_{}_{}",
            std::process::id(),
            Utc::now().timestamp_nanos_opt().unwrap_or(0)
        ));
        std::fs::create_dir_all(&tmp_dir).unwrap();
        let src_file = tmp_dir.join("hello.json");
        let dst_file = tmp_dir.join("nested").join("downloaded.json");
        let json_payload = r#"{"msg":"你好对象存储","n":12345}"#.as_bytes();
        std::fs::write(&src_file, json_payload).unwrap();

        assert!(cli.put_file_sync("data/hello.json", src_file.to_str().unwrap(), None));
        let fmeta = cli.head_object_sync("data/hello.json");
        assert_eq!(fmeta["content_type"], "application/json");
        assert!(cli.get_file_sync("data/hello.json", dst_file.to_str().unwrap()));
        assert_eq!(std::fs::read(&dst_file).unwrap(), json_payload);

        // 6. ListObjectsV2 with prefix & real pagination
        for i in 1..=5 {
            let k = format!("logs/item-{i:02}.txt");
            assert!(cli.put_bytes_sync(&k, format!("line-{i}").as_bytes(), Some("text/plain")));
        }
        let page1 = cli.list_objects_sync(Some("logs/"), Some(2), None);
        assert_eq!(page1["items"].as_array().unwrap().len(), 2);
        assert_eq!(page1["items"][0]["key"], "logs/item-01.txt");
        assert_eq!(page1["items"][1]["key"], "logs/item-02.txt");
        assert_eq!(page1["is_truncated"], true);
        let tok1 = page1["next_token"].as_str().unwrap().to_string();
        assert!(!tok1.is_empty());

        let page2 = cli.list_objects_sync(Some("logs/"), Some(2), Some(&tok1));
        assert_eq!(page2["items"].as_array().unwrap().len(), 2);
        assert_eq!(page2["items"][0]["key"], "logs/item-03.txt");
        assert_eq!(page2["is_truncated"], true);
        let tok2 = page2["next_token"].as_str().unwrap().to_string();

        let page3 = cli.list_objects_sync(Some("logs/"), Some(2), Some(&tok2));
        assert_eq!(page3["items"].as_array().unwrap().len(), 1);
        assert_eq!(page3["items"][0]["key"], "logs/item-05.txt");
        assert_eq!(page3["is_truncated"], false);
        assert_eq!(page3["next_token"], "");

        // 7. Multipart Upload success (3 parts of 4 KiB + trailing 1234 bytes)
        let big_file = tmp_dir.join("multipart.bin");
        let big_data: Vec<u8> = (0..(4096 * 2 + 1234))
            .map(|i| ((i * 31 + 7) & 0xFF) as u8)
            .collect();
        std::fs::write(&big_file, &big_data).unwrap();

        let mp_ok = client::block_on(cli.multipart_upload_file_with_part_bytes(
            "big/archive.bin",
            big_file.to_str().unwrap(),
            4096,
            Some("application/octet-stream"),
        ))
        .unwrap();
        assert!(mp_ok);
        assert_eq!(cli.get_bytes_sync("big/archive.bin"), big_data);

        // 8. Multipart Upload failure on Part 2 -> automatically sends AbortMultipartUpload!
        srv.fail_part_number.store(2, Ordering::SeqCst);
        let mp_err = client::block_on(cli.multipart_upload_file_with_part_bytes(
            "big/aborted.bin",
            big_file.to_str().unwrap(),
            4096,
            None,
        ));
        srv.fail_part_number.store(0, Ordering::SeqCst);
        assert!(mp_err.is_err());
        assert!(!cli.object_exists_sync("big/aborted.bin"));
        {
            let st = srv.store.lock().unwrap();
            assert_eq!(
                st.aborted_uploads.len(),
                1,
                "failed multipart upload must trigger DELETE ?uploadId=... abort"
            );
            assert!(st.uploads.is_empty(), "aborted upload state must be cleaned up");
        }

        // 9. Presigned GET URL works with a plain unauthenticated HTTP client!
        let get_url = cli.presign_get_url(special_key, Some(600));
        assert!(get_url.contains("X-Amz-Signature="));
        let raw_http = reqwest::Client::new();
        let fetched = client::block_on(async {
            let r = raw_http.get(&get_url).send().await.unwrap();
            assert_eq!(r.status(), StatusCode::OK);
            r.bytes().await.unwrap().to_vec()
        });
        assert_eq!(fetched, bin_data);

        // 10. Presigned PUT URL (without content-type AND with signed content-type)
        let put_url_any = cli.presign_put_url("presigned/direct.txt", Some(300), None);
        client::block_on(async {
            let r = raw_http
                .put(&put_url_any)
                .body("uploaded via presign")
                .send()
                .await
                .unwrap();
            assert_eq!(r.status(), StatusCode::OK);
        });
        assert_eq!(
            cli.get_bytes_sync("presigned/direct.txt"),
            b"uploaded via presign"
        );

        let put_url_png =
            cli.presign_put_url("presigned/img.png", Some(300), Some("image/png"));
        assert!(put_url_png.contains("X-Amz-SignedHeaders=content-type%3Bhost"));
        client::block_on(async {
            // Matching Content-Type succeeds
            let ok_r = raw_http
                .put(&put_url_png)
                .header("content-type", "image/png")
                .body(vec![0x89, b'P', b'N', b'G'])
                .send()
                .await
                .unwrap();
            assert_eq!(ok_r.status(), StatusCode::OK);

            // Mismatched Content-Type fails SigV4 verification (403)
            let bad_r = raw_http
                .put(&put_url_png)
                .header("content-type", "text/plain")
                .body(vec![1, 2, 3])
                .send()
                .await
                .unwrap();
            assert_eq!(bad_r.status(), StatusCode::FORBIDDEN);
        });
        assert_eq!(
            cli.get_bytes_sync("presigned/img.png"),
            vec![0x89, b'P', b'N', b'G']
        );

        // 11. DeleteObject
        assert!(cli.delete_object_sync(special_key));
        assert!(!cli.object_exists_sync(special_key));

        let _ = std::fs::remove_dir_all(&tmp_dir);
    }

    // ========================================================================
    // Test 5: Raw EDK ABI Sync + `@异步/@可错误` + Native JSON_DATA_TYPE
    // ========================================================================

    #[test]
    fn edk_abi_sync_and_async_fallible_commands() {
        init_mock_host();
        let srv = MockS3Server::start();

        let mut cli_obj_slot: *mut c_void = ptr::null_mut();
        let mut cli_slot_ptr: *mut c_void = (&mut cli_obj_slot as *mut *mut c_void) as *mut c_void;
        let mut self_arg = MDataInf::zeroed();
        self_arg.dt_data_type = DT_IS_VAR | local_type(0);
        self_arg.value.pp_compound_data = &mut cli_slot_ptr as *mut *mut c_void;

        let mut ret = MDataInf::zeroed();
        let tmp_dir = std::env::temp_dir().join(format!(
            "es3_abi_test_{}_{}",
            std::process::id(),
            Utc::now().timestamp_nanos_opt().unwrap_or(0)
        ));
        std::fs::create_dir_all(&tmp_dir).unwrap();
        let upload_src = tmp_dir.join("abi_upload.txt");
        let download_dst = tmp_dir.join("abi_download.txt");
        std::fs::write(&upload_src, b"ABI file body 1234567890").unwrap();

        unsafe {
            // Slot 0: Ctor
            (commands::COMMANDS[0].func)(&mut ret, 1, &mut self_arg);
            assert!(!cli_obj_slot.is_null());

            // Slot 2: Copy into second handle (shares Arc)
            let mut copy_obj_slot: *mut c_void = cli_obj_slot; // simulate bitwise memcpy
            let mut copy_slot_ptr: *mut c_void =
                (&mut copy_obj_slot as *mut *mut c_void) as *mut c_void;
            let mut copy_arg = MDataInf::zeroed();
            copy_arg.dt_data_type = DT_IS_VAR | local_type(0);
            copy_arg.value.pp_compound_data = &mut copy_slot_ptr as *mut *mut c_void;
            let mut copy_args = [copy_arg, self_arg];
            (commands::COMMANDS[2].func)(&mut ret, 2, copy_args.as_mut_ptr());
            assert_eq!(copy_obj_slot, cli_obj_slot);

            // Slot 3: 配置
            let ep_cs = CString::new(srv.endpoint()).unwrap();
            let ak_cs = CString::new(MockS3Server::ACCESS_KEY).unwrap();
            let sk_cs = CString::new(MockS3Server::SECRET_KEY).unwrap();
            let bkt_cs = CString::new("abi-bucket").unwrap();
            let reg_cs = CString::new("us-east-1").unwrap();
            let mut cfg_args = [
                self_arg,
                make_text_arg(&ep_cs),
                make_text_arg(&ak_cs),
                make_text_arg(&sk_cs),
                make_text_arg(&bkt_cs),
                make_text_arg(&reg_cs),
                make_bool_arg(true),
                make_i32_arg(10_000),
            ];
            (commands::COMMANDS[3].func)(&mut ret, cfg_args.len() as i32, cfg_args.as_mut_ptr());
            assert_eq!({ ret.value.bool_val }, 1);

            // Slot 5: 异步创建桶 (via copied handle!)
            let mut ab_args = [copy_arg];
            (commands::COMMANDS[5].func)(&mut ret, 1, ab_args.as_mut_ptr());
            let tid_bkt = ret.value.int64_val;
            assert!(tid_bkt > 0);
            let snap = wait_task(tid_bkt);
            assert_eq!(snap.bool_val, Some(true));
            assert_eq!(snap.err_code, 0);

            // Slot 7: 异步上传字节集
            let key_cs = CString::new("abi/hello.bin").unwrap();
            let ct_cs = CString::new("application/octet-stream").unwrap();
            let bin_buf = make_bin_buf(&[10, 20, 30, 40, 50]);
            let mut aput_args = [
                self_arg,
                make_text_arg(&key_cs),
                make_bin_arg(&bin_buf),
                make_text_arg(&ct_cs),
            ];
            (commands::COMMANDS[7].func)(&mut ret, aput_args.len() as i32, aput_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bool_val, Some(true));
            assert_eq!(snap.err_code, 0);

            // Slot 13: 异步下载字节集
            let mut aget_args = [self_arg, make_text_arg(&key_cs)];
            (commands::COMMANDS[13].func)(&mut ret, aget_args.len() as i32, aget_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bin_val.as_deref(), Some(&[10u8, 20, 30, 40, 50][..]));
            assert_eq!(snap.err_code, 0);

            // Slot 12: 同步下载字节集
            (commands::COMMANDS[12].func)(&mut ret, aget_args.len() as i32, aget_args.as_mut_ptr());
            assert_eq!(take_ret_bin(&ret), vec![10u8, 20, 30, 40, 50]);

            // Slot 11: 异步分片上传文件
            let mp_key_cs = CString::new("abi/mp_file.txt").unwrap();
            let src_cs = CString::new(upload_src.to_str().unwrap()).unwrap();
            let mut amp_args = [
                self_arg,
                make_text_arg(&mp_key_cs),
                make_text_arg(&src_cs),
                make_i32_arg(1),
                make_null_arg(),
            ];
            (commands::COMMANDS[11].func)(&mut ret, amp_args.len() as i32, amp_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bool_val, Some(true));
            assert_eq!(snap.err_code, 0);

            // Slot 15: 异步下载文件
            let dst_cs = CString::new(download_dst.to_str().unwrap()).unwrap();
            let mut agf_args = [self_arg, make_text_arg(&mp_key_cs), make_text_arg(&dst_cs)];
            (commands::COMMANDS[15].func)(&mut ret, agf_args.len() as i32, agf_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bool_val, Some(true));
            assert_eq!(
                std::fs::read(&download_dst).unwrap(),
                b"ABI file body 1234567890"
            );

            // Slot 20: 同步取对象元信息 -> JSON_DATA_TYPE
            let mut head_args = [self_arg, make_text_arg(&mp_key_cs)];
            (commands::COMMANDS[20].func)(&mut ret, 2, head_args.as_mut_ptr());
            let head_json = take_ret_json(&ret);
            assert_eq!(head_json["exists"], true);
            assert_eq!(head_json["size"], 24);
            assert_eq!(head_json["content_type"], "text/plain; charset=utf-8");

            // Slot 21: 异步取对象元信息 -> JSON_DATA_TYPE
            (commands::COMMANDS[21].func)(&mut ret, 2, head_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            let ahead_json: Value = serde_json::from_str(snap.json_val.as_deref().unwrap()).unwrap();
            assert_eq!(ahead_json["exists"], true);
            assert_eq!(ahead_json["size"], 24);

            // Slot 22 & 23: 列举对象 & 异步列举对象 -> JSON_DATA_TYPE
            let pfx_cs = CString::new("abi/").unwrap();
            let mut list_args = [self_arg, make_text_arg(&pfx_cs), make_i32_arg(10), make_null_arg()];
            (commands::COMMANDS[22].func)(&mut ret, list_args.len() as i32, list_args.as_mut_ptr());
            let list_json = take_ret_json(&ret);
            assert_eq!(list_json["items"].as_array().unwrap().len(), 2);

            (commands::COMMANDS[23].func)(&mut ret, list_args.len() as i32, list_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            let alist_json: Value = serde_json::from_str(snap.json_val.as_deref().unwrap()).unwrap();
            assert_eq!(alist_json["items"].as_array().unwrap().len(), 2);

            // Slot 24 & 25: 生成预签名下载URL & 生成预签名上传URL
            let mut pg_args = [self_arg, make_text_arg(&key_cs), make_i32_arg(120)];
            (commands::COMMANDS[24].func)(&mut ret, pg_args.len() as i32, pg_args.as_mut_ptr());
            let pg_url = take_ret_text(&ret);
            assert!(pg_url.contains("X-Amz-Expires=120"));
            assert!(pg_url.contains("X-Amz-Signature="));

            let mut pp_args = [self_arg, make_text_arg(&key_cs), make_i32_arg(180), make_text_arg(&ct_cs)];
            (commands::COMMANDS[25].func)(&mut ret, pp_args.len() as i32, pp_args.as_mut_ptr());
            let pp_url = take_ret_text(&ret);
            assert!(pp_url.contains("X-Amz-Expires=180"));
            assert!(pp_url.contains("X-Amz-SignedHeaders=content-type%3Bhost"));

            // Slot 13 error path: 异步下载不存在的对象触发 @可错误 (HTTP 404) & 更新 取最后错误
            let missing_cs = CString::new("abi/nonexistent.bin").unwrap();
            let mut miss_args = [self_arg, make_text_arg(&missing_cs)];
            (commands::COMMANDS[13].func)(&mut ret, 2, miss_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.err_code, 404);
            assert!(snap.err_msg.as_deref().unwrap_or("").contains("NoSuchKey"));

            // Slot 26: 取最后错误
            (commands::COMMANDS[26].func)(&mut ret, 1, &mut self_arg);
            let err_txt = take_ret_text(&ret);
            assert!(err_txt.contains("NoSuchKey"));

            // Slot 17 & 19: 异步删除对象 & 异步对象是否存在
            let mut adel_args = [self_arg, make_text_arg(&key_cs)];
            (commands::COMMANDS[17].func)(&mut ret, 2, adel_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bool_val, Some(true));

            (commands::COMMANDS[19].func)(&mut ret, 2, adel_args.as_mut_ptr());
            let snap = wait_task(ret.value.int64_val);
            assert_eq!(snap.bool_val, Some(false));
            assert_eq!(snap.err_code, 0);

            // Slot 1: Dtor on both original and copied handles
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut copy_arg);
            assert!(copy_obj_slot.is_null());
            (commands::COMMANDS[1].func)(&mut ret, 1, &mut self_arg);
            assert!(cli_obj_slot.is_null());
        }

        let _ = std::fs::remove_dir_all(&tmp_dir);
    }
}
