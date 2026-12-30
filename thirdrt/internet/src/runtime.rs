//! 全局 Tokio 运行时、EDK `MDataInf` 编组工具（含原生 `JSON` 强类型互通）、
//! Session 存储、SSE 流式响应通道、路由模板匹配，以及供编译器自动路由与 `@中间件` 使用的上下文注册表。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::borrow::Cow;
use std::collections::HashMap;
use std::net::SocketAddr;
use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::{Duration, Instant};

use bytes::Bytes;
use dashmap::DashMap;
use edk::abi::{
    DataType, JsonBox, JsonHandle, MDataInf, MDataValue, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE,
    SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64,
    SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT, SDT_SUB_PTR, SDT_TEXT, SDT_UINT16, SDT_UINT32,
    SDT_UINT64,
};
use http::{HeaderMap, Method, Uri};
use tokio::sync::{mpsc, oneshot};

// ============================================================================
// 1. Global Tokio Runtime & Rustls Ring CryptoProvider Initialization
// ============================================================================

pub fn tokio_rt() -> &'static tokio::runtime::Runtime {
    edk::tokio_rt::init_idempotent("enet-tokio", edk::tokio_rt::RuntimeProfile::IoServer)
}

pub fn ensure_rustls_provider() {
    edk::tokio_rt::ensure_rustls_ring_provider();
}

// ============================================================================
// 2. Safe MDataInf Readers / Writers & SDT_INT_PTR Object Slot Helpers
// ============================================================================

#[inline]
pub fn slot_from_arg(args: &[MDataInf], idx: usize) -> Option<MDataInf> {
    args.get(idx).copied()
}

/// 读取易语言对象隐藏成员槽（全部对象的首个隐藏成员均为 `SDT_INT_PTR`）。
pub unsafe fn get_self_slot_ptr(self_arg: &MDataInf) -> *mut *mut c_void {
    let base = self_arg.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return ptr::null_mut();
    }
    let p_obj = if (self_arg.dt_data_type & DT_IS_VAR) != 0 {
        let pp = self_arg.value.pp_compound_data;
        if pp.is_null() {
            return ptr::null_mut();
        }
        *pp
    } else {
        self_arg.value.compound_data
    };
    if p_obj.is_null() {
        return ptr::null_mut();
    }
    p_obj as *mut *mut c_void
}

pub unsafe fn set_arc_slot<T>(self_arg: &MDataInf, val: Arc<T>) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = Arc::into_raw(val) as *mut c_void;
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

pub unsafe fn drop_arc_slot<T>(self_arg: &MDataInf) {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return;
    }
    let old = *slot;
    *slot = ptr::null_mut();
    if !old.is_null() {
        drop(Arc::from_raw(old as *const T));
    }
}

/// 将 `Arc<T>` 封装为宿主堆分配的 `SDT_INT_PTR` 对象盒并写入同步返回值槽（`easycl` 自动负责拷贝与析构释放）。
pub fn write_arc_compound_ret<T>(ret: *mut MDataInf, type_id: DataType, val: Arc<T>) {
    if ret.is_null() {
        return;
    }
    let box_ptr = edk::host::alloc(size_of::<*mut c_void>()) as *mut *mut c_void;
    let mut out = MDataInf::zeroed();
    out.dt_data_type = type_id;
    if !box_ptr.is_null() {
        unsafe {
            ptr::write_unaligned(box_ptr, Arc::into_raw(val) as *mut c_void);
        }
        out.value.compound_data = box_ptr as *mut c_void;
    }
    unsafe { ptr::write_unaligned(ret, out) };
}

pub unsafe fn clone_arc_slot<T>(self_arg: &MDataInf) -> Option<Arc<T>> {
    let slot = get_self_slot_ptr(self_arg);
    if slot.is_null() {
        return None;
    }
    let raw = *slot;
    if raw.is_null() {
        return None;
    }
    Arc::increment_strong_count(raw as *const T);
    Some(Arc::from_raw(raw as *const T))
}

// OBJECT_COPY 在按位 memcpy 之后调用，*dst 是未持有的浅拷贝，不能先 drop。
pub unsafe fn copy_arc_slot<T>(dst_arg: &MDataInf, src_arg: &MDataInf) {
    let dst = get_self_slot_ptr(dst_arg);
    if dst.is_null() {
        return;
    }
    *dst = ptr::null_mut();
    if let Some(arc) = clone_arc_slot::<T>(src_arg) {
        *dst = Arc::into_raw(arc) as *mut c_void;
    }
}

pub fn ensure_arc_slot<T>(self_arg: &MDataInf, init: impl FnOnce() -> T) -> Arc<T> {
    if let Some(a) = unsafe { clone_arc_slot::<T>(self_arg) } {
        return a;
    }
    let fresh = Arc::new(init());
    unsafe { set_arc_slot(self_arg, Arc::clone(&fresh)) };
    fresh
}

/// Zero-allocation borrow of a `SDT_TEXT` argument's raw UTF-8/GBK byte slice.
#[inline]
pub fn read_text_bytes<'a>(args: &'a [MDataInf], idx: usize) -> &'a [u8] {
    let Some(a) = args.get(idx) else {
        return b"";
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_TEXT {
        return b"";
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_text.is_null() {
                ptr::null()
            } else {
                *a.value.pp_text as *const c_char
            }
        } else {
            a.value.text_ptr as *const c_char
        };
        if p.is_null() {
            b""
        } else {
            CStr::from_ptr(p).to_bytes()
        }
    }
}

pub fn read_text(args: &[MDataInf], idx: usize) -> String {
    let bytes = read_text_bytes(args, idx);
    if bytes.is_empty() {
        String::new()
    } else {
        String::from_utf8_lossy(bytes).into_owned()
    }
}

pub fn read_text_opt(args: &[MDataInf], idx: usize) -> Option<String> {
    let a = slot_from_arg(args, idx)?;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return None;
    }
    Some(read_text(args, idx))
}

