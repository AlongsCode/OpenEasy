//! 零样板结构体直存编解码器：基于 `edk::reflect::{StructArgRef, StructDescRef}` 实现
//! 易语言自定义数据类型 <-> 紧凑 JSON 的双向无反射序列化，并支持 `@Redis前缀` 自动键前缀拼接。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use core::slice;

use edk::abi::{
    reflect_field_flag, reflect_type, Bool, JsonHandle,
};
use edk::reflect::{FieldDescRef, StructArgRef, StructDescRef};
use serde_json::{Map, Number, Value};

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
        if !data.is_null() && !ctx.is_null() && len > 0 {
            let out = &mut *(ctx as *mut Vec<u8>);
            out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
        }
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

// ============================================================================
// 1. Struct -> serde_json::Value
// ============================================================================

/// 将 `StructArgRef` 序列化为紧凑 JSON 文本（支持单个结构体与结构体数组）。
pub unsafe fn struct_arg_to_json_string(arg: StructArgRef<'_>) -> Result<String, String> {
    let val = if arg.is_array() {
        struct_array_to_value(arg.desc(), arg.data_ptr() as *const u8, 0)?
    } else {
        struct_to_value_inner(arg.desc(), arg.data_ptr() as *const c_void, 0)?
    };
    serde_json::to_string(&val).map_err(|e| format!("结构体 JSON 序列化失败: {e}"))
}

unsafe fn struct_array_to_value(
    desc: StructDescRef<'_>,
    arr_ptr: *const u8,
    depth: usize,
) -> Result<Value, String> {
    if arr_ptr.is_null() {
        return Ok(Value::Array(Vec::new()));
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if !(1..=16).contains(&dims) {
        return Ok(Value::Array(Vec::new()));
    }
    let mut total = 1usize;
    for d in 0..(dims as usize) {
        let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
        if bound <= 0 {
            total = 0;
            break;
        }
        total = total.saturating_mul(bound as usize);
    }
    let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
    let stride = size_of::<*const c_void>();
    let mut items = Vec::with_capacity(total);
    for i in 0..total {
        let child_ptr = ptr::read_unaligned(elem_base.add(i * stride) as *const *const c_void);
        if child_ptr.is_null() {
            items.push(Value::Null);
        } else {
            items.push(struct_to_value_inner(desc, child_ptr, depth + 1)?);
        }
    }
    Ok(Value::Array(items))
}

unsafe fn array_field_to_value(
    f: FieldDescRef<'_>,
    arr_ptr: *const u8,
    omit_empty: bool,
    depth: usize,
) -> Result<Option<Value>, String> {
    if arr_ptr.is_null() {
        return Ok(if omit_empty {
            None
        } else {
            Some(Value::Array(Vec::new()))
        });
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if !(1..=16).contains(&dims) {
        return Ok(if omit_empty {
            None
        } else {
            Some(Value::Array(Vec::new()))
        });
    }
    let mut total = 1usize;
    for d in 0..(dims as usize) {
        let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
        if bound <= 0 {
            total = 0;
            break;
        }
        total = total.saturating_mul(bound as usize);
    }
    if total == 0 && omit_empty {
        return Ok(None);
    }
    let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
    let stride = elem_byte_size(f);
    let mut arr = Vec::with_capacity(total);

    for i in 0..total {
        let ep = elem_base.add(i * stride);
        let item = match f.type_kind() {
            reflect_type::BYTE => Value::Number((*ep as i64).into()),
            reflect_type::SHORT => {
                Value::Number((ptr::read_unaligned(ep as *const i16) as i64).into())
            }
            reflect_type::UINT16 => {
                Value::Number((ptr::read_unaligned(ep as *const u16) as u64).into())
            }
            reflect_type::INT => {
                Value::Number((ptr::read_unaligned(ep as *const i32) as i64).into())
            }
            reflect_type::UINT32 => {
                Value::Number((ptr::read_unaligned(ep as *const u32) as u64).into())
            }
            reflect_type::INT64 => Value::Number(ptr::read_unaligned(ep as *const i64).into()),
            reflect_type::UINT64 => Value::Number(ptr::read_unaligned(ep as *const u64).into()),
            reflect_type::INT_PTR => {
                Value::Number((ptr::read_unaligned(ep as *const isize) as i64).into())
            }
            reflect_type::UINT_PTR => {
                Value::Number((ptr::read_unaligned(ep as *const usize) as u64).into())
            }
            reflect_type::FLOAT => f64_to_json(ptr::read_unaligned(ep as *const f32) as f64),
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                f64_to_json(ptr::read_unaligned(ep as *const f64))
            }
            reflect_type::BOOL => Value::Bool(ptr::read_unaligned(ep as *const Bool) != 0),
            reflect_type::TEXT => {
                let tp = ptr::read_unaligned(ep as *const *const c_char);
                let s = if tp.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(tp).to_string_lossy().into_owned()
                };
                Value::String(s)
            }
            reflect_type::BIN => {
                let bp = ptr::read_unaligned(ep as *const *const u8);
                let slice = edk::marshal::bin_to_slice(bp);
                Value::String(base64_encode(slice))
            }
            reflect_type::JSON => {
                let box_ptr = ptr::read_unaligned(ep as *const *const c_void);
                json_handle_to_value(box_ptr)
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(ep as *const *const c_void);
                if child_ptr.is_null() {
                    Value::Null
                } else if let Some(sub) = f.sub_desc() {
                    struct_to_value_inner(sub, child_ptr, depth + 1)?
                } else {
                    Value::Null
                }
            }
            _ => Value::Null,
        };
        arr.push(item);
    }

    Ok(Some(Value::Array(arr)))
}

