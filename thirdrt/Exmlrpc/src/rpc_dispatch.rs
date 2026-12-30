//! 声明式 ERPC 方法路由、中间件与 `RPC上下文` 调度器（承载于 ERPC 1.0/2.0 帧，兼容原版回调）。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};

use edk::abi::*;
use serde_json::{json, Value};

use crate::runtime::extract_obj_slot;

pub type PfnAutoRpcThunk = unsafe extern "C" fn(ctx_id: i64) -> i64;

#[derive(Clone)]
pub struct AutoRpcMethodEntry {
    pub method: String,
    pub thunk: PfnAutoRpcThunk,
    pub is_async: bool,
}

#[derive(Clone)]
pub struct AutoRpcMiddlewareEntry {
    pub prefix: String,
    pub thunk: PfnAutoRpcThunk,
    pub is_async: bool,
}

#[derive(Clone)]
pub struct AutoRpcEventEntry {
    /// 0 = 上线(connect), 1 = 断开(disconnect), 2 = 消息(raw message)
    pub event_kind: i32,
    pub thunk: PfnAutoRpcThunk,
    pub is_async: bool,
}

static AUTO_RPC_METHODS: OnceLock<RwLock<Vec<AutoRpcMethodEntry>>> = OnceLock::new();
static AUTO_RPC_MIDDLEWARES: OnceLock<RwLock<Vec<AutoRpcMiddlewareEntry>>> = OnceLock::new();
static HAS_MIDDLEWARES: AtomicBool = AtomicBool::new(false);
static AUTO_RPC_EVENTS: OnceLock<RwLock<Vec<AutoRpcEventEntry>>> = OnceLock::new();

fn methods_table() -> &'static RwLock<Vec<AutoRpcMethodEntry>> {
    AUTO_RPC_METHODS.get_or_init(|| RwLock::new(Vec::new()))
}

fn middlewares_table() -> &'static RwLock<Vec<AutoRpcMiddlewareEntry>> {
    AUTO_RPC_MIDDLEWARES.get_or_init(|| RwLock::new(Vec::new()))
}

fn events_table() -> &'static RwLock<Vec<AutoRpcEventEntry>> {
    AUTO_RPC_EVENTS.get_or_init(|| RwLock::new(Vec::new()))
}

pub fn register_rpc_method(method: &str, thunk: PfnAutoRpcThunk, is_async: bool) -> usize {
    let mut g = methods_table().write().unwrap_or_else(|e| e.into_inner());
    let name = method.trim().to_string();
    if let Some(pos) = g.iter().position(|e| e.method == name) {
        g[pos] = AutoRpcMethodEntry {
            method: name,
            thunk,
            is_async,
        };
    } else {
        g.push(AutoRpcMethodEntry {
            method: name,
            thunk,
            is_async,
        });
    }
    g.len()
}

pub fn register_rpc_middleware(prefix: &str, thunk: PfnAutoRpcThunk, is_async: bool) -> usize {
    let mut g = middlewares_table().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoRpcMiddlewareEntry {
        prefix: prefix.trim().to_string(),
        thunk,
        is_async,
    });
    HAS_MIDDLEWARES.store(true, Ordering::Release);
    g.len()
}

pub fn register_rpc_event(event_kind: i32, thunk: PfnAutoRpcThunk, is_async: bool) -> usize {
    let mut g = events_table().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoRpcEventEntry {
        event_kind,
        thunk,
        is_async,
    });
    g.len()
}

pub fn has_any_declarative_methods() -> bool {
    methods_table()
        .read()
        .map(|g| !g.is_empty())
        .unwrap_or(false)
}

pub fn lookup_rpc_method(method: &str) -> Option<AutoRpcMethodEntry> {
    methods_table()
        .read()
        .ok()
        .and_then(|g| g.iter().find(|e| e.method == method).cloned())
}

pub fn matching_middlewares(method: &str) -> Vec<AutoRpcMiddlewareEntry> {
    if !HAS_MIDDLEWARES.load(Ordering::Acquire) {
        return Vec::new();
    }
    middlewares_table()
        .read()
        .map(|g| {
            g.iter()
                .filter(|m| rpc_middleware_matches(&m.prefix, method))
                .cloned()
                .collect()
        })
        .unwrap_or_default()
}

pub fn matching_events(event_kind: i32) -> Vec<AutoRpcEventEntry> {
    events_table()
        .read()
        .map(|g| {
            g.iter()
                .filter(|e| e.event_kind == event_kind)
                .cloned()
                .collect()
        })
        .unwrap_or_default()
}