pub fn read_bin(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = slot_from_arg(args, idx) else {
        return Vec::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base != SDT_BIN {
        return Vec::new();
    }
    unsafe {
        let p = if is_var {
            if a.value.pp_bin.is_null() {
                ptr::null()
            } else {
                *a.value.pp_bin as *const u8
            }
        } else {
            a.value.bin_ptr as *const u8
        };
        if p.is_null() {
            return Vec::new();
        }
        let len = *(p.add(4) as *const i32);
        if len <= 0 {
            Vec::new()
        } else {
            slice::from_raw_parts(p.add(8), len as usize).to_vec()
        }
    }
}

/// 请求体原始来源类型，用于未显式指定 `Content-Type` 时自动协商传输类型及表单编码。
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BodyKind {
    Empty,
    Text,
    Json,
    Binary,
}

/// Reads either `SDT_BIN` raw bytes, `SDT_TEXT` UTF-8 bytes, or `JSON_DATA_TYPE` JSON bytes,
/// along with its original `BodyKind`.
pub fn read_body_payload(args: &[MDataInf], idx: usize) -> (Vec<u8>, BodyKind) {
    let Some(a) = slot_from_arg(args, idx) else {
        return (Vec::new(), BodyKind::Empty);
    };
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    match base {
        SDT_NULL => (Vec::new(), BodyKind::Empty),
        SDT_BIN => {
            let b = read_bin(args, idx);
            if b.is_empty() {
                (b, BodyKind::Empty)
            } else {
                (b, BodyKind::Binary)
            }
        }
        JSON_DATA_TYPE => {
            let b = read_json_bytes(args, idx);
            if b.is_empty() {
                (b, BodyKind::Empty)
            } else {
                (b, BodyKind::Json)
            }
        }
        SDT_TEXT => {
            let b = read_text_bytes(args, idx).to_vec();
            if b.is_empty() {
                (b, BodyKind::Empty)
            } else {
                (b, BodyKind::Text)
            }
        }
        _ => (Vec::new(), BodyKind::Empty),
    }
}

/// 解析请求头输入：自动兼容标准多行文本（`Key: Value\r\n...`）与 JSON 对象（`{"Key":"Value"}`）。
pub fn parse_header_pairs(extra_headers: &str) -> Vec<(String, String)> {
    let trimmed = extra_headers.trim();
    if trimmed.is_empty() {
        return Vec::new();
    }
    if trimmed.starts_with('{') {
        if let Ok(serde_json::Value::Object(map)) = serde_json::from_str::<serde_json::Value>(trimmed)
        {
            let mut out = Vec::with_capacity(map.len());
            for (k, v) in map {
                let key = k.trim();
                if key.is_empty() {
                    continue;
                }
                let val = match v {
                    serde_json::Value::Null => continue,
                    serde_json::Value::String(s) => s,
                    serde_json::Value::Bool(b) => if b { "true".to_string() } else { "false".to_string() },
                    serde_json::Value::Number(n) => n.to_string(),
                    other => other.to_string(),
                };
                out.push((key.to_string(), val));
            }
            return out;
        }
    }
    let mut out = Vec::new();
    for line in trimmed.lines() {
        let l = line.trim();
        if l.is_empty() {
            continue;
        }
        if let Some((k, v)) = l.split_once(':') {
            let key = k.trim();
            if !key.is_empty() {
                out.push((key.to_string(), v.trim().to_string()));
            }
        }
    }
    out
}

/// 将 JSON 对象字节流按 `application/x-www-form-urlencoded` 规则编码为 `k=v&...` 表单字节流。
/// 非 JSON 对象时返回 `None`（调用方保留原始字节流）。
pub fn encode_json_to_form_urlencoded(json_bytes: &[u8]) -> Option<Vec<u8>> {
    let trimmed = std::str::from_utf8(json_bytes).ok()?.trim();
    if !trimmed.starts_with('{') {
        return None;
    }
    let serde_json::Value::Object(map) = serde_json::from_str::<serde_json::Value>(trimmed).ok()?
    else {
        return None;
    };
    let mut out = String::with_capacity(trimmed.len());
    let mut push_pair = |k: &str, v: &str| {
        if !out.is_empty() {
            out.push('&');
        }
        out.push_str(&urlencoding::encode(k));
        out.push('=');
        out.push_str(&urlencoding::encode(v));
    };
    for (k, v) in map {
        match v {
            serde_json::Value::Null => {}
            serde_json::Value::String(s) => push_pair(&k, &s),
            serde_json::Value::Bool(b) => push_pair(&k, if b { "true" } else { "false" }),
            serde_json::Value::Number(n) => push_pair(&k, &n.to_string()),
            serde_json::Value::Array(arr) => {
                for item in arr {
                    match item {
                        serde_json::Value::Null => {}
                        serde_json::Value::String(s) => push_pair(&k, &s),
                        serde_json::Value::Bool(b) => {
                            push_pair(&k, if b { "true" } else { "false" })
                        }
                        serde_json::Value::Number(n) => push_pair(&k, &n.to_string()),
                        other => push_pair(&k, &other.to_string()),
                    }
                }
            }
            other => push_pair(&k, &other.to_string()),
        }
    }
    Some(out.into_bytes())
}

/// Reads either `SDT_BIN` raw bytes, `SDT_TEXT` UTF-8 bytes, or `JSON_DATA_TYPE` JSON bytes.
pub fn read_bytes_any(args: &[MDataInf], idx: usize) -> Vec<u8> {
    read_body_payload(args, idx).0
}

/// Reads either a core-library `JSON` handle (`0x00010034`) or a UTF-8 `SDT_TEXT` JSON string directly into UTF-8 bytes.
pub fn read_json_bytes(args: &[MDataInf], idx: usize) -> Vec<u8> {
    let Some(a) = slot_from_arg(args, idx) else {
        return Vec::new();
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_TEXT {
        return read_text_bytes(args, idx).to_vec();
    }
    if base == JSON_DATA_TYPE {
        if let Some(jvt) = unsafe { edk::host::json_vtable().as_ref() } {
            let h = unsafe {
                if is_var
                    && !a.value.pp_compound_data.is_null()
                    && !(*a.value.pp_compound_data).is_null()
                {
                    (*((*a.value.pp_compound_data) as *const JsonBox)).handle
                } else if !a.value.compound_data.is_null() {
                    (*(a.value.compound_data as *const JsonBox)).handle
                } else {
                    ptr::null_mut()
                }
            };
            if !h.is_null() {
                let mut buf = Vec::<u8>::with_capacity(128);
                unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
                    if !data.is_null() && !user.is_null() && len > 0 {
                        let out = &mut *(user as *mut Vec<u8>);
                        out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
                    }
                }
                unsafe {
                    (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
                }
                return buf;
            }
        }
    }
    Vec::new()
}

/// Reads either a core-library `JSON` handle (`0x00010034`) or a UTF-8 `SDT_TEXT` JSON string.
pub fn read_json_text(args: &[MDataInf], idx: usize) -> String {
    let bytes = read_json_bytes(args, idx);
    if bytes.is_empty() {
        String::new()
    } else {
        String::from_utf8(bytes).unwrap_or_else(|e| String::from_utf8_lossy(e.as_bytes()).into_owned())
    }
}

pub fn read_i32(args: &[MDataInf], idx: usize, default: i32) -> i32 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_INT | SDT_BOOL => {
                if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int
                } else {
                    a.value.int_val
                }
            }
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64 as i32
                } else {
                    a.value.int64_val as i32
                }
            }
            SDT_SHORT => {
                if is_var && !a.value.p_short.is_null() {
                    *a.value.p_short as i32
                } else {
                    a.value.short_val as i32
                }
            }
            SDT_BYTE => {
                if is_var && !a.value.p_byte.is_null() {
                    *a.value.p_byte as i32
                } else {
                    a.value.byte_val as i32
                }
            }
            SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    *a.value.p_uint as i32
                } else {
                    a.value.uint_val as i32
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    *a.value.p_intptr as i32
                } else {
                    a.value.intptr_val as i32
                }
            }
            _ => default,
        }
    }
}

pub fn read_i64(args: &[MDataInf], idx: usize, default: i64) -> i64 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_INT64 => {
                if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64
                } else {
                    a.value.int64_val
                }
            }
            SDT_UINT64 => {
                if is_var && !a.value.p_uint64.is_null() {
                    *a.value.p_uint64 as i64
                } else {
                    a.value.uint64_val as i64
                }
            }
            SDT_INT => {
                if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int as i64
                } else {
                    a.value.int_val as i64
                }
            }
            SDT_INT_PTR | SDT_PTR | SDT_SUB_PTR => {
                if is_var && !a.value.p_intptr.is_null() {
                    *a.value.p_intptr as i64
                } else {
                    a.value.intptr_val as i64
                }
            }
            _ => default,
        }
    }
}