unsafe fn struct_to_value_inner(
    desc: StructDescRef<'_>,
    struct_ptr: *const c_void,
    depth: usize,
) -> Result<Value, String> {
    if depth > MAX_STRUCT_DEPTH {
        return Err("结构体序列化嵌套层数超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Ok(Value::Null);
    }
    let base = struct_ptr as *const u8;
    let mut map = Map::with_capacity(desc.field_count());

    for f in desc.fields() {
        if (f.flags() & reflect_field_flag::IGNORE_JSON) != 0 {
            continue;
        }
        let key = f.json_name();
        if key.is_empty() {
            continue;
        }
        let omit_empty = (f.flags() & reflect_field_flag::OMIT_EMPTY) != 0;
        let fp = base.add(f.offset());

        if f.is_array() {
            let arr_ptr = ptr::read_unaligned(fp as *const *const u8);
            if let Some(arr_val) = array_field_to_value(f, arr_ptr, omit_empty, depth)? {
                map.insert(key.to_string(), arr_val);
            }
            continue;
        }

        let val_opt: Option<Value> = match f.type_kind() {
            reflect_type::BYTE => {
                // On little-endian, low byte matches both 1B raw and 4B promoted easycl slots
                let v = *fp;
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::SHORT => {
                let v = if f.elem_size() == 2 {
                    ptr::read_unaligned(fp as *const i16)
                } else {
                    ptr::read_unaligned(fp as *const i32) as i16
                };
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::UINT16 => {
                let v = if f.elem_size() == 2 {
                    ptr::read_unaligned(fp as *const u16)
                } else {
                    (ptr::read_unaligned(fp as *const u32) & 0xFFFF) as u16
                };
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as u64).into()))
                }
            }
            reflect_type::INT => {
                let v = ptr::read_unaligned(fp as *const i32);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::UINT32 => {
                let v = ptr::read_unaligned(fp as *const u32);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as u64).into()))
                }
            }
            reflect_type::INT64 => {
                let v = ptr::read_unaligned(fp as *const i64);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number(v.into()))
                }
            }
            reflect_type::UINT64 => {
                let v = ptr::read_unaligned(fp as *const u64);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number(v.into()))
                }
            }
            reflect_type::INT_PTR => {
                let v = ptr::read_unaligned(fp as *const isize);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as i64).into()))
                }
            }
            reflect_type::UINT_PTR => {
                let v = ptr::read_unaligned(fp as *const usize);
                if omit_empty && v == 0 {
                    None
                } else {
                    Some(Value::Number((v as u64).into()))
                }
            }
            reflect_type::FLOAT => {
                let v = ptr::read_unaligned(fp as *const f32);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    Some(f64_to_json(v as f64))
                }
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                let v = ptr::read_unaligned(fp as *const f64);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    Some(f64_to_json(v))
                }
            }
            reflect_type::BOOL => {
                let v = ptr::read_unaligned(fp as *const Bool) != 0;
                if omit_empty && !v {
                    None
                } else {
                    Some(Value::Bool(v))
                }
            }
            reflect_type::TEXT => {
                let tp = ptr::read_unaligned(fp as *const *const c_char);
                let s = if tp.is_null() {
                    String::new()
                } else {
                    CStr::from_ptr(tp).to_string_lossy().into_owned()
                };
                if omit_empty && s.is_empty() {
                    None
                } else {
                    Some(Value::String(s))
                }
            }
            reflect_type::BIN => {
                let bp = ptr::read_unaligned(fp as *const *const u8);
                let slice = edk::marshal::bin_to_slice(bp);
                if omit_empty && slice.is_empty() {
                    None
                } else {
                    Some(Value::String(base64_encode(slice)))
                }
            }
            reflect_type::JSON => {
                let box_ptr = ptr::read_unaligned(fp as *const *const c_void);
                let jv = json_handle_to_value(box_ptr);
                if omit_empty && is_value_empty(&jv) {
                    None
                } else {
                    Some(jv)
                }
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(fp as *const *const c_void);
                if child_ptr.is_null() {
                    if omit_empty {
                        None
                    } else {
                        Some(Value::Null)
                    }
                } else if let Some(sub) = f.sub_desc() {
                    let cv = struct_to_value_inner(sub, child_ptr, depth + 1)?;
                    if omit_empty && is_value_empty(&cv) {
                        None
                    } else {
                        Some(cv)
                    }
                } else {
                    None
                }
            }
            _ => None,
        };

        if let Some(v) = val_opt {
            map.insert(key.to_string(), v);
        }
    }

    Ok(Value::Object(map))
}