pub fn rpc_middleware_matches(prefix: &str, method: &str) -> bool {
    let p = prefix.trim();
    if p.is_empty() || p == "*" || p == "真" || p.eq_ignore_ascii_case("true") {
        return true;
    }
    if method == p {
        return true;
    }
    if let Some(rest) = method.strip_prefix(p) {
        if p.ends_with('.') || p.ends_with('/') {
            return true;
        }
        return rest.starts_with('.') || rest.starts_with('/');
    }
    false
}

#[cfg(test)]
pub fn clear_declarative_registries() {
    HAS_MIDDLEWARES.store(false, Ordering::Release);
    if let Ok(mut g) = methods_table().write() {
        g.clear();
    }
    if let Ok(mut g) = middlewares_table().write() {
        g.clear();
    }
    if let Ok(mut g) = events_table().write() {
        g.clear();
    }
}

// ============================================================================
// RPC上下文（ERPCContext）与活跃上下文表
// ============================================================================

pub struct RpcCtxInner {
    pub client_handle: i32,
    pub peer_ip: String,
    pub proto_ver: i32,
    pub method: String,
    pub event_kind: i32,
    pub req_code: String,
    pub raw_payload: Vec<u8>,
    pub params_json: Value,
    pub attrs: RwLock<HashMap<String, String>>,
    pub aborted: AtomicBool,
    pub written: AtomicBool,
    pub response_bytes: Mutex<Option<Vec<u8>>>,
}

impl RpcCtxInner {
    pub fn new(
        client_handle: i32,
        peer_ip: String,
        proto_ver: i32,
        method: String,
        event_kind: i32,
        req_code: String,
        raw_payload: Vec<u8>,
        params_json: Value,
    ) -> Self {
        Self {
            client_handle,
            peer_ip,
            proto_ver,
            method,
            event_kind,
            req_code,
            raw_payload,
            params_json,
            attrs: RwLock::new(HashMap::new()),
            aborted: AtomicBool::new(false),
            written: AtomicBool::new(false),
            response_bytes: Mutex::new(None),
        }
    }

    pub fn new_empty() -> Self {
        Self::new(0, String::new(), 0, String::new(), -1, String::new(), Vec::new(), Value::Object(Default::default()))
    }

    pub fn set_attr(&self, k: &str, v: &str) {
        if let Ok(mut g) = self.attrs.write() {
            g.insert(k.to_string(), v.to_string());
        }
    }

    pub fn get_attr(&self, k: &str, default: &str) -> String {
        self.attrs
            .read()
            .ok()
            .and_then(|g| g.get(k).cloned())
            .unwrap_or_else(|| default.to_string())
    }

    pub fn get_param_text(&self, name: &str) -> String {
        if name.is_empty() {
            return match &self.params_json {
                Value::String(s) => s.clone(),
                Value::Null => String::new(),
                other => other.to_string(),
            };
        }
        let Some(v) = self.params_json.get(name) else {
            return String::new();
        };
        match v {
            Value::Null => String::new(),
            Value::Bool(b) => if *b { "1".to_string() } else { "0".to_string() },
            Value::Number(n) => n.to_string(),
            Value::String(s) => s.clone(),
            other => other.to_string(),
        }
    }

    pub fn get_param_json_text(&self, name: &str) -> String {
        if !name.is_empty() {
            if let Some(v) = self.params_json.get(name) {
                return v.to_string();
            }
        }
        self.params_json.to_string()
    }

    pub fn write_ok_value(&self, val: Value) {
        if self.written.swap(true, Ordering::AcqRel) {
            return;
        }
        let body = serde_json::to_vec(&json!({ "ok": true, "data": val }))
            .unwrap_or_else(|_| b"{\"ok\":true,\"data\":null}".to_vec());
        if let Ok(mut g) = self.response_bytes.lock() {
            *g = Some(body);
        }
    }

    pub fn write_ok_json_raw(&self, raw_json: &str) {
        let val = serde_json::from_str::<Value>(raw_json)
            .unwrap_or_else(|_| Value::String(raw_json.to_string()));
        self.write_ok_value(val);
    }

    pub fn write_error(&self, code: i32, msg: &str, abort: bool) {
        self.write_error_with_trace(code, msg, "", abort);
    }