pub fn read_f64(args: &[MDataInf], idx: usize, default: f64) -> f64 {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => default,
            SDT_DOUBLE | SDT_DATE_TIME => {
                if is_var && !a.value.p_double.is_null() {
                    *a.value.p_double
                } else {
                    a.value.double_val
                }
            }
            SDT_FLOAT => {
                (if is_var && !a.value.p_float.is_null() {
                    *a.value.p_float
                } else {
                    a.value.float_val
                }) as f64
            }
            SDT_INT => {
                (if is_var && !a.value.p_int.is_null() {
                    *a.value.p_int
                } else {
                    a.value.int_val
                }) as f64
            }
            SDT_INT64 => {
                (if is_var && !a.value.p_int64.is_null() {
                    *a.value.p_int64
                } else {
                    a.value.int64_val
                }) as f64
            }
            _ => default,
        }
    }
}

pub fn read_bool(args: &[MDataInf], idx: usize, default: bool) -> bool {
    let Some(a) = slot_from_arg(args, idx) else {
        return default;
    };
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    if base == SDT_NULL {
        return default;
    }
    read_i32(args, idx, if default { 1 } else { 0 }) != 0
}

pub fn read_ptr_usize(args: &[MDataInf], idx: usize) -> usize {
    let Some(a) = slot_from_arg(args, idx) else {
        return 0;
    };
    let is_var = (a.dt_data_type & DT_IS_VAR) != 0;
    let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
    unsafe {
        match base {
            SDT_NULL => 0,
            SDT_SUB_PTR | SDT_PTR | SDT_INT_PTR => {
                if is_var && !a.value.p_uintptr.is_null() {
                    *a.value.p_uintptr
                } else {
                    a.value.uintptr_val
                }
            }
            SDT_INT64 | SDT_UINT64 => {
                if is_var && !a.value.p_uint64.is_null() {
                    *a.value.p_uint64 as usize
                } else {
                    a.value.uint64_val as usize
                }
            }
            SDT_INT | SDT_UINT32 => {
                if is_var && !a.value.p_uint.is_null() {
                    *a.value.p_uint as usize
                } else {
                    a.value.uint_val as usize
                }
            }
            _ => a.value.uintptr_val,
        }
    }
}

pub fn write_bool(ret: *mut MDataInf, v: bool) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_BOOL;
        (*ret).value.bool_val = if v { 1 } else { 0 };
    }
}

pub fn write_i32(ret: *mut MDataInf, v: i32) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_INT;
        (*ret).value.int_val = v;
    }
}

pub fn write_i64(ret: *mut MDataInf, v: i64) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_INT64;
        (*ret).value.int64_val = v;
    }
}

pub fn write_f64(ret: *mut MDataInf, v: f64) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_DOUBLE;
        (*ret).value.double_val = v;
    }
}

pub fn write_intptr(ret: *mut MDataInf, v: isize) {
    if ret.is_null() {
        return;
    }
    unsafe {
        (*ret).dt_data_type = SDT_INT_PTR;
        (*ret).value.intptr_val = v;
    }
}

pub fn write_text(ret: *mut MDataInf, s: &str) {
    if ret.is_null() {
        return;
    }
    let p = edk::host::clone_text(s);
    unsafe {
        (*ret).dt_data_type = SDT_TEXT;
        (*ret).value.text_ptr = p;
    }
}

pub fn write_bin(ret: *mut MDataInf, data: &[u8]) {
    if ret.is_null() {
        return;
    }
    let p = edk::host::clone_bin(data);
    unsafe {
        (*ret).dt_data_type = SDT_BIN;
        (*ret).value.bin_ptr = p;
    }
}

/// Constructs a host-allocated core-library `JSON` (`0x00010034`) box from raw UTF-8 JSON bytes
/// via `edk::host::json_vtable()` (zero intermediate `String` allocation).
pub fn write_json_from_bytes(ret: *mut MDataInf, json_bytes: &[u8]) {
    if ret.is_null() {
        return;
    }
    unsafe {
        let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
        let mut val = MDataValue::zeroed();
        if !box_ptr.is_null() {
            *box_ptr = ptr::null_mut();
            if let Some(jvt) = edk::host::json_vtable().as_ref() {
                if !json_bytes.is_empty() {
                    let ok = (jvt.parse)(
                        box_ptr,
                        json_bytes.as_ptr() as *const c_char,
                        json_bytes.len(),
                        None,
                        ptr::null_mut(),
                    );
                    if ok == 0 && (*box_ptr).is_null() {
                        *box_ptr = (jvt.create_null)();
                    }
                } else {
                    *box_ptr = (jvt.create_null)();
                }
            }
            val.compound_data = box_ptr as *mut c_void;
        }
        let out = MDataInf {
            value: val,
            dt_data_type: JSON_DATA_TYPE,
        };
        ptr::write_unaligned(ret, out);
    }
}

/// Constructs a host-allocated core-library `JSON` (`0x00010034`) box from a JSON string
/// via `edk::host::json_vtable()`. Returns null JSON box if parsing fails or vtable unavailable.
pub fn write_json_from_str(ret: *mut MDataInf, json_text: &str) {
    write_json_from_bytes(ret, json_text.as_bytes());
}

#[derive(Debug)]
struct InsecureCertVerifier;

