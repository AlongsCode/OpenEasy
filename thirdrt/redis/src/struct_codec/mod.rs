//! 零样板结构体直存编解码器：基于 `edk::reflect::{StructArgRef, StructDescRef}` 实现
//! 易语言自定义数据类型 <-> 紧凑 JSON 的双向无反射序列化，并支持 `@Redis前缀` 自动键前缀拼接。

mod decode;
mod encode;

pub use decode::json_string_to_struct_arg;
pub use encode::struct_arg_to_json_string;

use core::ffi::{c_char, c_void};
use core::mem::size_of;
use core::ptr;
use core::slice;

use edk::abi::{reflect_type, JsonHandle};
use edk::reflect::{FieldDescRef, StructDescRef};
use serde_json::{Number, Value};

const MAX_STRUCT_DEPTH: usize = 64;

/// 按结构体上的 `@Redis前缀`（或 `@redis_prefix`）属性解析最终存储键名。
/// 若 `raw_key` 未包含该前缀，则自动拼接（前缀末尾非分隔符时以 `:` 连接）。
pub fn resolve_struct_key(raw_key: &str, desc: StructDescRef<'_>) -> String {
    let prefix_opt = desc
        .attr("Redis前缀")
        .or_else(|| desc.attr("redis_prefix"))
        .map(str::trim)
        .filter(|s| !s.is_empty());
    resolve_key_with_prefix(raw_key, prefix_opt)
}

pub fn resolve_key_with_prefix(raw_key: &str, prefix_opt: Option<&str>) -> String {
    let Some(prefix) = prefix_opt.map(str::trim).filter(|s| !s.is_empty()) else {
        return raw_key.to_string();
    };
    let last = prefix.as_bytes()[prefix.len() - 1];
    let has_sep = matches!(last, b':' | b'/' | b'.' | b'-' | b'_');
    if raw_key.starts_with(prefix) {
        if has_sep {
            return raw_key.to_string();
        }
        let rest = &raw_key[prefix.len()..];
        if rest.is_empty() || rest.starts_with(':') || rest.starts_with('/') {
            return raw_key.to_string();
        }
    }
    if has_sep || raw_key.starts_with(':') {
        format!("{prefix}{raw_key}")
    } else {
        format!("{prefix}:{raw_key}")
    }
}

fn base64_encode(data: &[u8]) -> String {
    const TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(((data.len() + 2) / 3) * 4);
    let mut i = 0usize;
    while i < data.len() {
        let b0 = data[i] as u32;
        let b1 = if i + 1 < data.len() { data[i + 1] as u32 } else { 0 };
        let b2 = if i + 2 < data.len() { data[i + 2] as u32 } else { 0 };
        let n = (b0 << 16) | (b1 << 8) | b2;
        out.push(TABLE[((n >> 18) & 0x3F) as usize] as char);
        out.push(TABLE[((n >> 12) & 0x3F) as usize] as char);
        if i + 1 < data.len() {
            out.push(TABLE[((n >> 6) & 0x3F) as usize] as char);
        } else {
            out.push('=');
        }
        if i + 2 < data.len() {
            out.push(TABLE[(n & 0x3F) as usize] as char);
        } else {
            out.push('=');
        }
        i += 3;
    }
    out
}