    pub fn write_error_with_trace(&self, code: i32, msg: &str, trace: &str, abort: bool) {
        if abort {
            self.aborted.store(true, Ordering::Release);
        }
        self.written.store(true, Ordering::Release);
        let code_norm = if code == 0 { 500 } else { code };
        let trace_trim = trace.trim();
        let full_trace = if !self.method.is_empty() {
            let rpc_tag = format!("RPC[{}]", self.method);
            if trace_trim.is_empty() {
                rpc_tag
            } else if trace_trim == rpc_tag || trace_trim.starts_with(&format!("{rpc_tag} -> ")) {
                trace_trim.to_string()
            } else {
                format!("{rpc_tag} -> {trace_trim}")
            }
        } else {
            trace_trim.to_string()
        };
        let body = if full_trace.is_empty() {
            serde_json::to_vec(&json!({
                "ok": false,
                "code": code_norm,
                "error": msg
            }))
        } else {
            serde_json::to_vec(&json!({
                "ok": false,
                "code": code_norm,
                "error": msg,
                "trace": full_trace
            }))
        }
        .unwrap_or_else(|_| b"{\"ok\":false,\"code\":500,\"error\":\"internal error\"}".to_vec());
        if let Ok(mut g) = self.response_bytes.lock() {
            *g = Some(body);
        }
    }

    pub fn write_raw_bytes(&self, bytes: Vec<u8>) {
        if self.written.swap(true, Ordering::AcqRel) {
            return;
        }
        if let Ok(mut g) = self.response_bytes.lock() {
            *g = Some(bytes);
        }
    }

    pub fn write_return_mdata(&self, val: *const MDataInf, raw_mode: bool) {
        if val.is_null() {
            return;
        }
        if raw_mode {
            if let Some(bytes) = mdata_to_raw_bytes(val) {
                self.write_raw_bytes(bytes);
            }
            return;
        }
        // Fast-path for native JSON: stringify straight into {"ok":true,"data":...} without serde_json round-trip
        let slot = unsafe { ptr::read_unaligned(val) };
        let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
        let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
        if base == JSON_DATA_TYPE {
            if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
                let h = unsafe {
                    if is_var
                        && !slot.value.pp_compound_data.is_null()
                        && !(*slot.value.pp_compound_data).is_null()
                    {
                        (*((*slot.value.pp_compound_data) as *const JsonBox)).handle
                    } else if !slot.value.compound_data.is_null() {
                        (*(slot.value.compound_data as *const JsonBox)).handle
                    } else {
                        ptr::null_mut()
                    }
                };
                if !h.is_null() {
                    let mut buf = Vec::<u8>::with_capacity(96);
                    buf.extend_from_slice(b"{\"ok\":true,\"data\":");
                    unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
                        if !data.is_null() && !user.is_null() && len > 0 {
                            let out = &mut *(user as *mut Vec<u8>);
                            out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
                        }
                    }
                    unsafe {
                        (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                    }
                    buf.push(b'}');
                    self.write_raw_bytes(buf);
                    return;
                }
            }
        }
        let jv = mdata_to_json_value(val);
        self.write_ok_value(jv);
    }

    pub fn take_response_bytes(&self) -> Option<Vec<u8>> {
        self.response_bytes.lock().ok().and_then(|mut g| g.take())
    }
}

const RPC_CTX_SHARDS: usize = 64;
static NEXT_RPC_CTX_ID: AtomicI64 = AtomicI64::new(1);
static RPC_CTX_SHARDS_MAP: OnceLock<[Mutex<HashMap<i64, Arc<RpcCtxInner>>>; RPC_CTX_SHARDS]> =
    OnceLock::new();

#[inline]
fn rpc_ctx_shard(id: i64) -> &'static Mutex<HashMap<i64, Arc<RpcCtxInner>>> {
    let shards = RPC_CTX_SHARDS_MAP
        .get_or_init(|| core::array::from_fn(|_| Mutex::new(HashMap::new())));
    &shards[(id as usize) & (RPC_CTX_SHARDS - 1)]
}

pub fn insert_rpc_ctx(ctx: Arc<RpcCtxInner>) -> i64 {
    let id = NEXT_RPC_CTX_ID.fetch_add(1, Ordering::Relaxed);
    if let Ok(mut g) = rpc_ctx_shard(id).lock() {
        g.insert(id, ctx);
    }
    id
}

pub fn get_rpc_ctx(id: i64) -> Option<Arc<RpcCtxInner>> {
    rpc_ctx_shard(id).lock().ok().and_then(|g| g.get(&id).cloned())
}

pub fn remove_rpc_ctx(id: i64) {
    if let Ok(mut g) = rpc_ctx_shard(id).lock() {
        g.remove(&id);
    }
}