impl rustls::client::danger::ServerCertVerifier for InsecureCertVerifier {
    fn verify_server_cert(
        &self,
        _end_entity: &rustls::pki_types::CertificateDer<'_>,
        _intermediates: &[rustls::pki_types::CertificateDer<'_>],
        _server_name: &rustls::pki_types::ServerName<'_>,
        _ocsp_response: &[u8],
        _now: rustls::pki_types::UnixTime,
    ) -> Result<rustls::client::danger::ServerCertVerified, rustls::Error> {
        Ok(rustls::client::danger::ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn verify_tls13_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
        #[allow(deprecated)]
        rustls::crypto::ring::default_provider()
            .signature_verification_algorithms
            .supported_schemes()
    }
}

pub fn build_tls_client_config(insecure: bool) -> Arc<rustls::ClientConfig> {
    ensure_rustls_provider();
    if insecure {
        static INSECURE: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
        return Arc::clone(INSECURE.get_or_init(|| {
            Arc::new(
                rustls::ClientConfig::builder()
                    .dangerous()
                    .with_custom_certificate_verifier(Arc::new(InsecureCertVerifier))
                    .with_no_client_auth(),
            )
        }));
    }
    static SECURE: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
    Arc::clone(SECURE.get_or_init(|| {
        let mut roots = rustls::RootCertStore::empty();
        roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        Arc::new(
            rustls::ClientConfig::builder()
                .with_root_certificates(roots)
                .with_no_client_auth(),
        )
    }))
}

pub unsafe fn complete_async_error(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    code: i32,
    msg: &str,
    src: &str,
) {
    let code_norm = if code == 0 { -1 } else { code };
    if (avt.struct_size as usize) >= size_of::<edk::abi::AsyncVTable>() {
        (avt.complete_error_trace)(
            tid,
            code_norm,
            msg.as_ptr(),
            msg.len(),
            src.as_ptr(),
            src.len(),
            src.as_ptr(),
            src.len(),
        );
    } else {
        (avt.complete_error)(
            tid,
            code_norm,
            msg.as_ptr(),
            msg.len(),
            src.as_ptr(),
            src.len(),
        );
    }
}

pub unsafe fn complete_async_ok_void(avt: &edk::abi::AsyncVTable, tid: i64) {
    let out = MDataInf::zeroed();
    (avt.complete_mdata)(tid, &out);
}

pub unsafe fn complete_async_ok_json(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    val: &serde_json::Value,
) {
    let json_text = serde_json::to_string(val).unwrap_or_else(|_| "null".to_string());
    if let Some(jvt) = edk::host::json_vtable().as_ref() {
        let mut h: *mut JsonHandle = ptr::null_mut();
        let bytes = json_text.as_bytes();
        let _ = (jvt.parse)(
            &mut h as *mut *mut JsonHandle,
            bytes.as_ptr() as *const c_char,
            bytes.len(),
            None,
            ptr::null_mut(),
        );
        if h.is_null() {
            h = (jvt.create_null)();
        }
        let jb = JsonBox { handle: h };
        let mut out = MDataInf::zeroed();
        out.dt_data_type = JSON_DATA_TYPE;
        out.value.compound_data = &jb as *const JsonBox as *mut c_void;
        (avt.complete_mdata)(tid, &out);
        if !h.is_null() {
            (jvt.release)(h);
        }
    } else {
        let b = json_text.as_bytes();
        (avt.complete_text_utf8)(tid, b.as_ptr(), b.len());
    }
}

// ============================================================================
// 3. URL Decoding, Query/Cookie Parsing, Route Template Matching, JSON Escape
// ============================================================================

pub fn percent_decode(s: &str) -> String {
    let bytes = s.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        match bytes[i] {
            b'+' => {
                out.push(b' ');
                i += 1;
            }
            b'%' if i + 2 < bytes.len() => {
                if let (Some(h), Some(l)) = (hex_val(bytes[i + 1]), hex_val(bytes[i + 2])) {
                    out.push((h << 4) | l);
                    i += 3;
                } else {
                    out.push(b'%');
                    i += 1;
                }
            }
            b => {
                out.push(b);
                i += 1;
            }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[inline]
fn hex_val(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

pub fn parse_query_string(raw: &str) -> HashMap<String, String> {
    let mut map = HashMap::new();
    for pair in raw.split('&') {
        if pair.is_empty() {
            continue;
        }
        if let Some((k, v)) = pair.split_once('=') {
            map.insert(percent_decode(k), percent_decode(v));
        } else {
            map.insert(percent_decode(pair), String::new());
        }
    }
    map
}

pub fn parse_cookies(header_val: &str) -> HashMap<String, String> {
    let mut map = HashMap::new();
    for part in header_val.split(';') {
        let trimmed = part.trim();
        if let Some((k, v)) = trimmed.split_once('=') {
            map.insert(k.trim().to_string(), v.trim().to_string());
        }
    }
    map
}

pub fn json_escape(s: &str) -> String {
    serde_json::to_string(s).unwrap_or_else(|_| "\"\"".to_string())
}

/// 匹配路径模板（支持 `:name` 路径参数、`{name}` 占位符与 `*` 通配符）。
pub fn match_route_pattern(pattern: &str, path: &str) -> Option<HashMap<String, String>> {
    let pat_segs: Vec<&str> = pattern.split('/').filter(|s| !s.is_empty()).collect();
    let path_segs: Vec<&str> = path.split('/').filter(|s| !s.is_empty()).collect();

    let mut params = HashMap::new();
    let mut pi = 0usize;
    let mut si = 0usize;

    while pi < pat_segs.len() {
        let p = pat_segs[pi];
        if p == "*" || p == "**" || p.starts_with('*') {
            let rest = path_segs[si..].join("/");
            let key = p.trim_start_matches('*');
            params.insert(
                if key.is_empty() { "*".to_string() } else { key.to_string() },
                percent_decode(&rest),
            );
            return Some(params);
        }
        if si >= path_segs.len() {
            return None;
        }
        if let Some(name) = p.strip_prefix(':') {
            params.insert(name.to_string(), percent_decode(path_segs[si]));
        } else if p.starts_with('{') && p.ends_with('}') && p.len() > 2 {
            params.insert(p[1..p.len() - 1].to_string(), percent_decode(path_segs[si]));
        } else if p != path_segs[si] {
            return None;
        }
        pi += 1;
        si += 1;
    }

    if si == path_segs.len() {
        Some(params)
    } else {
        None
    }
}

// ============================================================================
// 4. Built-in Server Session Store (DashMap + TTL)
// ============================================================================

#[derive(Debug, Clone)]
pub struct SessionRecord {
    pub data: HashMap<String, String>,
    pub expires_at: Instant,
}

#[derive(Debug, Clone)]
pub struct RedisSessionBackend {
    pub client: Arc<crate::redis_store::RedisClient>,
    pub key_prefix: String,
    pub default_ttl_secs: u64,
}

#[derive(Debug, Default)]
pub struct SessionStore {
    sessions: DashMap<String, SessionRecord>,
    redis: RwLock<Option<RedisSessionBackend>>,
}

impl SessionStore {
    pub fn new() -> Self {
        Self {
            sessions: DashMap::new(),
            redis: RwLock::new(None),
        }
    }

    pub fn set_redis_backend(&self, backend: Option<RedisSessionBackend>) {
        *self.redis.write().unwrap_or_else(|e| e.into_inner()) = backend;
    }

    fn redis_backend(&self) -> Option<RedisSessionBackend> {
        self.redis.read().unwrap_or_else(|e| e.into_inner()).clone()
    }

    fn get_local(&self, sid: &str, key: &str, ttl_secs: u64) -> Option<String> {
        let now = Instant::now();
        if let Some(mut rec) = self.sessions.get_mut(sid) {
            if now >= rec.expires_at {
                drop(rec);
                self.sessions.remove(sid);
                return None;
            }
            let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
            rec.expires_at = now + Duration::from_secs(eff_ttl);
            return rec.data.get(key).cloned();
        }
        None
    }

    fn set_local(&self, sid: &str, key: &str, val: &str, ttl_secs: u64) {
        let now = Instant::now();
        let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
        let exp = now + Duration::from_secs(eff_ttl);
        let mut entry = self.sessions.entry(sid.to_string()).or_insert_with(|| SessionRecord {
            data: HashMap::new(),
            expires_at: exp,
        });
        if now >= entry.expires_at {
            entry.data.clear();
        }
        entry.expires_at = exp;
        entry.data.insert(key.to_string(), val.to_string());
    }

    fn sync_local_map(&self, sid: &str, data: HashMap<String, String>, ttl_secs: u64) {
        let eff_ttl = if ttl_secs == 0 { 3600 } else { ttl_secs };
        let exp = Instant::now() + Duration::from_secs(eff_ttl);
        self.sessions
            .insert(sid.to_string(), SessionRecord { data, expires_at: exp });
    }

    fn remove_key_local(&self, sid: &str, key: &str) -> bool {
        if let Some(mut rec) = self.sessions.get_mut(sid) {
            rec.data.remove(key).is_some()
        } else {
            false
        }
    }

    fn destroy_local(&self, sid: &str) -> bool {
        self.sessions.remove(sid).is_some()
    }

    pub fn get(&self, sid: &str, key: &str, ttl_secs: u64) -> Option<String> {
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let eff_ttl = if ttl_secs == 0 {
                rb.default_ttl_secs.max(1)
            } else {
                ttl_secs
            };
            let client = Arc::clone(&rb.client);
            let res = crate::redis_store::run_async_blocking(async move { client.get(&rkey).await });
            match res {
                Ok(Some(json_str)) => {
                    if let Ok(map) = serde_json::from_str::<HashMap<String, String>>(&json_str) {
                        let val = map.get(key).cloned();
                        self.sync_local_map(sid, map, eff_ttl);
                        return val;
                    }
                    return None;
                }
                Ok(None) => return None,
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] GET failed, falling back to local DashMap: {err}"
                    );
                }
            }
        }
        self.get_local(sid, key, ttl_secs)
    }

    pub fn set(&self, sid: &str, key: &str, val: &str, ttl_secs: u64) {
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let eff_ttl = if ttl_secs == 0 {
                rb.default_ttl_secs.max(1)
            } else {
                ttl_secs
            };
            let client = Arc::clone(&rb.client);
            let k = key.to_string();
            let v = val.to_string();
            let res = crate::redis_store::run_async_blocking(async move {
                let mut map = match client.get(&rkey).await? {
                    Some(json_str) => serde_json::from_str::<HashMap<String, String>>(&json_str)
                        .unwrap_or_default(),
                    None => HashMap::new(),
                };
                map.insert(k, v);
                let payload = serde_json::to_string(&map).unwrap_or_else(|_| "{}".to_string());
                client.setex(&rkey, eff_ttl, &payload).await?;
                Ok::<HashMap<String, String>, crate::redis_store::RedisError>(map)
            });
            match res {
                Ok(map) => {
                    self.sync_local_map(sid, map, eff_ttl);
                    return;
                }
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] SETEX failed, falling back to local DashMap: {err}"
                    );
                }
            }
        }
        self.set_local(sid, key, val, ttl_secs);
    }

    pub fn remove_key(&self, sid: &str, key: &str) -> bool {
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let eff_ttl = rb.default_ttl_secs.max(1);
            let client = Arc::clone(&rb.client);
            let k = key.to_string();
            let res = crate::redis_store::run_async_blocking(async move {
                let Some(json_str) = client.get(&rkey).await? else {
                    return Ok::<
                        (bool, Option<HashMap<String, String>>),
                        crate::redis_store::RedisError,
                    >((false, None));
                };
                let mut map = serde_json::from_str::<HashMap<String, String>>(&json_str)
                    .unwrap_or_default();
                let removed = map.remove(&k).is_some();
                if removed {
                    let payload = serde_json::to_string(&map).unwrap_or_else(|_| "{}".to_string());
                    client.setex(&rkey, eff_ttl, &payload).await?;
                }
                Ok((removed, Some(map)))
            });
            match res {
                Ok((removed, maybe_map)) => {
                    if let Some(map) = maybe_map {
                        self.sync_local_map(sid, map, eff_ttl);
                    } else {
                        self.remove_key_local(sid, key);
                    }
                    return removed;
                }
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] remove_key failed, falling back to local DashMap: {err}"
                    );
                }
            }
        }
        self.remove_key_local(sid, key)
    }

    pub fn destroy(&self, sid: &str) -> bool {
        let local_removed = self.destroy_local(sid);
        if let Some(rb) = self.redis_backend() {
            let rkey = format!("{}{}", rb.key_prefix, sid);
            let client = Arc::clone(&rb.client);
            let res =
                crate::redis_store::run_async_blocking(async move { client.del(&rkey).await });
            match res {
                Ok(n) => return n > 0 || local_removed,
                Err(err) => {
                    eprintln!(
                        "[internet][redis-session] DEL failed, local DashMap cleared: {err}"
                    );
                }
            }
        }
        local_removed
    }
}