// ============================================================================
// 2. serde_json::Value -> Struct
// ============================================================================

fn json_as_i64(v: &Value) -> Option<i64> {
    match v {
        Value::Number(n) => n
            .as_i64()
            .or_else(|| n.as_u64().map(|u| u as i64))
            .or_else(|| n.as_f64().map(|f| f as i64)),
        Value::Bool(b) => Some(if *b { 1 } else { 0 }),
        Value::String(s) => s.trim().parse::<i64>().ok(),
        _ => None,
    }
}

fn json_as_u64(v: &Value) -> Option<u64> {
    match v {
        Value::Number(n) => n
            .as_u64()
            .or_else(|| n.as_i64().map(|i| i.max(0) as u64))
            .or_else(|| n.as_f64().map(|f| f.max(0.0) as u64)),
        Value::Bool(b) => Some(if *b { 1 } else { 0 }),
        Value::String(s) => s.trim().parse::<u64>().ok(),
        _ => None,
    }
}

fn json_as_f64(v: &Value) -> Option<f64> {
    match v {
        Value::Number(n) => n.as_f64(),
        Value::Bool(b) => Some(if *b { 1.0 } else { 0.0 }),
        Value::String(s) => s.trim().parse::<f64>().ok(),
        _ => None,
    }
}

fn json_as_bool(v: &Value) -> Option<bool> {
    match v {
        Value::Bool(b) => Some(*b),
        Value::Number(n) => n
            .as_i64()
            .map(|i| i != 0)
            .or_else(|| n.as_f64().map(|f| f != 0.0)),
        Value::String(s) => {
            let t = s.trim();
            if t.eq_ignore_ascii_case("true") || t == "1" || t == "真" {
                Some(true)
            } else if t.eq_ignore_ascii_case("false") || t == "0" || t == "假" {
                Some(false)
            } else {
                None
            }
        }
        _ => None,
    }
}

fn json_as_string(v: &Value) -> String {
    match v {
        Value::String(s) => s.clone(),
        Value::Number(n) => n.to_string(),
        Value::Bool(b) => if *b { "true" } else { "false" }.to_string(),
        Value::Null => String::new(),
        other => serde_json::to_string(other).unwrap_or_default(),
    }
}