fn base64_decode_opt(s: &str) -> Option<Vec<u8>> {
    let b = s.as_bytes();
    if b.is_empty() {
        return Some(Vec::new());
    }
    if b.len() % 4 != 0 {
        return None;
    }
    let val = |c: u8| -> Option<u32> {
        match c {
            b'A'..=b'Z' => Some((c - b'A') as u32),
            b'a'..=b'z' => Some((c - b'a' + 26) as u32),
            b'0'..=b'9' => Some((c - b'0' + 52) as u32),
            b'+' => Some(62),
            b'/' => Some(63),
            _ => None,
        }
    };
    let mut out = Vec::with_capacity((b.len() / 4) * 3);
    let mut i = 0usize;
    while i < b.len() {
        let a = val(b[i])?;
        let c1 = val(b[i + 1])?;
        let pad2 = b[i + 2] == b'=';
        let pad3 = b[i + 3] == b'=';
        if pad2 && !pad3 {
            return None;
        }
        let c2 = if pad2 { 0 } else { val(b[i + 2])? };
        let c3 = if pad3 { 0 } else { val(b[i + 3])? };
        let v = (a << 18) | (c1 << 12) | (c2 << 6) | c3;
        out.push(((v >> 16) & 0xFF) as u8);
        if !pad2 {
            out.push(((v >> 8) & 0xFF) as u8);
        }
        if !pad3 {
            out.push((v & 0xFF) as u8);
        }
        i += 4;
    }
    Some(out)
}

fn elem_byte_size(f: FieldDescRef<'_>) -> usize {
    if f.elem_size() > 0 {
        return f.elem_size();
    }
    match f.type_kind() {
        reflect_type::BYTE => 1,
        reflect_type::SHORT | reflect_type::UINT16 => 2,
        reflect_type::INT | reflect_type::UINT32 | reflect_type::FLOAT | reflect_type::BOOL => 4,
        reflect_type::INT64
        | reflect_type::UINT64
        | reflect_type::DOUBLE
        | reflect_type::DATE_TIME => 8,
        reflect_type::INT_PTR
        | reflect_type::UINT_PTR
        | reflect_type::TEXT
        | reflect_type::BIN
        | reflect_type::JSON
        | reflect_type::STRUCT => size_of::<*mut c_void>(),
        _ => 4,
    }
}

fn is_value_empty(v: &Value) -> bool {
    match v {
        Value::Null => true,
        Value::Array(a) => a.is_empty(),
        Value::Object(m) => m.is_empty(),
        Value::String(s) => s.is_empty(),
        _ => false,
    }
}

fn f64_to_json(v: f64) -> Value {
    Number::from_f64(v)
        .map(Value::Number)
        .unwrap_or(Value::Null)
}

unsafe fn json_handle_to_value(box_ptr: *const c_void) -> Value {
    if box_ptr.is_null() {
        return Value::Null;
    }
    let ch = *(box_ptr as *const *const JsonHandle);
    if ch.is_null() {
        return Value::Null;
    }
    let Some(jvt) = edk::host::json_vtable().as_ref() else {
        return Value::Null;
    };
    let mut buf = Vec::<u8>::new();
    unsafe extern "C" fn sink(data: *const c_char, len: usize, ctx: *mut c_void) {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
            if !data.is_null() && !ctx.is_null() && len > 0 {
                let out = &mut *(ctx as *mut Vec<u8>);
                out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
            }
        }));
    }
    let ok = (jvt.stringify)(ch, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
    if ok == 0 || buf.is_empty() {
        return Value::Null;
    }
    serde_json::from_slice(&buf).unwrap_or(Value::Null)
}

unsafe fn value_to_json_box(val: &Value, box_slot: *mut *mut c_void) -> Result<(), String> {
    let Some(jvt) = edk::host::json_vtable().as_ref() else {
        return Ok(());
    };
    let mut box_ptr = ptr::read_unaligned(box_slot) as *mut *mut JsonHandle;
    if box_ptr.is_null() {
        box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
        if box_ptr.is_null() {
            return Err("JSON 成员内存分配失败".to_string());
        }
        *box_ptr = ptr::null_mut();
        ptr::write_unaligned(box_slot, box_ptr as *mut c_void);
    }
    let text = serde_json::to_string(val).unwrap_or_else(|_| "null".to_string());
    let ok = (jvt.parse)(
        box_ptr,
        text.as_ptr() as *const c_char,
        text.len(),
        None,
        ptr::null_mut(),
    );
    if ok == 0 && (*box_ptr).is_null() {
        *box_ptr = (jvt.create_null)();
    }
    Ok(())
}