// ============================================================================
// 5. Shared HTTP Request / Response Structures & Auto-Route/Middleware Registry
// ============================================================================

#[derive(Debug, Clone)]
pub struct UploadedFile {
    pub field_name: String,
    pub file_name: String,
    pub content_type: String,
    pub data: Vec<u8>,
}

#[derive(Debug)]
pub struct HttpRequestInner {
    pub method: Method,
    pub uri: Uri,
    pub version: &'static str,
    pub path_params: HashMap<String, String>,
    pub query_params: HashMap<String, String>,
    pub form_params: HashMap<String, String>,
    pub files: Vec<UploadedFile>,
    pub headers: HeaderMap,
    pub cookies_cache: OnceLock<HashMap<String, String>>,
    pub body: Vec<u8>,
    pub peer_addr: Option<SocketAddr>,
    pub attrs: RwLock<HashMap<String, String>>,
    // Session wiring (populated when HttpServer.EnableSession is active)
    pub session_store: Option<Arc<SessionStore>>,
    pub session_cookie_name: Cow<'static, str>,
    pub session_ttl_secs: u64,
    pub session_id: RwLock<String>,
    pub session_created: AtomicBool,
    pub session_destroyed: AtomicBool,
}

impl Default for HttpRequestInner {
    fn default() -> Self {
        Self {
            method: Method::GET,
            uri: Uri::from_static("/"),
            version: "HTTP/1.1",
            path_params: HashMap::new(),
            query_params: HashMap::new(),
            form_params: HashMap::new(),
            files: Vec::new(),
            headers: HeaderMap::new(),
            cookies_cache: OnceLock::new(),
            body: Vec::new(),
            peer_addr: None,
            attrs: RwLock::new(HashMap::new()),
            session_store: None,
            session_cookie_name: Cow::Borrowed("ESESSIONID"),
            session_ttl_secs: 3600,
            session_id: RwLock::new(String::new()),
            session_created: AtomicBool::new(false),
            session_destroyed: AtomicBool::new(false),
        }
    }
}

impl HttpRequestInner {
    #[inline]
    pub fn method_str(&self) -> &str {
        self.method.as_str()
    }

    #[inline]
    pub fn path(&self) -> &str {
        self.uri.path()
    }

    #[inline]
    pub fn raw_query(&self) -> &str {
        self.uri.query().unwrap_or("")
    }

    #[inline]
    pub fn header_str(&self, name: &str) -> Option<&str> {
        self.headers.get(name).and_then(|v| v.to_str().ok())
    }

    pub fn cookies_map(&self) -> &HashMap<String, String> {
        self.cookies_cache.get_or_init(|| {
            let mut merged = HashMap::new();
            for v in self.headers.get_all(http::header::COOKIE) {
                if let Ok(s) = v.to_str() {
                    for (k, val) in parse_cookies(s) {
                        merged.insert(k, val);
                    }
                }
            }
            merged
        })
    }

    #[inline]
    pub fn get_cookie(&self, name: &str) -> Option<String> {
        if !self.headers.contains_key(http::header::COOKIE) {
            return None;
        }
        self.cookies_map().get(name).cloned()
    }

    pub fn remote_addr_string(&self) -> String {
        self.peer_addr.map(|p| p.to_string()).unwrap_or_default()
    }

    pub fn get_param_auto(&self, name: &str) -> Option<String> {
        if let Some(v) = self.path_params.get(name) {
            return Some(v.clone());
        }
        if let Some(v) = self.query_params.get(name) {
            return Some(v.clone());
        }
        if let Some(v) = self.form_params.get(name) {
            return Some(v.clone());
        }
        None
    }

    pub fn get_header(&self, name: &str) -> String {
        let mut iter = self.headers.get_all(name).iter().filter_map(|v| v.to_str().ok());
        let Some(first) = iter.next() else {
            return String::new();
        };
        let mut out = first.to_string();
        for next in iter {
            out.push_str(", ");
            out.push_str(next);
        }
        out
    }

    pub fn client_ip(&self) -> String {
        if let Some(xff) = self.header_str("x-forwarded-for") {
            if let Some(first) = xff.split(',').next().map(|s| s.trim()).filter(|s| !s.is_empty()) {
                return first.to_string();
            }
        }
        if let Some(xri) = self.header_str("x-real-ip") {
            let trimmed = xri.trim();
            if !trimmed.is_empty() {
                return trimmed.to_string();
            }
        }
        self.peer_addr.map(|sa| sa.ip().to_string()).unwrap_or_default()
    }