struct RpcCtxGuard(i64);
impl Drop for RpcCtxGuard {
    fn drop(&mut self) {
        remove_rpc_ctx(self.0);
    }
}

// ============================================================================
// RPC上下文对象生命周期（SDT_INT_PTR 隐藏槽位持有 Arc<RpcCtxInner> 原始指针）
// ============================================================================

pub fn ctor_rpc_ctx(args: &[MDataInf]) {
    let Some(a0) = args.first() else { return };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let arc = Arc::new(RpcCtxInner::new_empty());
        *slot = Arc::into_raw(arc) as *mut c_void;
    }
}

pub fn copy_rpc_ctx(args: &[MDataInf]) {
    if args.len() < 2 {
        return;
    }
    unsafe {
        let dst = extract_obj_slot(&args[0]);
        let src = extract_obj_slot(&args[1]);
        if dst.is_null() || src.is_null() {
            return;
        }
        // OBJECT_COPY 是复制构造函数：调用前 easycl 会先 memcpy 原始字节，决不能释放 *dst！
        let sraw = *src as *const RpcCtxInner;
        if sraw.is_null() {
            let arc = Arc::new(RpcCtxInner::new_empty());
            *dst = Arc::into_raw(arc) as *mut c_void;
        } else {
            Arc::increment_strong_count(sraw);
            *dst = sraw as *mut c_void;
        }
    }
}

pub fn dtor_rpc_ctx(args: &[MDataInf]) {
    let Some(a0) = args.first() else { return };
    unsafe {
        let slot = extract_obj_slot(a0);
        if slot.is_null() {
            return;
        }
        let raw = *slot as *const RpcCtxInner;
        if !raw.is_null() {
            *slot = ptr::null_mut();
            drop(Arc::from_raw(raw));
        }
    }
}

pub unsafe fn borrow_rpc_ctx<'a>(args: &[MDataInf]) -> Option<&'a RpcCtxInner> {
    let a0 = args.first()?;
    let slot = extract_obj_slot(a0);
    if slot.is_null() || (*slot).is_null() {
        return None;
    }
    Some(&*(*slot as *const RpcCtxInner))
}

// ============================================================================
// MDataInf <-> serde_json::Value / 原始字节转换与释放
// ============================================================================

pub fn mdata_to_json_value(val: *const MDataInf) -> Value {
    if val.is_null() {
        return Value::Null;
    }
    let slot = unsafe { ptr::read_unaligned(val) };
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => Value::Null,
            SDT_BOOL => {
                let b = if is_var && !slot.value.p_bool.is_null() {
                    *slot.value.p_bool != 0
                } else {
                    slot.value.bool_val != 0
                };
                Value::Bool(b)
            }
            SDT_BYTE => {
                let v = if is_var && !slot.value.p_byte.is_null() { *slot.value.p_byte } else { slot.value.byte_val };
                json!(v)
            }
            SDT_SHORT => {
                let v = if is_var && !slot.value.p_short.is_null() { *slot.value.p_short } else { slot.value.short_val };
                json!(v)
            }
            SDT_UINT16 => {
                let v = if is_var && !slot.value.p_uint16.is_null() { *slot.value.p_uint16 } else { slot.value.uint16_val };
                json!(v)
            }
            SDT_INT => {
                let v = if is_var && !slot.value.p_int.is_null() { *slot.value.p_int } else { slot.value.int_val };
                json!(v)
            }
            SDT_UINT32 => {
                let v = if is_var && !slot.value.p_uint.is_null() { *slot.value.p_uint } else { slot.value.uint_val };
                json!(v)
            }
            SDT_INT64 => {
                let v = if is_var && !slot.value.p_int64.is_null() { *slot.value.p_int64 } else { slot.value.int64_val };
                json!(v)
            }
            SDT_UINT64 => {
                let v = if is_var && !slot.value.p_uint64.is_null() { *slot.value.p_uint64 } else { slot.value.uint64_val };
                json!(v)
            }
            SDT_INT_PTR => {
                let v = if is_var && !slot.value.p_intptr.is_null() { *slot.value.p_intptr } else { slot.value.intptr_val };
                json!(v as i64)
            }
            SDT_FLOAT => {
                let v = if is_var && !slot.value.p_float.is_null() { *slot.value.p_float } else { slot.value.float_val };
                json!(v)
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = if is_var && !slot.value.p_double.is_null() { *slot.value.p_double } else { slot.value.double_val };
                json!(v)
            }
            SDT_TEXT => {
                let p = if is_var {
                    if slot.value.pp_text.is_null() { ptr::null() } else { *slot.value.pp_text as *const c_char }
                } else {
                    slot.value.text_ptr as *const c_char
                };
                if p.is_null() {
                    Value::String(String::new())
                } else {
                    Value::String(CStr::from_ptr(p).to_string_lossy().into_owned())
                }
            }
            SDT_BIN => {
                let bytes = mdata_extract_bin(&slot, is_var);
                Value::String(String::from_utf8_lossy(&bytes).into_owned())
            }
            JSON_DATA_TYPE => {
                if let Some(jvt) = edk::host::json_vtable().as_ref() {
                    let h = if is_var
                        && !slot.value.pp_compound_data.is_null()
                        && !(*slot.value.pp_compound_data).is_null()
                    {
                        (*((*slot.value.pp_compound_data) as *const JsonBox)).handle
                    } else if !slot.value.compound_data.is_null() {
                        (*(slot.value.compound_data as *const JsonBox)).handle
                    } else {
                        ptr::null_mut()
                    };
                    if !h.is_null() {
                        let mut buf = Vec::<u8>::new();
                        unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
                            if !data.is_null() && !user.is_null() && len > 0 {
                                let out = &mut *(user as *mut Vec<u8>);
                                out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
                            }
                        }
                        (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                        if let Ok(v) = serde_json::from_slice::<Value>(&buf) {
                            return v;
                        }
                    }
                }
                Value::Null
            }
            _ => Value::Null,
        }
    }
}

