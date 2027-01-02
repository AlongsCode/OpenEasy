//! 全局 Tokio 运行时、TLS 客户端配置与 EDK `MDataInf` 参数/返回值编组工具。

mod request_session;
mod response_registry;

pub use self::request_session::*;
pub use self::response_registry::*;

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::sync::{Arc, OnceLock};

use edk::abi::{
    DataType, JsonBox, JsonHandle, MDataInf, MDataValue, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE,
    SDT_BIN, SDT_BOOL, SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64,
    SDT_INT_PTR, SDT_NULL, SDT_PTR, SDT_SHORT, SDT_SUB_PTR, SDT_TEXT, SDT_UINT32,
    SDT_UINT64,
};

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
                    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
                        if !data.is_null() && !user.is_null() && len > 0 {
                            let out = &mut *(user as *mut Vec<u8>);
                            out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
                        }
                    }));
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