    pub fn all_params_json(&self) -> String {
        let mut merged = serde_json::Map::new();
        for (k, v) in &self.form_params {
            merged.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        for (k, v) in &self.query_params {
            merged.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        for (k, v) in &self.path_params {
            merged.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
        serde_json::Value::Object(merged).to_string()
    }

    pub fn all_headers_json(&self) -> String {
        let mut obj = serde_json::Map::new();
        for (k, v) in &self.headers {
            if let Ok(s) = v.to_str() {
                let key = k.as_str().to_string();
                match obj.get_mut(&key) {
                    Some(serde_json::Value::String(existing)) => {
                        existing.push_str(", ");
                        existing.push_str(s);
                    }
                    _ => {
                        obj.insert(key, serde_json::Value::String(s.to_string()));
                    }
                }
            }
        }
        serde_json::Value::Object(obj).to_string()
    }

    pub fn find_upload_file_by_key_or_index(&self, args: &[MDataInf], idx: usize) -> Option<&UploadedFile> {
        let a = slot_from_arg(args, idx)?;
        let base = a.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
        if base == SDT_TEXT {
            let field = read_text(args, idx);
            if let Some(f) = self.files.iter().find(|f| f.field_name == field) {
                return Some(f);
            }
            if let Ok(i) = field.trim().parse::<usize>() {
                if i >= 1 {
                    return self.files.get(i - 1);
                }
            }
            None
        } else {
            let one_based = read_i32(args, idx, 1);
            if one_based >= 1 {
                self.files.get((one_based - 1) as usize)
            } else {
                None
            }
        }
    }

    pub fn ensure_session_id(&self) -> String {
        {
            let cur = self.session_id.read().unwrap_or_else(|e| e.into_inner());
            if !cur.is_empty() {
                return cur.clone();
            }
        }
        let mut cur = self.session_id.write().unwrap_or_else(|e| e.into_inner());
        if cur.is_empty() {
            if let Some(existing) = self.get_cookie(self.session_cookie_name.as_ref()) {
                if !existing.is_empty() {
                    *cur = existing.clone();
                    return existing;
                }
            }
            let fresh = uuid::Uuid::new_v4().simple().to_string();
            *cur = fresh;
            self.session_created.store(true, Ordering::Release);
        }
        cur.clone()
    }

    pub fn get_session(&self, key: &str) -> Option<String> {
        let store = self.session_store.as_ref()?;
        let sid = {
            let cur = self.session_id.read().unwrap_or_else(|e| e.into_inner());
            if !cur.is_empty() {
                cur.clone()
            } else {
                self.get_cookie(self.session_cookie_name.as_ref()).unwrap_or_default()
            }
        };
        if sid.is_empty() {
            return None;
        }
        store.get(&sid, key, self.session_ttl_secs)
    }

    pub fn set_session(&self, key: &str, val: &str) -> bool {
        let Some(store) = self.session_store.as_ref() else {
            return false;
        };
        let sid = self.ensure_session_id();
        self.session_destroyed.store(false, Ordering::Release);
        store.set(&sid, key, val, self.session_ttl_secs);
        true
    }

    pub fn remove_session_key(&self, key: &str) -> bool {
        let Some(store) = self.session_store.as_ref() else {
            return false;
        };
        let sid = self.ensure_session_id();
        store.remove_key(&sid, key)
    }

    pub fn destroy_session(&self) -> bool {
        let Some(store) = self.session_store.as_ref() else {
            return false;
        };
        let sid = self.ensure_session_id();
        self.session_destroyed.store(true, Ordering::Release);
        store.destroy(&sid)
    }
}

#[derive(Debug, Clone)]
pub struct FileResponseSpec {
    pub path: String,
    pub download_name: String,
}

#[derive(Debug)]
pub struct HttpResponseState {
    pub status: u16,
    pub headers: Vec<(Cow<'static, str>, Cow<'static, str>)>,
    pub body: Vec<u8>,
    pub written: bool,
    pub aborted: bool,
    pub file_response: Option<FileResponseSpec>,
    pub code_key: Cow<'static, str>,
    pub msg_key: Cow<'static, str>,
    pub data_key: Cow<'static, str>,
}

impl Default for HttpResponseState {
    fn default() -> Self {
        Self {
            status: 200,
            headers: Vec::new(),
            body: Vec::new(),
            written: false,
            aborted: false,
            file_response: None,
            code_key: Cow::Borrowed("code"),
            msg_key: Cow::Borrowed("msg"),
            data_key: Cow::Borrowed("data"),
        }
    }
}

pub struct SseStreamInit {
    pub status: u16,
    pub headers: Vec<(Cow<'static, str>, Cow<'static, str>)>,
    pub rx: mpsc::UnboundedReceiver<Bytes>,
}

#[derive(Default)]
struct SseInner {
    init_tx: Option<oneshot::Sender<SseStreamInit>>,
    pending_init: Option<SseStreamInit>,
    tx: Option<mpsc::UnboundedSender<Bytes>>,
}

pub struct HttpResponseInner {
    pub state: Mutex<HttpResponseState>,
    sse: Mutex<SseInner>,
    pub sse_started: AtomicBool,
}

#[inline]
fn static_content_type_cow(ct: &str) -> Cow<'static, str> {
    match ct {
        "" => Cow::Borrowed("text/plain; charset=utf-8"),
        "text/plain" => Cow::Borrowed("text/plain"),
        "text/plain; charset=utf-8" => Cow::Borrowed("text/plain; charset=utf-8"),
        "application/json" => Cow::Borrowed("application/json"),
        "application/json; charset=utf-8" => Cow::Borrowed("application/json; charset=utf-8"),
        "text/html" => Cow::Borrowed("text/html"),
        "text/html; charset=utf-8" => Cow::Borrowed("text/html; charset=utf-8"),
        "application/octet-stream" => Cow::Borrowed("application/octet-stream"),
        other => Cow::Owned(other.to_string()),
    }
}

impl HttpResponseInner {
    pub fn new(code_key: &str, msg_key: &str, data_key: &str) -> Self {
        Self {
            state: Mutex::new(HttpResponseState {
                code_key: Cow::Owned(code_key.to_string()),
                msg_key: Cow::Owned(msg_key.to_string()),
                data_key: Cow::Owned(data_key.to_string()),
                ..HttpResponseState::default()
            }),
            sse: Mutex::new(SseInner::default()),
            sse_started: AtomicBool::new(false),
        }
    }

    pub fn new_default_keys() -> Self {
        Self {
            state: Mutex::new(HttpResponseState::default()),
            sse: Mutex::new(SseInner::default()),
            sse_started: AtomicBool::new(false),
        }
    }

    pub fn attach_sse_notifier(&self, tx: oneshot::Sender<SseStreamInit>) {
        let mut sse = self.sse.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(pending) = sse.pending_init.take() {
            let _ = tx.send(pending);
            return;
        }
        sse.init_tx = Some(tx);
    }

    #[inline]
    pub fn take_pending_sse(&self) -> Option<SseStreamInit> {
        if !self.sse_started.load(Ordering::Acquire) {
            return None;
        }
        self.sse.lock().unwrap_or_else(|e| e.into_inner()).pending_init.take()
    }

    pub fn start_sse(&self) -> bool {
        if self.sse_started.swap(true, Ordering::AcqRel) {
            return true;
        }
        self.set_header_cow(Cow::Borrowed("Content-Type"), Cow::Borrowed("text/event-stream; charset=utf-8"));
        self.set_header_cow(Cow::Borrowed("Cache-Control"), Cow::Borrowed("no-cache"));
        self.set_header_cow(Cow::Borrowed("X-Accel-Buffering"), Cow::Borrowed("no"));
        let (status, headers) = {
            let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            st.written = true;
            (st.status, st.headers.clone())
        };
        let (tx, rx) = mpsc::unbounded_channel::<Bytes>();
        let mut sse = self.sse.lock().unwrap_or_else(|e| e.into_inner());
        sse.tx = Some(tx);
        let init = SseStreamInit { status, headers, rx };
        if let Some(init_tx) = sse.init_tx.take() {
            let _ = init_tx.send(init);
        } else {
            sse.pending_init = Some(init);
        }
        true
    }

    pub fn send_sse_event(&self, data: &str, event: &str, id: &str) -> bool {
        if !self.sse_started.load(Ordering::Acquire) {
            self.start_sse();
        }
        let mut frame = String::new();
        if !id.is_empty() {
            frame.push_str("id: ");
            frame.push_str(&id.replace(['\r', '\n'], ""));
            frame.push('\n');
        }
        if !event.is_empty() {
            frame.push_str("event: ");
            frame.push_str(&event.replace(['\r', '\n'], ""));
            frame.push('\n');
        }
        for line in data.split('\n') {
            let clean = line.strip_suffix('\r').unwrap_or(line);
            frame.push_str("data: ");
            frame.push_str(clean);
            frame.push('\n');
        }
        frame.push('\n');
        let g = self.sse.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(tx) = g.tx.as_ref() {
            tx.send(Bytes::from(frame)).is_ok()
        } else {
            false
        }
    }

    #[inline]
    pub fn end_sse(&self) -> bool {
        if !self.sse_started.load(Ordering::Acquire) {
            return false;
        }
        self.sse.lock().unwrap_or_else(|e| e.into_inner()).tx.take().is_some()
    }

    pub fn set_status(&self, code: u16) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.status = code;
    }

    pub fn set_header_cow(&self, name: Cow<'static, str>, value: Cow<'static, str>) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        if !name.eq_ignore_ascii_case("set-cookie") {
            if let Some(existing) = st
                .headers
                .iter_mut()
                .find(|(k, _)| k.eq_ignore_ascii_case(name.as_ref()))
            {
                existing.1 = value;
                return;
            }
        }
        st.headers.push((name, value));
    }