unsafe fn mdata_extract_bin(slot: &MDataInf, is_var: bool) -> Vec<u8> {
    let p = if is_var {
        if slot.value.pp_bin.is_null() { ptr::null() } else { *slot.value.pp_bin as *const u8 }
    } else {
        slot.value.bin_ptr as *const u8
    };
    if p.is_null() {
        return Vec::new();
    }
    let len = i32::from_ne_bytes(ptr::read_unaligned(p.add(4) as *const [u8; 4]));
    if len <= 0 {
        return Vec::new();
    }
    slice::from_raw_parts(p.add(8), len as usize).to_vec()
}

fn mdata_to_raw_bytes(val: *const MDataInf) -> Option<Vec<u8>> {
    if val.is_null() {
        return None;
    }
    let slot = unsafe { ptr::read_unaligned(val) };
    let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
    let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => None,
            SDT_TEXT => {
                let p = if is_var {
                    if slot.value.pp_text.is_null() { ptr::null() } else { *slot.value.pp_text as *const c_char }
                } else {
                    slot.value.text_ptr as *const c_char
                };
                if p.is_null() {
                    Some(Vec::new())
                } else {
                    Some(CStr::from_ptr(p).to_bytes().to_vec())
                }
            }
            SDT_BIN => Some(mdata_extract_bin(&slot, is_var)),
            _ => {
                let jv = mdata_to_json_value(val);
                Some(jv.to_string().into_bytes())
            }
        }
    }
}

unsafe fn free_owned_mdata(slot: &MDataInf) {
    let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    match base {
        SDT_TEXT => {
            if !slot.value.text_ptr.is_null() {
                edk::host::free(slot.value.text_ptr as *mut c_void);
            }
        }
        SDT_BIN => {
            if !slot.value.bin_ptr.is_null() {
                edk::host::free(slot.value.bin_ptr as *mut c_void);
            }
        }
        JSON_DATA_TYPE => {
            let jb = slot.value.compound_data as *mut JsonBox;
            if !jb.is_null() {
                if !(*jb).handle.is_null() {
                    if let Some(jvt) = edk::host::json_vtable().as_ref() {
                        (jvt.release)((*jb).handle);
                    }
                }
                edk::host::free(jb as *mut c_void);
            }
        }
        _ => {}
    }
}

// ============================================================================
// 异步协程任务等待桥（零阻塞 OS 线程，复用 krnln AsyncVTable）
// ============================================================================

enum AsyncTaskOutcome {
    Ok(MDataInf),
    Err(i32, String, String),
}

