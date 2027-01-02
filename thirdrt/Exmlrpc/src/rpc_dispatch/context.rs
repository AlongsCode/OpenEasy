//! `RPC上下文`（`ERPCContext`）、分片活跃上下文表及对象槽位生命周期。

use core::ffi::{c_char, c_void};
use core::ptr;
use core::slice;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};

use edk::abi::*;
use serde_json::{json, Value};

use crate::runtime::extract_obj_slot;

use super::mdata::{mdata_to_json_value, mdata_to_raw_bytes};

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
        Self::new(
            0,
            String::new(),
            0,
            String::new(),
            -1,
            String::new(),
            Vec::new(),
            Value::Object(Default::default()),
        )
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
            Value::Bool(b) => {
                if *b {
                    "1".to_string()
                } else {
                    "0".to_string()
                }
            }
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
                    unsafe extern "C" fn sink(
                        data: *const c_char,
                        len: usize,
                        user: *mut c_void,
                    ) {
                        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                            if !data.is_null() && !user.is_null() && len > 0 {
                                let (out, bytes) = unsafe {
                                    (
                                        &mut *(user as *mut Vec<u8>),
                                        slice::from_raw_parts(data as *const u8, len),
                                    )
                                };
                                out.extend_from_slice(bytes);
                            }
                        }));
                    }
                    unsafe {
                        (jvt.stringify)(
                            h,
                            0,
                            Some(sink),
                            &mut buf as *mut Vec<u8> as *mut c_void,
                        );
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

pub(super) struct RpcCtxGuard(pub(super) i64);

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
