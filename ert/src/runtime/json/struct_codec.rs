//! Zero-reflection Struct <-> JSON codec driven by `edk::abi::ReflectStructDesc`.
//! Layout contract (mirrors `easycl/src/codegen/llvm/records.inc` & `edk/include/edk/reflect.hpp`):
//!   use raw unpromoted widths (`BYTE`=1B, `SHORT`/`UINT16`=2B, `INT`/`FLOAT`/`BOOL`=4B, etc.).
//!   via `edk::host::alloc` / `edk::host::free` (or `sub_desc.new_fn` / `sub_desc.release_fn`).

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;

use edk::abi::{
    reflect_field_flag, reflect_type, Bool, JsonHandle, JsonKind, ReflectFieldDesc,
    ReflectStructDesc, REFLECT_ABI_VERSION, REFLECT_ABI_VERSION_V1, REFLECT_FIELD_DESC_V1_SIZE,
    REFLECT_STRUCT_DESC_V1_SIZE,
};

use super::{
    add_ref, as_handle, as_node_const, dec_ref, object_set_inplace, set_last_error, JsonNode,
    NodePtr,
};
use crate::runtime::datetime;

const MAX_STRUCT_DEPTH: usize = 64;

#[inline]
unsafe fn cstr_opt<'a>(p: *const c_char) -> &'a str {
    if p.is_null() {
        return "";
    }
    CStr::from_ptr(p).to_str().unwrap_or("")
}

#[inline]
unsafe fn field_json_key<'a>(f: &ReflectFieldDesc) -> &'a str {
    let k = cstr_opt(f.json_name_utf8);
    if !k.is_empty() {
        k
    } else {
        cstr_opt(f.name_utf8)
    }
}

#[inline]
unsafe fn validate_desc(
    desc: *const ReflectStructDesc,
) -> Option<(&'static ReflectStructDesc, usize)> {
    if desc.is_null() {
        set_last_error("结构体描述表指针为空");
        return None;
    }
    let d = &*desc;
    let is_v2 = d.abi_version >= REFLECT_ABI_VERSION
        && (d.struct_size as usize) >= size_of::<ReflectStructDesc>();
    let is_v1 = d.abi_version == REFLECT_ABI_VERSION_V1
        && (d.struct_size as usize) >= REFLECT_STRUCT_DESC_V1_SIZE;
    if !is_v1 && !is_v2 {
        set_last_error("结构体描述表 ABI 版本不兼容");
        return None;
    }
    if d.field_count > 0 && d.fields.is_null() {
        set_last_error("结构体描述表成员数组指针为空");
        return None;
    }
    let stride = if is_v2 && (d.field_size as usize) >= REFLECT_FIELD_DESC_V1_SIZE {
        d.field_size as usize
    } else {
        REFLECT_FIELD_DESC_V1_SIZE
    };
    Some((d, stride))
}

#[inline]
unsafe fn field_at<'a>(desc: &'a ReflectStructDesc, stride: usize, idx: usize) -> &'a ReflectFieldDesc {
    let base = (desc.fields as *const u8).add(idx * stride);
    &*(base as *const ReflectFieldDesc)
}

unsafe fn alloc_host_text(s: &str) -> *mut c_char {
    let bytes = s.as_bytes();
    let p = edk::host::alloc(bytes.len() + 1) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    if !bytes.is_empty() {
        ptr::copy_nonoverlapping(bytes.as_ptr(), p, bytes.len());
    }
    *p.add(bytes.len()) = 0;
    p as *mut c_char
}