async fn await_krnln_task(tid: i64) -> AsyncTaskOutcome {
    if tid <= 0 {
        return AsyncTaskOutcome::Ok(MDataInf::zeroed());
    }
    let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
        return AsyncTaskOutcome::Ok(MDataInf::zeroed());
    };
    if unsafe { (avt.is_done)(tid) == 0 } {
        let (tx, rx) = tokio::sync::oneshot::channel::<()>();
        let tx_box = Box::into_raw(Box::new(tx)) as *mut c_void;
        unsafe extern "C" fn on_done(_tid: i64, ctx: *mut c_void) {
            if !ctx.is_null() {
                let tx = Box::from_raw(ctx as *mut tokio::sync::oneshot::Sender<()>);
                let _ = tx.send(());
            }
        }
        let already_done = unsafe { (avt.on_complete)(tid, on_done, tx_box) };
        if already_done != 0 {
            unsafe { drop(Box::from_raw(tx_box as *mut tokio::sync::oneshot::Sender<()>)) };
        } else {
            let _ = rx.await;
        }
    }

    let mut err_info = ErrorInfoData::zeroed();
    let has_err = unsafe { (avt.take_error)(tid, &mut err_info) };
    if has_err != 0 {
        let code = { err_info.code };
        let msg = unsafe {
            if err_info.msg.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.msg).to_string_lossy().into_owned();
                edk::host::free(err_info.msg as *mut c_void);
                s
            }
        };
        let src = unsafe {
            if err_info.source.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.source).to_string_lossy().into_owned();
                edk::host::free(err_info.source as *mut c_void);
                s
            }
        };
        let trace_raw = unsafe {
            if err_info.trace.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.trace).to_string_lossy().into_owned();
                edk::host::free(err_info.trace as *mut c_void);
                s
            }
        };
        let trace = if trace_raw.is_empty() { src } else { trace_raw };
        unsafe {
            (avt.release_task)(tid);
        }
        return AsyncTaskOutcome::Err(code, msg, trace);
    }

    let mut out_val = MDataInf::zeroed();
    unsafe {
        (avt.take_result)(tid, &mut out_val);
        (avt.release_task)(tid);
    }
    AsyncTaskOutcome::Ok(out_val)
}

async fn run_thunk(thunk: PfnAutoRpcThunk, is_async: bool, ctx_id: i64) -> Option<AsyncTaskOutcome> {
    if is_async {
        let tid = unsafe { thunk(ctx_id) };
        if tid > 0 {
            Some(await_krnln_task(tid).await)
        } else {
            None
        }
    } else {
        let _ = tokio::task::spawn_blocking(move || unsafe {
            let _ = thunk(ctx_id);
        })
        .await;
        None
    }
}

// ============================================================================
// 服务端统一声明式分派入口（由 server.rs 调用）
// ============================================================================

/// 同步快路径结果：允许服务端读循环对无中间件的 `@异步` `@eRPC方法` 零 spawn 就地完成。
pub enum FastRpcDispatch {
    /// 非快路径（含中间件、同步方法、非 JSON-RPC、或未命中需走常规异步分支）。
    Fallback,
    /// 已就地执行完毕并产出响应字节。
    Done(Vec<u8>),
    /// `@异步` 方法已启动但尚未完成（挂起在 I/O），需由异步任务等待 `tid` 完成后写出。
    Pending {
        tid: i64,
        ctx: Arc<RpcCtxInner>,
        ctx_id: i64,
    },
}

fn consume_completed_task_sync(avt: &edk::abi::AsyncVTable, tid: i64) -> AsyncTaskOutcome {
    let mut err_info = ErrorInfoData::zeroed();
    let has_err = unsafe { (avt.take_error)(tid, &mut err_info) };
    if has_err != 0 {
        let code = { err_info.code };
        let msg = unsafe {
            if err_info.msg.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.msg).to_string_lossy().into_owned();
                edk::host::free(err_info.msg as *mut c_void);
                s
            }
        };
        let src = unsafe {
            if err_info.source.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.source).to_string_lossy().into_owned();
                edk::host::free(err_info.source as *mut c_void);
                s
            }
        };
        let trace_raw = unsafe {
            if err_info.trace.is_null() {
                String::new()
            } else {
                let s = CStr::from_ptr(err_info.trace).to_string_lossy().into_owned();
                edk::host::free(err_info.trace as *mut c_void);
                s
            }
        };
        let trace = if trace_raw.is_empty() { src } else { trace_raw };
        unsafe {
            (avt.release_task)(tid);
        }
        return AsyncTaskOutcome::Err(code, msg, trace);
    }

    let mut out_val = MDataInf::zeroed();
    unsafe {
        (avt.take_result)(tid, &mut out_val);
        (avt.release_task)(tid);
    }
    AsyncTaskOutcome::Ok(out_val)
}