unsafe fn alloc_or_new_struct(desc: StructDescRef<'_>, slot: *mut *mut c_void) -> *mut c_void {
    if let Some(new_fn) = desc.new_fn() {
        new_fn(slot);
        return ptr::read_unaligned(slot);
    }
    let sz = desc.byte_size() as usize;
    if sz == 0 {
        return ptr::null_mut();
    }
    let mem = edk::host::alloc(sz);
    if !mem.is_null() {
        ptr::write_bytes(mem as *mut u8, 0, sz);
    }
    ptr::write_unaligned(slot, mem);
    mem
}

unsafe fn release_old_array(f: FieldDescRef<'_>, arr_ptr: *mut u8) {
    if arr_ptr.is_null() {
        return;
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if (1..=16).contains(&dims) {
        let mut total = 1usize;
        for d in 0..(dims as usize) {
            let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
            if bound <= 0 {
                total = 0;
                break;
            }
            total = total.saturating_mul(bound as usize);
        }
        let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
        let stride = elem_byte_size(f);
        match f.type_kind() {
            reflect_type::TEXT | reflect_type::BIN => {
                for i in 0..total {
                    let p = ptr::read_unaligned(elem_base.add(i * stride) as *const *mut c_void);
                    if !p.is_null() {
                        edk::host::free(p);
                    }
                }
            }
            reflect_type::JSON => {
                if let Some(jvt) = edk::host::json_vtable().as_ref() {
                    for i in 0..total {
                        let box_ptr = ptr::read_unaligned(
                            elem_base.add(i * stride) as *const *mut *mut JsonHandle,
                        );
                        if !box_ptr.is_null() {
                            if !(*box_ptr).is_null() {
                                (jvt.release)(*box_ptr);
                            }
                            edk::host::free(box_ptr as *mut c_void);
                        }
                    }
                }
            }
            reflect_type::STRUCT => {
                for i in 0..total {
                    let slot = elem_base.add(i * stride) as *mut *mut c_void;
                    if let Some(sub) = f.sub_desc() {
                        if let Some(rel) = sub.release_fn() {
                            rel(slot);
                            continue;
                        }
                    }
                    let p = ptr::read_unaligned(slot);
                    if !p.is_null() {
                        edk::host::free(p);
                    }
                }
            }
            _ => {}
        }
    }
    edk::host::free(arr_ptr as *mut c_void);
}

unsafe fn write_array_field(
    f: FieldDescRef<'_>,
    fp: *mut u8,
    val: &Value,
    depth: usize,
) -> Result<(), String> {
    let Some(arr_items) = val.as_array() else {
        return Ok(());
    };
    let old_arr = ptr::read_unaligned(fp as *const *mut u8);
    if !old_arr.is_null() {
        release_old_array(f, old_arr);
        ptr::write_unaligned(fp as *mut *mut u8, ptr::null_mut());
    }

    let count = arr_items.len();
    let stride = elem_byte_size(f);
    let total_bytes = 8usize + count.saturating_mul(stride);
    let new_arr = edk::host::alloc(total_bytes) as *mut u8;
    if new_arr.is_null() {
        return Err("结构体数组反序列化内存分配失败".to_string());
    }
    ptr::write_bytes(new_arr, 0, total_bytes);
    ptr::write_unaligned(new_arr as *mut i32, 1);
    ptr::write_unaligned(new_arr.add(4) as *mut i32, count as i32);
    let elem_base = new_arr.add(8);

    for (i, item) in arr_items.iter().enumerate() {
        let ep = elem_base.add(i * stride);
        match f.type_kind() {
            reflect_type::BYTE => {
                if let Some(v) = json_as_i64(item) {
                    *ep = v as u8;
                }
            }
            reflect_type::SHORT => {
                if let Some(v) = json_as_i64(item) {
                    ptr::write_unaligned(ep as *mut i16, v as i16);
                }
            }
            reflect_type::UINT16 => {
                if let Some(v) = json_as_u64(item) {
                    ptr::write_unaligned(ep as *mut u16, v as u16);
                }
            }
            reflect_type::INT => {
                if let Some(v) = json_as_i64(item) {
                    ptr::write_unaligned(ep as *mut i32, v as i32);
                }
            }
            reflect_type::UINT32 => {
                if let Some(v) = json_as_u64(item) {
                    ptr::write_unaligned(ep as *mut u32, v as u32);
                }
            }
            reflect_type::INT64 => {
                if let Some(v) = json_as_i64(item) {
                    ptr::write_unaligned(ep as *mut i64, v);
                }
            }
            reflect_type::UINT64 => {
                if let Some(v) = json_as_u64(item) {
                    ptr::write_unaligned(ep as *mut u64, v);
                }
            }
            reflect_type::INT_PTR => {
                if let Some(v) = json_as_i64(item) {
                    ptr::write_unaligned(ep as *mut isize, v as isize);
                }
            }
            reflect_type::UINT_PTR => {
                if let Some(v) = json_as_u64(item) {
                    ptr::write_unaligned(ep as *mut usize, v as usize);
                }
            }
            reflect_type::FLOAT => {
                if let Some(v) = json_as_f64(item) {
                    ptr::write_unaligned(ep as *mut f32, v as f32);
                }
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                if let Some(v) = json_as_f64(item) {
                    ptr::write_unaligned(ep as *mut f64, v);
                }
            }
            reflect_type::BOOL => {
                if let Some(v) = json_as_bool(item) {
                    ptr::write_unaligned(ep as *mut Bool, if v { 1 } else { 0 });
                }
            }
            reflect_type::TEXT => {
                if !item.is_null() {
                    let s = json_as_string(item);
                    ptr::write_unaligned(ep as *mut *mut c_char, edk::host::clone_text(&s));
                }
            }
            reflect_type::BIN => {
                if let Some(s) = item.as_str() {
                    let bytes = base64_decode_opt(s).unwrap_or_else(|| s.as_bytes().to_vec());
                    if !bytes.is_empty() {
                        ptr::write_unaligned(ep as *mut *mut u8, edk::host::clone_bin(&bytes));
                    }
                }
            }
            reflect_type::JSON => {
                value_to_json_box(item, ep as *mut *mut c_void)?;
            }
            reflect_type::STRUCT => {
                if let Some(sub) = f.sub_desc() {
                    let slot = ep as *mut *mut c_void;
                    let child = alloc_or_new_struct(sub, slot);
                    if !child.is_null() && item.is_object() {
                        if let Err(e) = value_to_struct_inner(item, sub, child, depth + 1) {
                            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
                            return Err(e);
                        }
                    }
                }
            }
            _ => {}
        }
    }

    ptr::write_unaligned(fp as *mut *mut u8, new_arr);
    Ok(())
}

unsafe fn value_to_struct_inner(
    val: &Value,
    desc: StructDescRef<'_>,
    struct_ptr: *mut c_void,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_STRUCT_DEPTH {
        return Err("结构体反序列化嵌套层数超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Err("目标结构体指针为空".to_string());
    }
    let Some(obj) = val.as_object() else {
        return Err("Redis JSON 值不是对象，无法反序列化到结构体".to_string());
    };

    let base = struct_ptr as *mut u8;
    for f in desc.fields() {
        if (f.flags() & (reflect_field_flag::IGNORE_JSON | reflect_field_flag::READ_ONLY)) != 0 {
            continue;
        }
        let key = f.json_name();
        if key.is_empty() {
            continue;
        }
        let Some(fv) = obj.get(key) else {
            if (f.flags() & reflect_field_flag::REQUIRED) != 0 {
                return Err(format!("缺少必填 JSON 字段: {key}"));
            }
            continue;
        };
        let fp = base.add(f.offset());

        if f.is_array() {
            write_array_field(f, fp, fv, depth)?;
            continue;
        }

        if fv.is_null() {
            match f.type_kind() {
                reflect_type::BYTE => {
                    if f.elem_size() == 1 {
                        *fp = 0;
                    } else {
                        ptr::write_unaligned(fp as *mut i32, 0);
                    }
                }
                reflect_type::SHORT | reflect_type::UINT16 => {
                    if f.elem_size() == 2 {
                        ptr::write_unaligned(fp as *mut u16, 0);
                    } else {
                        ptr::write_unaligned(fp as *mut i32, 0);
                    }
                }
                reflect_type::INT | reflect_type::UINT32 | reflect_type::BOOL => {
                    ptr::write_unaligned(fp as *mut i32, 0);
                }
                reflect_type::INT64 | reflect_type::UINT64 => {
                    ptr::write_unaligned(fp as *mut i64, 0);
                }
                reflect_type::INT_PTR | reflect_type::UINT_PTR => {
                    ptr::write_unaligned(fp as *mut usize, 0);
                }
                reflect_type::FLOAT => ptr::write_unaligned(fp as *mut f32, 0.0),
                reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                    ptr::write_unaligned(fp as *mut f64, 0.0);
                }
                reflect_type::TEXT | reflect_type::BIN => {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        edk::host::free(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
                }
                reflect_type::JSON => {
                    value_to_json_box(&Value::Null, fp as *mut *mut c_void)?;
                }
                _ => {}
            }
            continue;
        }

        match f.type_kind() {
            reflect_type::BYTE => {
                if let Some(v) = json_as_i64(fv) {
                    if f.elem_size() == 1 {
                        *fp = v as u8;
                    } else {
                        ptr::write_unaligned(fp as *mut u32, (v as u8) as u32);
                    }
                }
            }
            reflect_type::SHORT => {
                if let Some(v) = json_as_i64(fv) {
                    if f.elem_size() == 2 {
                        ptr::write_unaligned(fp as *mut i16, v as i16);
                    } else {
                        ptr::write_unaligned(fp as *mut i32, (v as i16) as i32);
                    }
                }
            }
            reflect_type::UINT16 => {
                if let Some(v) = json_as_u64(fv) {
                    if f.elem_size() == 2 {
                        ptr::write_unaligned(fp as *mut u16, v as u16);
                    } else {
                        ptr::write_unaligned(fp as *mut u32, (v as u16) as u32);
                    }
                }
            }
            reflect_type::INT => {
                if let Some(v) = json_as_i64(fv) {
                    ptr::write_unaligned(fp as *mut i32, v as i32);
                }
            }
            reflect_type::UINT32 => {
                if let Some(v) = json_as_u64(fv) {
                    ptr::write_unaligned(fp as *mut u32, v as u32);
                }
            }
            reflect_type::INT64 => {
                if let Some(v) = json_as_i64(fv) {
                    ptr::write_unaligned(fp as *mut i64, v);
                }
            }
            reflect_type::UINT64 => {
                if let Some(v) = json_as_u64(fv) {
                    ptr::write_unaligned(fp as *mut u64, v);
                }
            }
            reflect_type::INT_PTR => {
                if let Some(v) = json_as_i64(fv) {
                    ptr::write_unaligned(fp as *mut isize, v as isize);
                }
            }
            reflect_type::UINT_PTR => {
                if let Some(v) = json_as_u64(fv) {
                    ptr::write_unaligned(fp as *mut usize, v as usize);
                }
            }
            reflect_type::FLOAT => {
                if let Some(v) = json_as_f64(fv) {
                    ptr::write_unaligned(fp as *mut f32, v as f32);
                }
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                if let Some(v) = json_as_f64(fv) {
                    ptr::write_unaligned(fp as *mut f64, v);
                }
            }
            reflect_type::BOOL => {
                if let Some(v) = json_as_bool(fv) {
                    ptr::write_unaligned(fp as *mut Bool, if v { 1 } else { 0 });
                }
            }
            reflect_type::TEXT => {
                let old = ptr::read_unaligned(fp as *const *mut c_void);
                if !old.is_null() {
                    edk::host::free(old);
                }
                let s = json_as_string(fv);
                let new_p = if s.is_empty() {
                    ptr::null_mut()
                } else {
                    edk::host::clone_text(&s)
                };
                ptr::write_unaligned(fp as *mut *mut c_char, new_p);
            }
            reflect_type::BIN => {
                let old = ptr::read_unaligned(fp as *const *mut c_void);
                if !old.is_null() {
                    edk::host::free(old);
                }
                let bytes = if let Some(s) = fv.as_str() {
                    base64_decode_opt(s).unwrap_or_else(|| s.as_bytes().to_vec())
                } else {
                    Vec::new()
                };
                let new_p = if bytes.is_empty() {
                    ptr::null_mut()
                } else {
                    edk::host::clone_bin(&bytes)
                };
                ptr::write_unaligned(fp as *mut *mut u8, new_p);
            }
            reflect_type::JSON => {
                value_to_json_box(fv, fp as *mut *mut c_void)?;
            }
            reflect_type::STRUCT => {
                if let Some(sub) = f.sub_desc() {
                    if fv.is_object() {
                        let slot = fp as *mut *mut c_void;
                        let mut child = ptr::read_unaligned(slot);
                        if child.is_null() {
                            child = alloc_or_new_struct(sub, slot);
                        }
                        if !child.is_null() {
                            value_to_struct_inner(fv, sub, child, depth + 1)?;
                        }
                    }
                }
            }
            _ => {}
        }
    }

    Ok(())
}

/// 将 JSON 文本反序列化写回 `StructArgRef`（支持单个结构体与结构体数组）。
pub unsafe fn json_string_to_struct_arg(json_str: &str, arg: StructArgRef<'_>) -> Result<(), String> {
    let val: Value =
        serde_json::from_str(json_str).map_err(|e| format!("结构体 JSON 解析失败: {e}"))?;
    let desc = arg.desc();

    if arg.is_array() {
        let Some(items) = val.as_array() else {
            return Err("Redis JSON 值不是数组，无法反序列化到结构体数组".to_string());
        };
        let Some(slot_ptr) = arg.slot_ptr() else {
            return Err("结构体数组参数必须按参考变量传递".to_string());
        };
        let old = *slot_ptr as *mut u8;
        if !old.is_null() {
            let dims = ptr::read_unaligned(old as *const i32);
            if (1..=16).contains(&dims) {
                let mut total = 1usize;
                for d in 0..(dims as usize) {
                    let b = ptr::read_unaligned(old.add(4 + d * 4) as *const i32);
                    if b <= 0 {
                        total = 0;
                        break;
                    }
                    total = total.saturating_mul(b as usize);
                }
                let base = old.add(4 + (dims as usize) * 4);
                let stride = size_of::<*mut c_void>();
                for i in 0..total {
                    let cs = base.add(i * stride) as *mut *mut c_void;
                    if let Some(rel) = desc.release_fn() {
                        rel(cs);
                    } else {
                        let p = ptr::read_unaligned(cs);
                        if !p.is_null() {
                            edk::host::free(p);
                        }
                    }
                }
            }
            edk::host::free(old as *mut c_void);
            *slot_ptr = ptr::null_mut();
        }

        let stride = size_of::<*mut c_void>();
        let total_bytes = 8usize + items.len().saturating_mul(stride);
        let new_arr = edk::host::alloc(total_bytes) as *mut u8;
        if new_arr.is_null() {
            return Err("结构体数组内存分配失败".to_string());
        }
        ptr::write_bytes(new_arr, 0, total_bytes);
        ptr::write_unaligned(new_arr as *mut i32, 1);
        ptr::write_unaligned(new_arr.add(4) as *mut i32, items.len() as i32);
        let base = new_arr.add(8);
        for (i, item) in items.iter().enumerate() {
            let cs = base.add(i * stride) as *mut *mut c_void;
            let child = alloc_or_new_struct(desc, cs);
            if !child.is_null() && item.is_object() {
                if let Err(e) = value_to_struct_inner(item, desc, child, 0) {
                    *slot_ptr = new_arr as *mut c_void;
                    return Err(e);
                }
            }
        }
        *slot_ptr = new_arr as *mut c_void;
        return Ok(());
    }

    let mut target_ptr = arg.data_ptr();
    if target_ptr.is_null() {
        if let Some(slot_ptr) = arg.slot_ptr() {
            target_ptr = alloc_or_new_struct(desc, slot_ptr);
        }
    }
    value_to_struct_inner(&val, desc, target_ptr, 0)
}
