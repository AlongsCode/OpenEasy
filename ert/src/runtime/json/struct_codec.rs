//! Zero-reflection Struct <-> JSON codec driven by `edk::abi::ReflectStructDesc`.
//! Layout specification (mirrors `easycl/src/codegen/llvm/records.cpp` & `edk/include/edk/reflect.hpp`):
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
    as_handle, as_node_const, dec_ref, object_set_inplace, set_last_error, JsonNode, NodePtr,
};
use crate::runtime::datetime;

pub(self) const MAX_STRUCT_DEPTH: usize = 64;

#[inline]
unsafe fn cstr_opt<'a>(p: *const c_char) -> &'a str {
    if p.is_null() {
        return "";
    }
    CStr::from_ptr(p).to_str().unwrap_or("")
}

#[inline]
pub(self) unsafe fn field_json_key<'a>(f: &ReflectFieldDesc) -> &'a str {
    let k = cstr_opt(f.json_name_utf8);
    if !k.is_empty() {
        k
    } else {
        cstr_opt(f.name_utf8)
    }
}

#[inline]
pub(self) unsafe fn validate_desc(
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
pub(self) unsafe fn field_at<'a>(desc: &'a ReflectStructDesc, stride: usize, idx: usize) -> &'a ReflectFieldDesc {
    let base = (desc.fields as *const u8).add(idx * stride);
    &*(base as *const ReflectFieldDesc)
}

pub(self) unsafe fn alloc_host_text(s: &str) -> *mut c_char {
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

pub(self) unsafe fn alloc_host_bin(data: &[u8]) -> *mut u8 {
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

pub(self) fn base64_decode_opt(s: &str) -> Option<Vec<u8>> {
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

pub(self) unsafe fn elem_byte_size(f: &ReflectFieldDesc) -> usize {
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


mod decode;
#[cfg(test)]
mod tests;

pub use decode::to_struct_desc;