fn finalize_rpc_outcome(ctx: &RpcCtxInner, outcome: Option<AsyncTaskOutcome>) -> Vec<u8> {
    match outcome {
        Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
            ctx.write_error_with_trace(code, &msg, &trace, false);
        }
        Some(AsyncTaskOutcome::Ok(val)) => {
            if !ctx.written.load(Ordering::Acquire) {
                ctx.write_return_mdata(&val as *const MDataInf, false);
            }
            unsafe { free_owned_mdata(&val) };
        }
        None => {}
    }
    if !ctx.written.load(Ordering::Acquire) {
        ctx.write_ok_value(Value::Null);
    }
    ctx.take_response_bytes().unwrap_or_default()
}

/// 尝试在服务端读循环内联分派无中间件的 `@异步` `@eRPC方法`（零 `tokio::spawn`）。
pub fn try_dispatch_rpc_fast(
    client_handle: i32,
    peer_ip: &str,
    proto_ver: i32,
    msg_id: &str,
    payload: &[u8],
) -> FastRpcDispatch {
    if HAS_MIDDLEWARES.load(Ordering::Acquire) || !has_any_declarative_methods() {
        return FastRpcDispatch::Fallback;
    }
    let trimmed = payload
        .iter()
        .position(|b| !b.is_ascii_whitespace())
        .map(|i| &payload[i..])
        .unwrap_or(&[]);
    if !trimmed.starts_with(b"{") {
        return FastRpcDispatch::Fallback;
    }
    let Ok(Value::Object(mut obj)) = serde_json::from_slice::<Value>(trimmed) else {
        return FastRpcDispatch::Fallback;
    };
    let method_name = match obj.get("method").and_then(|v| v.as_str()) {
        Some(m) if !m.trim().is_empty() => m.trim().to_string(),
        _ => return FastRpcDispatch::Fallback,
    };
    let Some(entry) = lookup_rpc_method(&method_name) else {
        return FastRpcDispatch::Fallback;
    };
    if !entry.is_async {
        return FastRpcDispatch::Fallback;
    }
    let params_json = obj
        .remove("params")
        .unwrap_or_else(|| Value::Object(Default::default()));
    let ctx = Arc::new(RpcCtxInner::new(
        client_handle,
        peer_ip.to_string(),
        proto_ver,
        method_name,
        2,
        format!("{client_handle}:{msg_id}"),
        payload.to_vec(),
        params_json,
    ));
    let ctx_id = insert_rpc_ctx(Arc::clone(&ctx));
    let tid = match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
        (entry.thunk)(ctx_id)
    })) {
        Ok(t) => t,
        Err(_) => {
            remove_rpc_ctx(ctx_id);
            ctx.write_error(500, "RPC方法内部发生异常", false);
            return FastRpcDispatch::Done(ctx.take_response_bytes().unwrap_or_default());
        }
    };
    if tid <= 0 {
        remove_rpc_ctx(ctx_id);
        return FastRpcDispatch::Done(finalize_rpc_outcome(&ctx, None));
    }
    if let Some(avt) = unsafe { edk::host::async_vtable().as_ref() } {
        if unsafe { (avt.is_done)(tid) != 0 } {
            let outcome = consume_completed_task_sync(avt, tid);
            remove_rpc_ctx(ctx_id);
            return FastRpcDispatch::Done(finalize_rpc_outcome(&ctx, Some(outcome)));
        }
    }
    FastRpcDispatch::Pending { tid, ctx, ctx_id }
}

pub async fn finish_pending_rpc_fast(tid: i64, ctx: Arc<RpcCtxInner>, ctx_id: i64) -> Vec<u8> {
    let _guard = RpcCtxGuard(ctx_id);
    let outcome = await_krnln_task(tid).await;
    finalize_rpc_outcome(&ctx, Some(outcome))
}