    pub fn set_header(&self, name: &str, value: &str) {
        let k = if name.eq_ignore_ascii_case("content-type") {
            Cow::Borrowed("Content-Type")
        } else if name.eq_ignore_ascii_case("set-cookie") {
            Cow::Borrowed("Set-Cookie")
        } else if name.eq_ignore_ascii_case("location") {
            Cow::Borrowed("Location")
        } else if name.eq_ignore_ascii_case("cache-control") {
            Cow::Borrowed("Cache-Control")
        } else {
            Cow::Owned(name.to_string())
        };
        self.set_header_cow(k, Cow::Owned(value.to_string()));
    }

    pub fn clear(&self) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.status = 200;
        st.headers.clear();
        st.body.clear();
        st.written = false;
        st.file_response = None;
    }

    pub fn write_body_cow(&self, bytes: Vec<u8>, content_type: Option<Cow<'static, str>>, force_ct: bool) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(ct) = content_type {
            if let Some(existing) = st
                .headers
                .iter_mut()
                .find(|(k, _)| k.eq_ignore_ascii_case("content-type"))
            {
                if force_ct {
                    existing.1 = ct;
                }
            } else {
                st.headers.push((Cow::Borrowed("Content-Type"), ct));
            }
        }
        st.file_response = None;
        st.body = bytes;
        st.written = true;
    }

    pub fn write_body(&self, bytes: Vec<u8>, content_type: &str) {
        let ct = if content_type.is_empty() {
            None
        } else {
            Some(static_content_type_cow(content_type))
        };
        self.write_body_cow(bytes, ct, false);
    }

    pub fn write_text_bytes(&self, text_bytes: &[u8], ct_bytes: &[u8]) {
        let ct = match core::str::from_utf8(ct_bytes) {
            Ok(s) => static_content_type_cow(s),
            Err(_) => Cow::Owned(String::from_utf8_lossy(ct_bytes).into_owned()),
        };
        self.write_body_cow(text_bytes.to_vec(), Some(ct), false);
    }

    pub fn write_text(&self, text: &str, content_type: &str) {
        self.write_body_cow(text.as_bytes().to_vec(), Some(static_content_type_cow(content_type)), false);
    }

    pub fn write_html_bytes(&self, html_bytes: &[u8]) {
        self.write_body_cow(
            html_bytes.to_vec(),
            Some(Cow::Borrowed("text/html; charset=utf-8")),
            true,
        );
    }

    pub fn write_json_bytes(&self, bytes: Vec<u8>) {
        self.write_body_cow(
            bytes,
            Some(Cow::Borrowed("application/json; charset=utf-8")),
            true,
        );
    }

    pub fn write_json(&self, json_text: &str) {
        self.write_json_bytes(json_text.as_bytes().to_vec());
    }

    pub fn write_file(&self, path: &str, download_name: &str) -> bool {
        if !std::path::Path::new(path).is_file() {
            return false;
        }
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.file_response = Some(FileResponseSpec {
            path: path.to_string(),
            download_name: download_name.to_string(),
        });
        st.written = true;
        true
    }

    pub fn mark_aborted(&self) {
        let mut st = self.state.lock().unwrap_or_else(|e| e.into_inner());
        st.aborted = true;
        if !st.written {
            st.status = 403;
            st.headers.push((
                Cow::Borrowed("Content-Type"),
                Cow::Borrowed("text/plain; charset=utf-8"),
            ));
            st.body = b"403 Forbidden".to_vec();
            st.written = true;
        }
    }

    pub fn write_return_mdata_if_unwritten(&self, val: *const MDataInf) {
        if val.is_null() {
            return;
        }
        {
            let st = self.state.lock().unwrap_or_else(|e| e.into_inner());
            if st.written {
                return;
            }
        }
        let slot = unsafe { *val };
        let is_var = (slot.dt_data_type & DT_IS_VAR) != 0;
        let base: DataType = slot.dt_data_type & !(DT_IS_VAR | DT_IS_ARY);
        match base {
            SDT_NULL => {}
            SDT_TEXT => {
                let s = unsafe {
                    let p = if is_var {
                        if slot.value.pp_text.is_null() {
                            ptr::null()
                        } else {
                            *slot.value.pp_text as *const c_char
                        }
                    } else {
                        slot.value.text_ptr as *const c_char
                    };
                    if p.is_null() {
                        String::new()
                    } else {
                        CStr::from_ptr(p).to_string_lossy().into_owned()
                    }
                };
                let trimmed = s.trim_start();
                if trimmed.starts_with('{') || trimmed.starts_with('[') {
                    self.write_json(&s);
                } else {
                    self.write_text(&s, "text/plain; charset=utf-8");
                }
            }
            SDT_BIN => {
                let bytes = unsafe {
                    let p = if is_var {
                        if slot.value.pp_bin.is_null() {
                            ptr::null()
                        } else {
                            *slot.value.pp_bin as *const u8
                        }
                    } else {
                        slot.value.bin_ptr as *const u8
                    };
                    if p.is_null() {
                        Vec::new()
                    } else {
                        let len = *(p.add(4) as *const i32);
                        if len <= 0 {
                            Vec::new()
                        } else {
                            slice::from_raw_parts(p.add(8), len as usize).to_vec()
                        }
                    }
                };
                self.write_body(bytes, "application/octet-stream");
            }
            SDT_INT => {
                let v = unsafe {
                    if is_var && !slot.value.p_int.is_null() {
                        *slot.value.p_int
                    } else {
                        slot.value.int_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_INT64 => {
                let v = unsafe {
                    if is_var && !slot.value.p_int64.is_null() {
                        *slot.value.p_int64
                    } else {
                        slot.value.int64_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_UINT32 => {
                let v = unsafe {
                    if is_var && !slot.value.p_uint.is_null() {
                        *slot.value.p_uint
                    } else {
                        slot.value.uint_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_UINT64 => {
                let v = unsafe {
                    if is_var && !slot.value.p_uint64.is_null() {
                        *slot.value.p_uint64
                    } else {
                        slot.value.uint64_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_BOOL => {
                let v = unsafe {
                    if is_var && !slot.value.p_bool.is_null() {
                        *slot.value.p_bool != 0
                    } else {
                        slot.value.bool_val != 0
                    }
                };
                self.write_text(if v { "true" } else { "false" }, "text/plain; charset=utf-8");
            }
            SDT_FLOAT => {
                let v = unsafe {
                    if is_var && !slot.value.p_float.is_null() {
                        *slot.value.p_float
                    } else {
                        slot.value.float_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_DOUBLE | SDT_DATE_TIME => {
                let v = unsafe {
                    if is_var && !slot.value.p_double.is_null() {
                        *slot.value.p_double
                    } else {
                        slot.value.double_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_SHORT => {
                let v = unsafe {
                    if is_var && !slot.value.p_short.is_null() {
                        *slot.value.p_short
                    } else {
                        slot.value.short_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_UINT16 => {
                let v = unsafe {
                    if is_var && !slot.value.p_uint16.is_null() {
                        *slot.value.p_uint16
                    } else {
                        slot.value.uint16_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            SDT_BYTE => {
                let v = unsafe {
                    if is_var && !slot.value.p_byte.is_null() {
                        *slot.value.p_byte
                    } else {
                        slot.value.byte_val
                    }
                };
                self.write_text(&v.to_string(), "text/plain; charset=utf-8");
            }
            JSON_DATA_TYPE => {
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
                        let mut buf = Vec::<u8>::new();
                        unsafe extern "C" fn sink(
                            data: *const c_char,
                            len: usize,
                            user: *mut c_void,
                        ) {
                            if !data.is_null() && !user.is_null() && len > 0 {
                                let out = &mut *(user as *mut Vec<u8>);
                                out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
                            }
                        }
                        unsafe {
                            (jvt.stringify)(
                                h,
                                0,
                                Some(sink),
                                &mut buf as *mut Vec<u8> as *mut c_void,
                            );
                        }
                        self.write_json_bytes(buf);
                    }
                }
            }
            _ => {}
        }
    }
}

/// 编译器自动路由 / 自动中间件 Thunk 签名：`extern "C" fn(ctx_id: i64) -> i64`
pub type PfnAutoRouteThunk = extern "C" fn(ctx_id: i64) -> i64;

/// 传统手动路由处理子程序签名（由 `HTTP服务器.注册路由` 注册）
pub type PfnManualRouteHandler = extern "system" fn(req_handle: isize, resp_handle: isize);

#[derive(Clone)]
pub struct AutoRouteEntry {
    pub method: String,
    pub pattern: String,
    pub thunk: PfnAutoRouteThunk,
    pub is_async: bool,
    pub tags: String,
}

#[derive(Clone)]
pub struct AutoMiddlewareEntry {
    pub prefix: String,
    pub thunk: PfnAutoRouteThunk,
    pub is_async: bool,
    pub tags: String,
}

fn auto_routes() -> &'static RwLock<Vec<AutoRouteEntry>> {
    static ROUTES: OnceLock<RwLock<Vec<AutoRouteEntry>>> = OnceLock::new();
    ROUTES.get_or_init(|| RwLock::new(Vec::new()))
}

fn auto_middlewares() -> &'static RwLock<Vec<AutoMiddlewareEntry>> {
    static MWS: OnceLock<RwLock<Vec<AutoMiddlewareEntry>>> = OnceLock::new();
    MWS.get_or_init(|| RwLock::new(Vec::new()))
}

pub fn register_auto_route(
    method: &str,
    pattern: &str,
    thunk: PfnAutoRouteThunk,
    is_async: bool,
    tags: &str,
) -> usize {
    let mut g = auto_routes().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoRouteEntry {
        method: method.to_ascii_uppercase(),
        pattern: pattern.to_string(),
        thunk,
        is_async,
        tags: tags.to_string(),
    });
    g.len()
}

pub fn snapshot_auto_routes() -> Vec<AutoRouteEntry> {
    auto_routes()
        .read()
        .unwrap_or_else(|e| e.into_inner())
        .clone()
}

pub fn register_auto_middleware(
    prefix: &str,
    thunk: PfnAutoRouteThunk,
    is_async: bool,
    tags: &str,
) -> usize {
    let mut g = auto_middlewares().write().unwrap_or_else(|e| e.into_inner());
    g.push(AutoMiddlewareEntry {
        prefix: prefix.to_string(),
        thunk,
        is_async,
        tags: tags.to_string(),
    });
    g.len()
}

pub fn snapshot_auto_middlewares() -> Vec<AutoMiddlewareEntry> {
    auto_middlewares()
        .read()
        .unwrap_or_else(|e| e.into_inner())
        .clone()
}

#[cfg(test)]
pub fn clear_auto_routes_for_test() {
    auto_routes()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .clear();
    auto_middlewares()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .clear();
}

// ---- Active Request Context Table (64-shard lock to eliminate cross-core contention) ----

pub struct ActiveHttpContext {
    pub req: Arc<HttpRequestInner>,
    pub resp: Arc<HttpResponseInner>,
}

const CTX_SHARDS: usize = 64;
static NEXT_CTX_ID: AtomicI64 = AtomicI64::new(1);

fn ctx_shards() -> &'static [Mutex<HashMap<i64, ActiveHttpContext>>; CTX_SHARDS] {
    static TABLE: OnceLock<[Mutex<HashMap<i64, ActiveHttpContext>>; CTX_SHARDS]> = OnceLock::new();
    TABLE.get_or_init(|| core::array::from_fn(|_| Mutex::new(HashMap::new())))
}

#[inline]
fn ctx_shard(id: i64) -> &'static Mutex<HashMap<i64, ActiveHttpContext>> {
    &ctx_shards()[(id as usize) & (CTX_SHARDS - 1)]
}

pub fn insert_http_ctx(req: Arc<HttpRequestInner>, resp: Arc<HttpResponseInner>) -> i64 {
    let id = NEXT_CTX_ID.fetch_add(1, Ordering::Relaxed);
    ctx_shard(id)
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .insert(id, ActiveHttpContext { req, resp });
    id
}

pub fn get_http_ctx(ctx_id: i64) -> Option<(Arc<HttpRequestInner>, Arc<HttpResponseInner>)> {
    let g = ctx_shard(ctx_id).lock().unwrap_or_else(|e| e.into_inner());
    g.get(&ctx_id)
        .map(|c| (Arc::clone(&c.req), Arc::clone(&c.resp)))
}

pub fn remove_http_ctx(ctx_id: i64) {
    ctx_shard(ctx_id)
        .lock()
        .unwrap_or_else(|e| e.into_inner())
        .remove(&ctx_id);
}

// ============================================================================
// 6. Library Shutdown Flag
// ============================================================================

static SHUTDOWN_FLAG: AtomicBool = AtomicBool::new(false);

pub fn mark_shutdown() {
    SHUTDOWN_FLAG.store(true, Ordering::Release);
}