unsafe fn alloc_host_bin(data: &[u8]) -> *mut u8 {
    let p = edk::host::alloc(8 + data.len()) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    ptr::write_unaligned(p as *mut i32, 1);
    ptr::write_unaligned(p.add(4) as *mut i32, data.len() as i32);
    if !data.is_empty() {
        ptr::copy_nonoverlapping(data.as_ptr(), p.add(8), data.len());
    }
    p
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

unsafe fn is_json_node_empty(n: *const JsonNode) -> bool {
    if n.is_null() {
        return true;
    }
    let r = &*n;
    match r.kind {
        JsonKind::NULL => true,
        JsonKind::ARRAY => r.arr_val.is_empty(),
        JsonKind::OBJECT => r.obj_entries.is_empty(),
        JsonKind::STRING => r.str_val.is_empty(),
        JsonKind::BYTES => r.bin_val.is_empty(),
        _ => false,
    }
}

unsafe fn elem_byte_size(f: &ReflectFieldDesc) -> usize {
    if f.elem_size > 0 {
        return f.elem_size as usize;
    }
    match f.type_kind {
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

// 1. Struct -> JsonNode (从结构)

unsafe fn array_field_to_node(
    f: &ReflectFieldDesc,
    arr_ptr: *const u8,
    omit_empty: bool,
    depth: usize,
) -> Option<NodePtr> {
    if arr_ptr.is_null() {
        if omit_empty {
            return None;
        }
        let mut arr = Box::new(JsonNode::new_null());
        arr.kind = JsonKind::ARRAY;
        return Some(NodePtr::from_owned(Box::into_raw(arr)));
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if !(1..=16).contains(&dims) {
        if omit_empty {
            return None;
        }
        let mut arr = Box::new(JsonNode::new_null());
        arr.kind = JsonKind::ARRAY;
        return Some(NodePtr::from_owned(Box::into_raw(arr)));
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
        return None;
    }
    let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
    let stride = elem_byte_size(f);
    let mut arr = Box::new(JsonNode::new_null());
    arr.kind = JsonKind::ARRAY;
    arr.arr_val.reserve(total);

    for i in 0..total {
        let ep = elem_base.add(i * stride);
        match f.type_kind {
            reflect_type::JSON => {
                let box_ptr = ptr::read_unaligned(ep as *const *const c_void);
                let ch = if box_ptr.is_null() {
                    ptr::null()
                } else {
                    *(box_ptr as *const *const JsonHandle)
                };
                if !ch.is_null() {
                    arr.arr_val.push(NodePtr::from_borrowed(as_node_const(ch)));
                } else {
                    arr.arr_val.push(NodePtr::new_null());
                }
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(ep as *const *const c_void);
                if child_ptr.is_null() || f.sub_desc.is_null() {
                    arr.arr_val.push(NodePtr::new_null());
                } else if let Some(n) = struct_to_node_inner(f.sub_desc, child_ptr, depth + 1) {
                    arr.arr_val.push(n);
                } else {
                    arr.arr_val.push(NodePtr::new_null());
                }
            }
            _ => {
                let mut item = Box::new(JsonNode::new_null());
                match f.type_kind {
                    reflect_type::BYTE => {
                        item.kind = JsonKind::INT64;
                        item.i64_val = *ep as i64;
                    }
                    reflect_type::SHORT => {
                        item.kind = JsonKind::INT64;
                        item.i64_val = ptr::read_unaligned(ep as *const i16) as i64;
                    }
                    reflect_type::UINT16 => {
                        item.kind = JsonKind::UINT64;
                        item.u64_val = ptr::read_unaligned(ep as *const u16) as u64;
                    }
                    reflect_type::INT => {
                        item.kind = JsonKind::INT64;
                        item.i64_val = ptr::read_unaligned(ep as *const i32) as i64;
                    }
                    reflect_type::UINT32 => {
                        item.kind = JsonKind::UINT64;
                        item.u64_val = ptr::read_unaligned(ep as *const u32) as u64;
                    }
                    reflect_type::INT64 => {
                        item.kind = JsonKind::INT64;
                        item.i64_val = ptr::read_unaligned(ep as *const i64);
                    }
                    reflect_type::UINT64 => {
                        item.kind = JsonKind::UINT64;
                        item.u64_val = ptr::read_unaligned(ep as *const u64);
                    }
                    reflect_type::INT_PTR => {
                        item.kind = JsonKind::INT64;
                        item.i64_val = ptr::read_unaligned(ep as *const isize) as i64;
                    }
                    reflect_type::UINT_PTR => {
                        item.kind = JsonKind::UINT64;
                        item.u64_val = ptr::read_unaligned(ep as *const usize) as u64;
                    }
                    reflect_type::FLOAT => {
                        item.kind = JsonKind::DOUBLE;
                        item.dbl_val = ptr::read_unaligned(ep as *const f32) as f64;
                    }
                    reflect_type::DOUBLE => {
                        item.kind = JsonKind::DOUBLE;
                        item.dbl_val = ptr::read_unaligned(ep as *const f64);
                    }
                    reflect_type::BOOL => {
                        item.kind = JsonKind::BOOL;
                        item.bool_val = ptr::read_unaligned(ep as *const Bool) != 0;
                    }
                    reflect_type::DATE_TIME => {
                        item.kind = JsonKind::STRING;
                        item.str_val =
                            datetime::format_datetime_utf8(ptr::read_unaligned(ep as *const f64), 1);
                    }
                    reflect_type::TEXT => {
                        let tp = ptr::read_unaligned(ep as *const *const c_char);
                        item.kind = JsonKind::STRING;
                        if !tp.is_null() {
                            item.str_val = CStr::from_ptr(tp).to_string_lossy().into_owned();
                        }
                    }
                    reflect_type::BIN => {
                        let bp = ptr::read_unaligned(ep as *const *const u8);
                        item.kind = JsonKind::BYTES;
                        let sp = edk::marshal::bin_to_slice(bp);
                        if !sp.is_empty() {
                            item.bin_val.extend_from_slice(sp);
                        }
                    }
                    _ => {}
                }
                arr.arr_val.push(NodePtr::from_owned(Box::into_raw(item)));
            }
        }
    }
    Some(NodePtr::from_owned(Box::into_raw(arr)))
}

unsafe fn struct_to_node_inner(
    desc_ptr: *const ReflectStructDesc,
    struct_ptr: *const c_void,
    depth: usize,
) -> Option<NodePtr> {
    if depth > MAX_STRUCT_DEPTH {
        set_last_error("结构体序列化嵌套层数超过上限");
        return None;
    }
    let (desc, field_stride) = validate_desc(desc_ptr)?;
    if struct_ptr.is_null() {
        return Some(NodePtr::new_null());
    }

    let base = struct_ptr as *const u8;
    let field_count = desc.field_count as usize;

    let mut obj = Box::new(JsonNode::new_null());
    obj.kind = JsonKind::OBJECT;
    obj.obj_entries.reserve(field_count);
    obj.obj_index.reserve(field_count);

    for fi in 0..field_count {
        let f = field_at(desc, field_stride, fi);
        if (f.flags & reflect_field_flag::IGNORE_JSON) != 0 {
            continue;
        }
        let key = field_json_key(f);
        if key.is_empty() {
            continue;
        }
        let omit_empty = (f.flags & reflect_field_flag::OMIT_EMPTY) != 0;
        let fp = base.add(f.offset as usize);

        if (f.flags & reflect_field_flag::IS_ARRAY) != 0 {
            let arr_ptr = ptr::read_unaligned(fp as *const *const u8);
            if let Some(arr_node) = array_field_to_node(f, arr_ptr, omit_empty, depth) {
                object_set_inplace(&mut *obj, key, arr_node);
            }
            continue;
        }

        let val_opt: Option<NodePtr> = match f.type_kind {
            reflect_type::BYTE => {
                // easycl promotes non-array i8 struct fields to 4-byte i32 slot.
                let v = (ptr::read_unaligned(fp as *const u32) & 0xFF) as u8;
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::INT64;
                    n.i64_val = v as i64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::SHORT => {
                let v = ptr::read_unaligned(fp as *const i32) as i16;
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::INT64;
                    n.i64_val = v as i64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::UINT16 => {
                let v = (ptr::read_unaligned(fp as *const u32) & 0xFFFF) as u16;
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::UINT64;
                    n.u64_val = v as u64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::INT => {
                let v = ptr::read_unaligned(fp as *const i32);
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::INT64;
                    n.i64_val = v as i64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::UINT32 => {
                let v = ptr::read_unaligned(fp as *const u32);
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::UINT64;
                    n.u64_val = v as u64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::INT64 => {
                let v = ptr::read_unaligned(fp as *const i64);
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::INT64;
                    n.i64_val = v;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::UINT64 => {
                let v = ptr::read_unaligned(fp as *const u64);
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::UINT64;
                    n.u64_val = v;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::INT_PTR => {
                let v = ptr::read_unaligned(fp as *const isize);
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::INT64;
                    n.i64_val = v as i64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::UINT_PTR => {
                let v = ptr::read_unaligned(fp as *const usize);
                if omit_empty && v == 0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::UINT64;
                    n.u64_val = v as u64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::FLOAT => {
                let v = ptr::read_unaligned(fp as *const f32);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::DOUBLE;
                    n.dbl_val = v as f64;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::DOUBLE => {
                let v = ptr::read_unaligned(fp as *const f64);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::DOUBLE;
                    n.dbl_val = v;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::BOOL => {
                let v = ptr::read_unaligned(fp as *const Bool) != 0;
                if omit_empty && !v {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::BOOL;
                    n.bool_val = v;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::DATE_TIME => {
                let v = ptr::read_unaligned(fp as *const f64);
                if omit_empty && v == 0.0 {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::STRING;
                    n.str_val = datetime::format_datetime_utf8(v, 1);
                    Some(NodePtr::from_owned(Box::into_raw(n)))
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
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::STRING;
                    n.str_val = s;
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::BIN => {
                let bp = ptr::read_unaligned(fp as *const *const u8);
                let sp = edk::marshal::bin_to_slice(bp);
                if omit_empty && sp.is_empty() {
                    None
                } else {
                    let mut n = Box::new(JsonNode::new_null());
                    n.kind = JsonKind::BYTES;
                    n.bin_val.extend_from_slice(sp);
                    Some(NodePtr::from_owned(Box::into_raw(n)))
                }
            }
            reflect_type::JSON => {
                let box_ptr = ptr::read_unaligned(fp as *const *const c_void);
                let ch = if box_ptr.is_null() {
                    ptr::null()
                } else {
                    *(box_ptr as *const *const JsonHandle)
                };
                let cn = as_node_const(ch);
                if omit_empty && is_json_node_empty(cn) {
                    None
                } else if cn.is_null() {
                    Some(NodePtr::new_null())
                } else {
                    Some(NodePtr::from_borrowed(cn))
                }
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(fp as *const *const c_void);
                if child_ptr.is_null() || f.sub_desc.is_null() {
                    if omit_empty {
                        None
                    } else {
                        Some(NodePtr::new_null())
                    }
                } else {
                    let child_node = struct_to_node_inner(f.sub_desc, child_ptr, depth + 1)?;
                    if omit_empty && is_json_node_empty(child_node.get()) {
                        None
                    } else {
                        Some(child_node)
                    }
                }
            }
            _ => None,
        };

        if let Some(val_node) = val_opt {
            object_set_inplace(&mut *obj, key, val_node);
        }
    }

    Some(NodePtr::from_owned(Box::into_raw(obj)))
}

/// Serializes `struct_ptr` (described by `desc`) into `*slot` as a JSON object.
pub unsafe fn from_struct_desc(
    slot: *mut *mut JsonHandle,
    desc: *const ReflectStructDesc,
    struct_ptr: *const c_void,
) -> bool {
    if slot.is_null() {
        return false;
    }
    let Some(node) = struct_to_node_inner(desc, struct_ptr, 0) else {
        return false;
    };
    let old = *slot;
    if !old.is_null() {
        dec_ref(as_node_const(old) as *mut JsonNode);
    }
    *slot = as_handle(node.release_raw());
    true
}

// 2. JsonNode -> Struct (到结构)

fn node_as_i64(n: &JsonNode) -> Option<i64> {
    match n.kind {
        JsonKind::INT64 => Some(n.i64_val),
        JsonKind::UINT64 => Some(n.u64_val as i64),
        JsonKind::DOUBLE => Some(n.dbl_val as i64),
        JsonKind::BOOL => Some(if n.bool_val { 1 } else { 0 }),
        JsonKind::STRING => n.str_val.trim().parse::<i64>().ok(),
        _ => None,
    }
}

fn node_as_u64(n: &JsonNode) -> Option<u64> {
    match n.kind {
        JsonKind::UINT64 => Some(n.u64_val),
        JsonKind::INT64 => Some(n.i64_val.max(0) as u64),
        JsonKind::DOUBLE => Some(n.dbl_val.max(0.0) as u64),
        JsonKind::BOOL => Some(if n.bool_val { 1 } else { 0 }),
        JsonKind::STRING => n.str_val.trim().parse::<u64>().ok(),
        _ => None,
    }
}

fn node_as_f64(n: &JsonNode) -> Option<f64> {
    match n.kind {
        JsonKind::DOUBLE => Some(n.dbl_val),
        JsonKind::INT64 => Some(n.i64_val as f64),
        JsonKind::UINT64 => Some(n.u64_val as f64),
        JsonKind::BOOL => Some(if n.bool_val { 1.0 } else { 0.0 }),
        JsonKind::STRING => n.str_val.trim().parse::<f64>().ok(),
        _ => None,
    }
}

fn node_as_bool(n: &JsonNode) -> Option<bool> {
    match n.kind {
        JsonKind::BOOL => Some(n.bool_val),
        JsonKind::INT64 => Some(n.i64_val != 0),
        JsonKind::UINT64 => Some(n.u64_val != 0),
        JsonKind::DOUBLE => Some(n.dbl_val != 0.0),
        JsonKind::STRING => {
            let s = n.str_val.trim();
            if s.eq_ignore_ascii_case("true") || s == "1" || s == "真" {
                Some(true)
            } else if s.eq_ignore_ascii_case("false") || s == "0" || s == "假" {
                Some(false)
            } else {
                None
            }
        }
        _ => None,
    }
}

fn node_as_string(n: &JsonNode) -> String {
    match n.kind {
        JsonKind::STRING => n.str_val.clone(),
        JsonKind::INT64 => n.i64_val.to_string(),
        JsonKind::UINT64 => n.u64_val.to_string(),
        JsonKind::DOUBLE => super::format_finite_f64(n.dbl_val),
        JsonKind::BOOL => if n.bool_val { "true" } else { "false" }.to_string(),
        JsonKind::BYTES => super::base64_encode(&n.bin_val),
        _ => String::new(),
    }
}

unsafe fn release_old_array(f: &ReflectFieldDesc, arr_ptr: *mut u8) {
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
        match f.type_kind {
            reflect_type::TEXT | reflect_type::BIN => {
                for i in 0..total {
                    let p = ptr::read_unaligned(elem_base.add(i * stride) as *const *mut c_void);
                    if !p.is_null() {
                        edk::host::free(p);
                    }
                }
            }
            reflect_type::JSON => {
                for i in 0..total {
                    let box_ptr = ptr::read_unaligned(
                        elem_base.add(i * stride) as *const *mut *mut JsonHandle,
                    );
                    if !box_ptr.is_null() {
                        let ch = *box_ptr;
                        if !ch.is_null() {
                            dec_ref(as_node_const(ch) as *mut JsonNode);
                        }
                        edk::host::free(box_ptr as *mut c_void);
                    }
                }
            }
            reflect_type::STRUCT => {
                for i in 0..total {
                    let slot = elem_base.add(i * stride) as *mut *mut c_void;
                    if !f.sub_desc.is_null() {
                        if let Some(rel) = (*f.sub_desc).release_fn {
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
    f: &ReflectFieldDesc,
    fp: *mut u8,
    val_node: &JsonNode,
    depth: usize,
) -> bool {
    if val_node.kind != JsonKind::ARRAY {
        return true;
    }
    let old_arr = ptr::read_unaligned(fp as *const *mut u8);
    if !old_arr.is_null() {
        release_old_array(f, old_arr);
        ptr::write_unaligned(fp as *mut *mut u8, ptr::null_mut());
    }

    let count = val_node.arr_val.len();
    let stride = elem_byte_size(f);
    let total_bytes = 8 + count.saturating_mul(stride);
    let new_arr = edk::host::alloc(total_bytes) as *mut u8;
    if new_arr.is_null() {
        set_last_error("结构体数组反序列化内存分配失败");
        return false;
    }
    ptr::write_bytes(new_arr, 0, total_bytes);
    ptr::write_unaligned(new_arr as *mut i32, 1);
    ptr::write_unaligned(new_arr.add(4) as *mut i32, count as i32);
    let elem_base = new_arr.add(8);

    for (i, item_ptr) in val_node.arr_val.iter().enumerate() {
        let ep = elem_base.add(i * stride);
        if item_ptr.is_null() {
            continue;
        }
        let item = &*item_ptr.get();
        match f.type_kind {
            reflect_type::BYTE => {
                if let Some(v) = node_as_i64(item) {
                    *ep = v as u8;
                }
            }
            reflect_type::SHORT => {
                if let Some(v) = node_as_i64(item) {
                    ptr::write_unaligned(ep as *mut i16, v as i16);
                }
            }
            reflect_type::UINT16 => {
                if let Some(v) = node_as_u64(item) {
                    ptr::write_unaligned(ep as *mut u16, v as u16);
                }
            }
            reflect_type::INT => {
                if let Some(v) = node_as_i64(item) {
                    ptr::write_unaligned(ep as *mut i32, v as i32);
                }
            }
            reflect_type::UINT32 => {
                if let Some(v) = node_as_u64(item) {
                    ptr::write_unaligned(ep as *mut u32, v as u32);
                }
            }
            reflect_type::INT64 => {
                if let Some(v) = node_as_i64(item) {
                    ptr::write_unaligned(ep as *mut i64, v);
                }
            }
            reflect_type::UINT64 => {
                if let Some(v) = node_as_u64(item) {
                    ptr::write_unaligned(ep as *mut u64, v);
                }
            }
            reflect_type::INT_PTR => {
                if let Some(v) = node_as_i64(item) {
                    ptr::write_unaligned(ep as *mut isize, v as isize);
                }
            }
            reflect_type::UINT_PTR => {
                if let Some(v) = node_as_u64(item) {
                    ptr::write_unaligned(ep as *mut usize, v as usize);
                }
            }
            reflect_type::FLOAT => {
                if let Some(v) = node_as_f64(item) {
                    ptr::write_unaligned(ep as *mut f32, v as f32);
                }
            }
            reflect_type::DOUBLE => {
                if let Some(v) = node_as_f64(item) {
                    ptr::write_unaligned(ep as *mut f64, v);
                }
            }
            reflect_type::BOOL => {
                if let Some(v) = node_as_bool(item) {
                    ptr::write_unaligned(ep as *mut Bool, if v { 1 } else { 0 });
                }
            }
            reflect_type::DATE_TIME => {
                let d = if item.kind == JsonKind::STRING {
                    datetime::parse_datetime_utf8(&item.str_val).unwrap_or(0.0)
                } else {
                    node_as_f64(item).unwrap_or(0.0)
                };
                ptr::write_unaligned(ep as *mut f64, d);
            }
            reflect_type::TEXT => {
                if item.kind != JsonKind::NULL {
                    let s = node_as_string(item);
                    ptr::write_unaligned(ep as *mut *mut c_char, alloc_host_text(&s));
                }
            }
            reflect_type::BIN => {
                let bytes_owned;
                let data: &[u8] = if item.kind == JsonKind::BYTES {
                    &item.bin_val
                } else if item.kind == JsonKind::STRING {
                    if let Some(dec) = base64_decode_opt(&item.str_val) {
                        bytes_owned = dec;
                        &bytes_owned
                    } else {
                        item.str_val.as_bytes()
                    }
                } else {
                    &[]
                };
                if !data.is_empty() {
                    ptr::write_unaligned(ep as *mut *mut u8, alloc_host_bin(data));
                }
            }
            reflect_type::JSON => {
                let box_ptr =
                    edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
                if !box_ptr.is_null() {
                    let raw_n = item_ptr.get();
                    add_ref(raw_n);
                    *box_ptr = as_handle(raw_n);
                    ptr::write_unaligned(ep as *mut *mut *mut JsonHandle, box_ptr);
                }
            }
            reflect_type::STRUCT => {
                if !f.sub_desc.is_null() {
                    let slot = ep as *mut *mut c_void;
                    if let Some(new_fn) = (*f.sub_desc).new_fn {
                        new_fn(slot);
                    } else if (*f.sub_desc).byte_size > 0 {
                        let mem = edk::host::alloc((*f.sub_desc).byte_size as usize);
                        if !mem.is_null() {
                            ptr::write_bytes(mem as *mut u8, 0, (*f.sub_desc).byte_size as usize);
                        }
                        ptr::write_unaligned(slot, mem);
                    }
                    let child = ptr::read_unaligned(slot);
                    if !child.is_null() && item.kind == JsonKind::OBJECT {
                        if !node_to_struct_inner(item, f.sub_desc, child, depth + 1) {
                            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
                            return false;
                        }
                    }
                }
            }
            _ => {}
        }
    }
    ptr::write_unaligned(fp as *mut *mut u8, new_arr);
    true
}

unsafe fn node_to_struct_inner(
    node: &JsonNode,
    desc_ptr: *const ReflectStructDesc,
    struct_ptr: *mut c_void,
    depth: usize,
) -> bool {
    if depth > MAX_STRUCT_DEPTH {
        set_last_error("结构体反序列化嵌套层数超过上限");
        return false;
    }
    let Some((desc, field_stride)) = validate_desc(desc_ptr) else {
        return false;
    };
    if struct_ptr.is_null() {
        set_last_error("目标结构体指针为空");
        return false;
    }
    if node.kind != JsonKind::OBJECT {
        set_last_error("JSON 节点不是对象，无法反序列化到结构体");
        return false;
    }

    let base = struct_ptr as *mut u8;
    let field_count = desc.field_count as usize;

    for fi in 0..field_count {
        let f = field_at(desc, field_stride, fi);
        if (f.flags & (reflect_field_flag::IGNORE_JSON | reflect_field_flag::READ_ONLY)) != 0 {
            continue;
        }
        let key = field_json_key(f);
        if key.is_empty() {
            continue;
        }
        let Some(&idx) = node.obj_index.get(key) else {
            if (f.flags & reflect_field_flag::REQUIRED) != 0 {
                set_last_error(&format!("缺少必填 JSON 字段: {key}"));
                return false;
            }
            continue;
        };
        let val_ptr = &node.obj_entries[idx].1;
        if val_ptr.is_null() {
            continue;
        }
        let val = &*val_ptr.get();
        let fp = base.add(f.offset as usize);

        if (f.flags & reflect_field_flag::IS_ARRAY) != 0 {
            if !write_array_field(f, fp, val, depth) {
                return false;
            }
            continue;
        }

        if val.kind == JsonKind::NULL {
            match f.type_kind {
                reflect_type::BYTE
                | reflect_type::SHORT
                | reflect_type::UINT16
                | reflect_type::INT
                | reflect_type::UINT32
                | reflect_type::BOOL => ptr::write_unaligned(fp as *mut i32, 0),
                reflect_type::INT64 | reflect_type::UINT64 => {
                    ptr::write_unaligned(fp as *mut i64, 0)
                }
                reflect_type::INT_PTR | reflect_type::UINT_PTR => {
                    ptr::write_unaligned(fp as *mut usize, 0)
                }
                reflect_type::FLOAT => ptr::write_unaligned(fp as *mut f32, 0.0),
                reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                    ptr::write_unaligned(fp as *mut f64, 0.0)
                }
                reflect_type::TEXT | reflect_type::BIN => {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        edk::host::free(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
                }
                reflect_type::JSON => {
                    let box_ptr = ptr::read_unaligned(fp as *const *mut *mut JsonHandle);
                    if !box_ptr.is_null() {
                        let old = *box_ptr;
                        if !old.is_null() {
                            dec_ref(as_node_const(old) as *mut JsonNode);
                            *box_ptr = ptr::null_mut();
                        }
                    }
                }
                _ => {}
            }
            continue;
        }

        match f.type_kind {
            reflect_type::BYTE => {
                if let Some(v) = node_as_i64(val) {
                    ptr::write_unaligned(fp as *mut u32, (v as u8) as u32);
                }
            }
            reflect_type::SHORT => {
                if let Some(v) = node_as_i64(val) {
                    ptr::write_unaligned(fp as *mut i32, (v as i16) as i32);
                }
            }
            reflect_type::UINT16 => {
                if let Some(v) = node_as_u64(val) {
                    ptr::write_unaligned(fp as *mut u32, (v as u16) as u32);
                }
            }
            reflect_type::INT => {
                if let Some(v) = node_as_i64(val) {
                    ptr::write_unaligned(fp as *mut i32, v as i32);
                }
            }
            reflect_type::UINT32 => {
                if let Some(v) = node_as_u64(val) {
                    ptr::write_unaligned(fp as *mut u32, v as u32);
                }
            }
            reflect_type::INT64 => {
                if let Some(v) = node_as_i64(val) {
                    ptr::write_unaligned(fp as *mut i64, v);
                }
            }
            reflect_type::UINT64 => {
                if let Some(v) = node_as_u64(val) {
                    ptr::write_unaligned(fp as *mut u64, v);
                }
            }
            reflect_type::INT_PTR => {
                if let Some(v) = node_as_i64(val) {
                    ptr::write_unaligned(fp as *mut isize, v as isize);
                }
            }
            reflect_type::UINT_PTR => {
                if let Some(v) = node_as_u64(val) {
                    ptr::write_unaligned(fp as *mut usize, v as usize);
                }
            }
            reflect_type::FLOAT => {
                if let Some(v) = node_as_f64(val) {
                    ptr::write_unaligned(fp as *mut f32, v as f32);
                }
            }
            reflect_type::DOUBLE => {
                if let Some(v) = node_as_f64(val) {
                    ptr::write_unaligned(fp as *mut f64, v);
                }
            }
            reflect_type::BOOL => {
                if let Some(v) = node_as_bool(val) {
                    ptr::write_unaligned(fp as *mut Bool, if v { 1 } else { 0 });
                }
            }
            reflect_type::DATE_TIME => {
                let d = if val.kind == JsonKind::STRING {
                    datetime::parse_datetime_utf8(&val.str_val).unwrap_or(0.0)
                } else {
                    node_as_f64(val).unwrap_or(0.0)
                };
                ptr::write_unaligned(fp as *mut f64, d);
            }
            reflect_type::TEXT => {
                let old = ptr::read_unaligned(fp as *const *mut c_void);
                if !old.is_null() {
                    edk::host::free(old);
                }
                let s = node_as_string(val);
                let new_p = if s.is_empty() {
                    ptr::null_mut()
                } else {
                    alloc_host_text(&s)
                };
                ptr::write_unaligned(fp as *mut *mut c_char, new_p);
            }
            reflect_type::BIN => {
                let old = ptr::read_unaligned(fp as *const *mut c_void);
                if !old.is_null() {
                    edk::host::free(old);
                }
                let owned;
                let data: &[u8] = if val.kind == JsonKind::BYTES {
                    &val.bin_val
                } else if val.kind == JsonKind::STRING {
                    if let Some(dec) = base64_decode_opt(&val.str_val) {
                        owned = dec;
                        &owned
                    } else {
                        val.str_val.as_bytes()
                    }
                } else {
                    &[]
                };
                let new_p = if data.is_empty() {
                    ptr::null_mut()
                } else {
                    alloc_host_bin(data)
                };
                ptr::write_unaligned(fp as *mut *mut u8, new_p);
            }
            reflect_type::JSON => {
                let mut box_ptr = ptr::read_unaligned(fp as *const *mut *mut JsonHandle);
                if box_ptr.is_null() {
                    box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
                    if box_ptr.is_null() {
                        set_last_error("JSON 成员内存分配失败");
                        return false;
                    }
                    *box_ptr = ptr::null_mut();
                    ptr::write_unaligned(fp as *mut *mut *mut JsonHandle, box_ptr);
                }
                let old = *box_ptr;
                if !old.is_null() {
                    dec_ref(as_node_const(old) as *mut JsonNode);
                }
                let raw_n = val_ptr.get();
                add_ref(raw_n);
                *box_ptr = as_handle(raw_n);
            }
            reflect_type::STRUCT => {
                if !f.sub_desc.is_null() && val.kind == JsonKind::OBJECT {
                    let slot = fp as *mut *mut c_void;
                    let mut child = ptr::read_unaligned(slot);
                    if child.is_null() {
                        if let Some(new_fn) = (*f.sub_desc).new_fn {
                            new_fn(slot);
                            child = ptr::read_unaligned(slot);
                        } else if (*f.sub_desc).byte_size > 0 {
                            let mem = edk::host::alloc((*f.sub_desc).byte_size as usize);
                            if !mem.is_null() {
                                ptr::write_bytes(
                                    mem as *mut u8,
                                    0,
                                    (*f.sub_desc).byte_size as usize,
                                );
                            }
                            ptr::write_unaligned(slot, mem);
                            child = mem;
                        }
                    }
                    if !child.is_null()
                        && !node_to_struct_inner(val, f.sub_desc, child, depth + 1)
                    {
                        return false;
                    }
                }
            }
            _ => {}
        }
    }

    true
}

/// Deserializes JSON handle `h` into `struct_ptr` (described by `desc`).
pub unsafe fn to_struct_desc(
    h: *const JsonHandle,
    desc: *const ReflectStructDesc,
    struct_ptr: *mut c_void,
) -> bool {
    let n = as_node_const(h);
    if n.is_null() {
        set_last_error("JSON 对象为空，无法反序列化到结构体");
        return false;
    }
    node_to_struct_inner(&*n, desc, struct_ptr, 0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::json::{abi_impl, serialize};
    use core::mem::offset_of;

    #[repr(C, packed)]
    struct TestAddr {
        city: *mut c_char,
        zip: i32,
    }

    #[repr(C, packed)]
    struct TestUser {
        name: *mut c_char,
        secret: *mut c_char,
        nick: *mut c_char,
        age: i32,
        level_byte: u32, // promoted 4-byte i32 slot in packed struct!
        active: Bool,
        addr: *mut TestAddr,
        scores: *mut u8,
    }

    unsafe extern "C" fn test_addr_new(slot: *mut *mut c_void) {
        let p = edk::host::alloc(size_of::<TestAddr>()) as *mut TestAddr;
        ptr::write_bytes(p as *mut u8, 0, size_of::<TestAddr>());
        *slot = p as *mut c_void;
    }

    unsafe extern "C" fn test_addr_release(slot: *mut *mut c_void) {
        let p = *slot as *mut TestAddr;
        if !p.is_null() {
            let city = ptr::read_unaligned(ptr::addr_of!((*p).city));
            if !city.is_null() {
                edk::host::free(city as *mut c_void);
            }
            edk::host::free(p as *mut c_void);
            *slot = ptr::null_mut();
        }
    }

    #[test]
    fn struct_json_roundtrip_with_attrs_and_nested_and_array() {
        let _lock = crate::TEST_HOST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        extern "C" {
            fn malloc(size: usize) -> *mut c_void;
            fn free(p: *mut c_void);
        }
        unsafe extern "system" fn mock_alloc_notify(
            msg: edk::abi::NotifySys,
            p1: edk::abi::NotifyParam,
            _p2: edk::abi::NotifyParam,
        ) -> edk::abi::NotifyRet {
            if msg == edk::abi::NotifySys::NRS_MALLOC {
                return malloc(p1.max(1)) as usize;
            }
            if msg == edk::abi::NotifySys::NRS_MFREE {
                if p1 != 0 {
                    free(p1 as *mut c_void);
                }
                return 0;
            }
            0
        }
        let prev_notify = edk::host::get_notify_sys();
        edk::host::set_notify_sys(Some(mock_alloc_notify));
        let addr_fields = [
            ReflectFieldDesc {
                name_utf8: c"城市".as_ptr(),
                json_name_utf8: c"city".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestAddr, city) as u32,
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
                offset: offset_of!(TestAddr, zip) as u32,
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
        let addr_desc = ReflectStructDesc {
            name_utf8: c"地址".as_ptr(),
            fields: addr_fields.as_ptr(),
            new_fn: Some(test_addr_new),
            release_fn: Some(test_addr_release),
            abi_version: REFLECT_ABI_VERSION,
            struct_size: size_of::<ReflectStructDesc>() as u32,
            type_id: 0x4100_0002,
            byte_size: size_of::<TestAddr>() as u32,
            field_count: addr_fields.len() as u32,
            flags: 0,
            attrs: ptr::null(),
            attr_count: 0,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };
        let user_fields = [
            ReflectFieldDesc {
                name_utf8: c"姓名".as_ptr(),
                json_name_utf8: c"user_name".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, name) as u32,
                elem_size: size_of::<*mut c_char>() as u32,
                flags: reflect_field_flag::REQUIRED,
                type_kind: reflect_type::TEXT,
                array_dims: 0,
                reserved: 0,
                attrs: ptr::null(),
                attr_count: 0,
                reserved2: 0,
            },
            ReflectFieldDesc {
                name_utf8: c"密码".as_ptr(),
                json_name_utf8: c"密码".as_ptr(),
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
                name_utf8: c"昵称".as_ptr(),
                json_name_utf8: c"nick".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, nick) as u32,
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
                name_utf8: c"年龄".as_ptr(),
                json_name_utf8: c"age".as_ptr(),
                sub_desc: ptr::null(),
                offset: offset_of!(TestUser, age) as u32,
                elem_size: 4,
                flags: 0,
                type_kind: reflect_type::INT,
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
                name_utf8: c"地址".as_ptr(),
                json_name_utf8: c"address".as_ptr(),
                sub_desc: &addr_desc,
                offset: offset_of!(TestUser, addr) as u32,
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
                name_utf8: c"分数".as_ptr(),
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
            type_id: 0x4100_0001,
            byte_size: size_of::<TestUser>() as u32,
            field_count: user_fields.len() as u32,
            flags: 0,
            attrs: ptr::null(),
            attr_count: 0,
            field_size: size_of::<ReflectFieldDesc>() as u32,
        };

        unsafe {
            let mut addr = TestAddr {
                city: alloc_host_text("大连"),
                zip: 116001,
            };
            let scores_ary = edk::host::alloc(8 + 3 * 4) as *mut u8;
            ptr::write_unaligned(scores_ary as *mut i32, 1);
            ptr::write_unaligned(scores_ary.add(4) as *mut i32, 3);
            ptr::write_unaligned(scores_ary.add(8) as *mut i32, 90);
            ptr::write_unaligned(scores_ary.add(12) as *mut i32, 95);
            ptr::write_unaligned(scores_ary.add(16) as *mut i32, 100);

            let u1 = TestUser {
                name: alloc_host_text("张三"),
                secret: alloc_host_text("top_secret"),
                nick: ptr::null_mut(), // empty -> omitted by OMIT_EMPTY
                age: 28,
                level_byte: 7,
                active: 1,
                addr: &mut addr,
                scores: scores_ary,
            };

            let mut jslot: *mut JsonHandle = ptr::null_mut();
            assert!(from_struct_desc(
                &mut jslot,
                &user_desc,
                &u1 as *const TestUser as *const c_void
            ));
            let mut out = String::new();
            assert!(serialize(jslot, 0, |s| out.push_str(s)));
            assert_eq!(
                out,
                r#"{"user_name":"张三","age":28,"level":7,"active":true,"address":{"city":"大连","zip":116001},"scores":[90,95,100]}"#
            );

            // Round-trip back into a brand-new zeroed TestUser (nested TestAddr allocated via new_fn!)
            let mut u2 = TestUser {
                name: ptr::null_mut(),
                secret: alloc_host_text("keep_me"),
                nick: ptr::null_mut(),
                age: 0,
                level_byte: 0,
                active: 0,
                addr: ptr::null_mut(),
                scores: ptr::null_mut(),
            };
            assert!(to_struct_desc(
                jslot,
                &user_desc,
                &mut u2 as *mut TestUser as *mut c_void
            ));
            let u2_name = ptr::read_unaligned(ptr::addr_of!(u2.name));
            let u2_secret = ptr::read_unaligned(ptr::addr_of!(u2.secret));
            let u2_age = ptr::read_unaligned(ptr::addr_of!(u2.age));
            let u2_lvl = ptr::read_unaligned(ptr::addr_of!(u2.level_byte));
            let u2_act = ptr::read_unaligned(ptr::addr_of!(u2.active));
            let u2_addr = ptr::read_unaligned(ptr::addr_of!(u2.addr));
            let u2_scores = ptr::read_unaligned(ptr::addr_of!(u2.scores));
            assert_eq!(CStr::from_ptr(u2_name).to_str().unwrap(), "张三");
            assert_eq!(CStr::from_ptr(u2_secret).to_str().unwrap(), "keep_me");
            assert_eq!((u2_age, u2_lvl, u2_act), (28, 7, 1));
            assert!(!u2_addr.is_null());
            let c2 = ptr::read_unaligned(ptr::addr_of!((*u2_addr).city));
            let z2 = ptr::read_unaligned(ptr::addr_of!((*u2_addr).zip));
            assert_eq!(CStr::from_ptr(c2).to_str().unwrap(), "大连");
            assert_eq!(z2, 116001);
            assert!(!u2_scores.is_null());
            assert_eq!(ptr::read_unaligned(u2_scores as *const i32), 1);
            assert_eq!(ptr::read_unaligned(u2_scores.add(4) as *const i32), 3);
            assert_eq!(ptr::read_unaligned(u2_scores.add(8) as *const i32), 90);
            assert_eq!(ptr::read_unaligned(u2_scores.add(16) as *const i32), 100);

            // Missing REQUIRED field must fail cleanly
            let mut bad_slot: *mut JsonHandle = ptr::null_mut();
            let bad_json = b"{\"age\":10}";
            assert_ne!(
                abi_impl::parse(
                    &mut bad_slot,
                    bad_json.as_ptr() as *const c_char,
                    bad_json.len(),
                    None,
                    ptr::null_mut(),
                ),
                0
            );
            assert!(!to_struct_desc(
                bad_slot,
                &user_desc,
                &mut u2 as *mut TestUser as *mut c_void
            ));

            // Cleanup
            abi_impl::release(jslot);
            abi_impl::release(bad_slot);
            edk::host::free(ptr::read_unaligned(ptr::addr_of!(u1.name)) as *mut c_void);
            edk::host::free(ptr::read_unaligned(ptr::addr_of!(u1.secret)) as *mut c_void);
            edk::host::free(ptr::read_unaligned(ptr::addr_of!(addr.city)) as *mut c_void);
            edk::host::free(ptr::read_unaligned(ptr::addr_of!(u1.scores)) as *mut c_void);
            edk::host::free(u2_name as *mut c_void);
            edk::host::free(u2_secret as *mut c_void);
            let mut addr_slot = u2_addr as *mut c_void;
            test_addr_release(&mut addr_slot);
            edk::host::free(u2_scores as *mut c_void);
        }
        edk::host::set_notify_sys(prev_notify);
    }
}