/// 尝试将收到的请求载荷作为 JSON-RPC 信封分派给声明式 `@eRPC方法`。
/// 返回 `Some(reply_bytes)` 表示已由声明式 eRPC 处理完毕（无论成功或返回错误帧）；
/// 返回 `None` 表示非声明式 eRPC 载荷，应交回传统回调或 `@eRPC事件 消息`。
pub async fn try_dispatch_rpc_method(
    client_handle: i32,
    peer_ip: String,
    proto_ver: i32,
    req_code: String,
    payload: &[u8],
    has_legacy_cb: bool,
) -> Option<Vec<u8>> {
    if !has_any_declarative_methods() {
        return None;
    }
    // 快速预检：必须是 JSON 对象且包含字符串字段 "method"
    let trimmed = payload.iter().position(|b| !b.is_ascii_whitespace()).map(|i| &payload[i..]).unwrap_or(&[]);
    if !trimmed.starts_with(b"{") {
        return None;
    }
    let Ok(Value::Object(mut obj)) = serde_json::from_slice::<Value>(trimmed) else {
        return None;
    };
    let method_name = match obj.get("method").and_then(|v| v.as_str()) {
        Some(m) if !m.trim().is_empty() => m.trim().to_string(),
        _ => return None,
    };

    let Some(entry) = lookup_rpc_method(&method_name) else {
        if has_legacy_cb {
            return None;
        }
        let body = serde_json::to_vec(&json!({
            "ok": false,
            "code": 404,
            "error": format!("未找到RPC方法: {}", method_name),
            "trace": format!("RPC[{}]", method_name)
        }))
        .unwrap_or_default();
        return Some(body);
    };

    let params_json = obj
        .remove("params")
        .unwrap_or_else(|| Value::Object(Default::default()));

    let ctx = Arc::new(RpcCtxInner::new(
        client_handle,
        peer_ip,
        proto_ver,
        method_name.clone(),
        2,
        req_code,
        payload.to_vec(),
        params_json,
    ));
    let ctx_id = insert_rpc_ctx(Arc::clone(&ctx));
    let _guard = RpcCtxGuard(ctx_id);

    // 1. 顺序执行匹配的 @eRPC中间件
    let mws = matching_middlewares(&method_name);
    for mw in mws {
        match run_thunk(mw.thunk, mw.is_async, ctx_id).await {
            Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
                ctx.write_error_with_trace(code, &msg, &trace, true);
                break;
            }
            Some(AsyncTaskOutcome::Ok(val)) => {
                let base = val.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
                if base == SDT_BOOL && unsafe { val.value.bool_val } == 0 {
                    ctx.aborted.store(true, Ordering::Release);
                }
                unsafe { free_owned_mdata(&val) };
                if ctx.aborted.load(Ordering::Acquire) {
                    break;
                }
            }
            None => {
                if ctx.aborted.load(Ordering::Acquire) {
                    break;
                }
            }
        }
    }

    if ctx.aborted.load(Ordering::Acquire) {
        if !ctx.written.load(Ordering::Acquire) {
            ctx.write_error(403, "中间件拒绝访问", true);
        }
        return Some(ctx.take_response_bytes().unwrap_or_default());
    }

    // 2. 执行 @eRPC方法 本体
    match run_thunk(entry.thunk, entry.is_async, ctx_id).await {
        Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
            ctx.write_error_with_trace(code, &msg, &trace, false);
        }
        Some(AsyncTaskOutcome::Ok(val)) => {
            if !ctx.written.load(Ordering::Acquire) {
                ctx.write_return_mdata(&val as *const MDataInf, false);
            }
            unsafe { free_owned_mdata(&val) };
        }
        None => {}
    }

    if !ctx.written.load(Ordering::Acquire) {
        ctx.write_ok_value(Value::Null);
    }
    Some(ctx.take_response_bytes().unwrap_or_default())
}

/// 分派声明式 `@eRPC事件`（0=上线, 1=断开, 2=原始消息）。
/// 对 `event_kind == 2`，若事件子程序有返回值，则返回需要回写给客户端的原始字节。
pub async fn dispatch_rpc_events(
    event_kind: i32,
    client_handle: i32,
    peer_ip: String,
    proto_ver: i32,
    req_code: String,
    payload: Vec<u8>,
) -> Option<Vec<u8>> {
    let evs = matching_events(event_kind);
    if evs.is_empty() {
        return None;
    }
    let ctx = Arc::new(RpcCtxInner::new(
        client_handle,
        peer_ip,
        proto_ver,
        String::new(),
        event_kind,
        req_code,
        payload,
        Value::Object(Default::default()),
    ));
    let ctx_id = insert_rpc_ctx(Arc::clone(&ctx));
    let _guard = RpcCtxGuard(ctx_id);

    for ev in evs {
        match run_thunk(ev.thunk, ev.is_async, ctx_id).await {
            Some(AsyncTaskOutcome::Err(code, msg, trace)) => {
                if event_kind == 2 && !ctx.written.load(Ordering::Acquire) {
                    ctx.write_error_with_trace(code, &msg, &trace, false);
                }
            }
            Some(AsyncTaskOutcome::Ok(val)) => {
                if event_kind == 2 && !ctx.written.load(Ordering::Acquire) {
                    ctx.write_return_mdata(&val as *const MDataInf, true);
                }
                unsafe { free_owned_mdata(&val) };
            }
            None => {}
        }
    }

    if event_kind == 2 {
        ctx.take_response_bytes()
    } else {
        None
    }
}
