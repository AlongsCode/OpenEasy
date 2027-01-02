use core::ffi::{c_char, c_void};
use core::ptr;
use core::slice;

use edk::abi::{Bool, Byte, JsonHandle, JsonKind, PfnJsonSink};

use super::*;
pub use super::abi_path::*;
use crate::runtime::ffi_guard::{guard_or, guard_void};

pub unsafe extern "C" fn create_null() -> *mut JsonHandle {
    guard_or(ptr::null_mut(), || as_handle(JsonNode::alloc_null()))
}

pub unsafe extern "C" fn retain(h: *mut JsonHandle) -> *mut JsonHandle {
    guard_or(ptr::null_mut(), || {
        add_ref(as_node(h));
        h
    })
}

pub unsafe extern "C" fn release(h: *mut JsonHandle) {
    guard_void(|| dec_ref(as_node(h)));
}

pub unsafe extern "C" fn deep_clone(h: *const JsonHandle) -> *mut JsonHandle {
    guard_or(ptr::null_mut(), || {
        as_handle(JsonNode::deep_clone(as_node_const(h)))
    })
}

pub unsafe extern "C" fn detach(h: *mut JsonHandle) -> *mut JsonHandle {
    guard_or(ptr::null_mut(), || {
        let mut slot = h;
        let _ = detach_slot(&mut slot);
        slot
    })
}

pub unsafe extern "C" fn kind(h: *const JsonHandle) -> JsonKind {
    guard_or(JsonKind::NULL, || {
        let n = as_node_const(h);
        if n.is_null() {
            JsonKind::NULL
        } else {
            (*n).kind
        }
    })
}

pub unsafe extern "C" fn size(h: *const JsonHandle) -> usize {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        if node.kind == JsonKind::OBJECT {
            node.obj_entries.len()
        } else if node.kind == JsonKind::ARRAY {
            node.arr_val.len()
        } else {
            0
        }
    })
}

pub unsafe extern "C" fn equals(a: *const JsonHandle, b: *const JsonHandle) -> Bool {
    guard_or(0, || {
        if nodes_equal(as_node_const(a), as_node_const(b)) {
            1
        } else {
            0
        }
    })
}

pub unsafe extern "C" fn parse(
    slot: *mut *mut JsonHandle,
    utf8: *const c_char,
    len: usize,
    err_cb: Option<PfnJsonSink>,
    err_ctx: *mut c_void,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() {
            return 0;
        }
        let input = slice_from_raw_c(utf8, len);
        match codec::parse(input) {
            Ok(parsed) => {
                clear_last_error();
                dec_ref(as_node(*slot));
                *slot = as_handle(parsed.release_raw());
                1
            }
            Err(err) => {
                set_last_error(&err);
                emit_sink(err_cb, err_ctx, err.as_bytes());
                0
            }
        }
    })
}

pub unsafe extern "C" fn stringify(
    h: *const JsonHandle,
    indent: i32,
    out_cb: Option<PfnJsonSink>,
    out_ctx: *mut c_void,
) -> Bool {
    guard_or(0, || {
        serialize(h, indent, |s| emit_sink(out_cb, out_ctx, s.as_bytes())) as Bool
    })
}

pub unsafe extern "C" fn set_null(slot: *mut *mut JsonHandle) {
    guard_void(|| {
        if slot.is_null() {
            return;
        }
        dec_ref(as_node(*slot));
        *slot = ptr::null_mut();
    });
}

pub unsafe extern "C" fn set_bool(slot: *mut *mut JsonHandle, v: Bool) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::BOOL);
            (*n).bool_val = v != 0;
        }
    });
}

pub unsafe extern "C" fn set_i64(slot: *mut *mut JsonHandle, v: i64) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::INT64);
            (*n).i64_val = v;
        }
    });
}

pub unsafe extern "C" fn set_u64(slot: *mut *mut JsonHandle, v: u64) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::UINT64);
            (*n).u64_val = v;
        }
    });
}

pub unsafe extern "C" fn set_double(slot: *mut *mut JsonHandle, v: f64) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::DOUBLE);
            (*n).dbl_val = v;
        }
    });
}

pub unsafe extern "C" fn set_string(
    slot: *mut *mut JsonHandle,
    utf8: *const c_char,
    len: usize,
) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::STRING);
            if !utf8.is_null() && len > 0 {
                (*n).str_val = str_from_raw_c(utf8, len);
            }
        }
    });
}

pub unsafe extern "C" fn set_bytes(
    slot: *mut *mut JsonHandle,
    data: *const Byte,
    len: usize,
) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::BYTES);
            if !data.is_null() && len > 0 {
                (*n).bin_val.extend_from_slice(slice::from_raw_parts(data, len));
            }
        }
    });
}

pub unsafe extern "C" fn set_empty_array(slot: *mut *mut JsonHandle) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::ARRAY);
        }
    });
}

pub unsafe extern "C" fn set_empty_object(slot: *mut *mut JsonHandle) {
    guard_void(|| {
        let n = detach_slot(slot);
        if !n.is_null() {
            (*n).reset_payload(JsonKind::OBJECT);
        }
    });
}

pub unsafe extern "C" fn get_bool(h: *const JsonHandle, out: *mut Bool) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::BOOL => {
                *out = if node.bool_val { 1 } else { 0 };
                1
            }
            JsonKind::INT64 => {
                *out = if node.i64_val != 0 { 1 } else { 0 };
                1
            }
            JsonKind::UINT64 => {
                *out = if node.u64_val != 0 { 1 } else { 0 };
                1
            }
            JsonKind::DOUBLE => {
                *out = if node.dbl_val != 0.0 && !node.dbl_val.is_nan() {
                    1
                } else {
                    0
                };
                1
            }
            JsonKind::STRING => match node.str_val.as_str() {
                "true" | "1" | "真" | "TRUE" => {
                    *out = 1;
                    1
                }
                "false" | "0" | "假" | "FALSE" | "" => {
                    *out = 0;
                    1
                }
                _ => 0,
            },
            _ => 0,
        }
    })
}

pub unsafe extern "C" fn get_i64(h: *const JsonHandle, out: *mut i64) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::INT64 => {
                *out = node.i64_val;
                1
            }
            JsonKind::UINT64 => {
                *out = node.u64_val as i64;
                1
            }
            JsonKind::DOUBLE => {
                *out = node.dbl_val as i64;
                1
            }
            JsonKind::BOOL => {
                *out = if node.bool_val { 1 } else { 0 };
                1
            }
            JsonKind::STRING => {
                if let Some(iv) = parse_strict_i64(&node.str_val) {
                    *out = iv;
                    return 1;
                }
                if let Some(dv) = parse_strict_f64(&node.str_val) {
                    *out = dv as i64;
                    return 1;
                }
                0
            }
            _ => 0,
        }
    })
}

pub unsafe extern "C" fn get_u64(h: *const JsonHandle, out: *mut u64) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::UINT64 => {
                *out = node.u64_val;
                1
            }
            JsonKind::INT64 => {
                *out = node.i64_val as u64;
                1
            }
            JsonKind::DOUBLE => {
                *out = node.dbl_val as u64;
                1
            }
            JsonKind::BOOL => {
                *out = if node.bool_val { 1 } else { 0 };
                1
            }
            JsonKind::STRING => {
                if let Some(uv) = parse_strict_u64(&node.str_val) {
                    *out = uv;
                    return 1;
                }
                0
            }
            _ => 0,
        }
    })
}

pub unsafe extern "C" fn get_double(h: *const JsonHandle, out: *mut f64) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() || out.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::DOUBLE => {
                *out = node.dbl_val;
                1
            }
            JsonKind::INT64 => {
                *out = node.i64_val as f64;
                1
            }
            JsonKind::UINT64 => {
                *out = node.u64_val as f64;
                1
            }
            JsonKind::BOOL => {
                *out = if node.bool_val { 1.0 } else { 0.0 };
                1
            }
            JsonKind::STRING => {
                if let Some(dv) = parse_strict_f64(&node.str_val) {
                    *out = dv;
                    return 1;
                }
                0
            }
            _ => 0,
        }
    })
}

pub unsafe extern "C" fn get_string(
    h: *const JsonHandle,
    out_cb: Option<PfnJsonSink>,
    out_ctx: *mut c_void,
) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        match node.kind {
            JsonKind::STRING => {
                emit_sink(out_cb, out_ctx, node.str_val.as_bytes());
                1
            }
            JsonKind::BOOL => {
                emit_sink(
                    out_cb,
                    out_ctx,
                    if node.bool_val { b"true" } else { b"false" },
                );
                1
            }
            JsonKind::INT64 => {
                let s = node.i64_val.to_string();
                emit_sink(out_cb, out_ctx, s.as_bytes());
                1
            }
            JsonKind::UINT64 => {
                let s = node.u64_val.to_string();
                emit_sink(out_cb, out_ctx, s.as_bytes());
                1
            }
            JsonKind::DOUBLE => {
                if !node.dbl_val.is_finite() {
                    return 0;
                }
                let s = format_finite_f64(node.dbl_val);
                emit_sink(out_cb, out_ctx, s.as_bytes());
                1
            }
            JsonKind::BYTES => {
                let b64 = base64_encode(&node.bin_val);
                emit_sink(out_cb, out_ctx, b64.as_bytes());
                1
            }
            JsonKind::ARRAY | JsonKind::OBJECT => stringify(h, 0, out_cb, out_ctx),
            _ => 0,
        }
    })
}

pub unsafe extern "C" fn get_bytes(
    h: *const JsonHandle,
    out_cb: Option<PfnJsonSink>,
    out_ctx: *mut c_void,
) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        if node.kind == JsonKind::BYTES {
            emit_sink(out_cb, out_ctx, &node.bin_val);
            return 1;
        }
        if node.kind == JsonKind::STRING {
            emit_sink(out_cb, out_ctx, node.str_val.as_bytes());
            return 1;
        }
        0
    })
}

pub unsafe extern "C" fn obj_has(
    h: *const JsonHandle,
    key: *const c_char,
    klen: usize,
) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() || (*n).kind != JsonKind::OBJECT {
            return 0;
        }
        let ks = str_from_raw_c(key, klen);
        if (*n).obj_index.contains_key(&ks) {
            1
        } else {
            0
        }
    })
}

pub unsafe extern "C" fn obj_get(
    h: *const JsonHandle,
    key: *const c_char,
    klen: usize,
) -> *const JsonHandle {
    guard_or(ptr::null(), || {
        let n = as_node_const(h);
        if n.is_null() {
            return ptr::null();
        }
        let node = &*n;
        if node.kind != JsonKind::OBJECT {
            return ptr::null();
        }
        let ks = str_from_raw_c(key, klen);
        let Some(&idx) = node.obj_index.get(&ks) else {
            return ptr::null();
        };
        as_handle_const(node.obj_entries[idx].1.get())
    })
}

pub unsafe extern "C" fn obj_set(
    slot: *mut *mut JsonHandle,
    key: *const c_char,
    klen: usize,
    val: *const JsonHandle,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::OBJECT {
            return 0;
        }
        // Retain val BEFORE detach_slot so self-assignment (j.Set("self", j)) triggers COW safely!
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = detach_slot(slot);
        if n.is_null() {
            return 0;
        }
        let ks = str_from_raw_c(key, klen);
        object_set_inplace(n, &ks, v);
        1
    })
}

pub unsafe extern "C" fn obj_remove(
    slot: *mut *mut JsonHandle,
    key: *const c_char,
    klen: usize,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() || (*slot).is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if cur.is_null() || (*cur).kind != JsonKind::OBJECT {
            return 0;
        }
        let ks = str_from_raw_c(key, klen);
        if !(*cur).obj_index.contains_key(&ks) {
            return 0;
        }
        let n = detach_slot(slot);
        if object_remove_inplace(n, &ks) {
            1
        } else {
            0
        }
    })
}

pub unsafe extern "C" fn obj_key_at(
    h: *const JsonHandle,
    index: usize,
    out_cb: Option<PfnJsonSink>,
    out_ctx: *mut c_void,
) -> Bool {
    guard_or(0, || {
        let n = as_node_const(h);
        if n.is_null() {
            return 0;
        }
        let node = &*n;
        if node.kind != JsonKind::OBJECT || index >= node.obj_entries.len() {
            return 0;
        }
        emit_sink(out_cb, out_ctx, node.obj_entries[index].0.as_bytes());
        1
    })
}

pub unsafe extern "C" fn obj_val_at(
    h: *const JsonHandle,
    index: usize,
) -> *const JsonHandle {
    guard_or(ptr::null(), || {
        let n = as_node_const(h);
        if n.is_null() {
            return ptr::null();
        }
        let node = &*n;
        if node.kind != JsonKind::OBJECT || index >= node.obj_entries.len() {
            return ptr::null();
        }
        as_handle_const(node.obj_entries[index].1.get())
    })
}

pub unsafe extern "C" fn obj_merge(
    slot: *mut *mut JsonHandle,
    src_h: *const JsonHandle,
    overwrite: Bool,
) -> Bool {
    guard_or(0, || {
        let src = as_node_const(src_h);
        if slot.is_null() || src.is_null() || (*src).kind != JsonKind::OBJECT {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::OBJECT {
            return 0;
        }
        // Retain src first in case *slot == src_h (self-merge!)
        let src_guard = NodePtr::from_borrowed(src);
        let dst = detach_slot(slot);
        let d = &mut *dst;
        if d.kind != JsonKind::OBJECT {
            d.reset_payload(JsonKind::OBJECT);
        }
        let s = &*src_guard.get();
        for (k, v) in &s.obj_entries {
            if let Some(&idx) = d.obj_index.get(k) {
                if overwrite != 0 {
                    d.obj_entries[idx].1 = v.clone();
                }
            } else {
                let idx = d.obj_entries.len();
                d.obj_index.insert(k.clone(), idx);
                d.obj_entries.push((k.clone(), v.clone()));
            }
        }
        1
    })
}

pub unsafe extern "C" fn arr_get(h: *const JsonHandle, index: usize) -> *const JsonHandle {
    guard_or(ptr::null(), || {
        let n = as_node_const(h);
        if n.is_null() {
            return ptr::null();
        }
        let node = &*n;
        if node.kind != JsonKind::ARRAY || index >= node.arr_val.len() {
            return ptr::null();
        }
        as_handle_const(node.arr_val[index].get())
    })
}

pub unsafe extern "C" fn arr_set(
    slot: *mut *mut JsonHandle,
    index: usize,
    val: *const JsonHandle,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() || (*slot).is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if cur.is_null() || (*cur).kind != JsonKind::ARRAY || index >= (*cur).arr_val.len() {
            return 0;
        }
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = &mut *detach_slot(slot);
        n.arr_val[index] = v;
        1
    })
}

pub unsafe extern "C" fn arr_push(
    slot: *mut *mut JsonHandle,
    val: *const JsonHandle,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::ARRAY {
            return 0;
        }
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = detach_slot(slot);
        if (*n).kind != JsonKind::ARRAY {
            (*n).reset_payload(JsonKind::ARRAY);
        }
        (*n).arr_val.push(v);
        1
    })
}

pub unsafe extern "C" fn arr_insert(
    slot: *mut *mut JsonHandle,
    index: usize,
    val: *const JsonHandle,
) -> Bool {
    guard_or(0, || {
        if slot.is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if !cur.is_null() && (*cur).kind != JsonKind::NULL && (*cur).kind != JsonKind::ARRAY {
            return 0;
        }
        let cur_sz = if !cur.is_null() && (*cur).kind == JsonKind::ARRAY {
            (*cur).arr_val.len()
        } else {
            0
        };
        if index > cur_sz {
            return 0;
        }
        let v = if !val.is_null() {
            NodePtr::from_borrowed(as_node_const(val))
        } else {
            NodePtr::new_null()
        };
        let n = detach_slot(slot);
        if (*n).kind != JsonKind::ARRAY {
            (*n).reset_payload(JsonKind::ARRAY);
        }
        (*n).arr_val.insert(index, v);
        1
    })
}

pub unsafe extern "C" fn arr_remove(slot: *mut *mut JsonHandle, index: usize) -> Bool {
    guard_or(0, || {
        if slot.is_null() || (*slot).is_null() {
            return 0;
        }
        let cur = as_node_const(*slot);
        if cur.is_null() || (*cur).kind != JsonKind::ARRAY || index >= (*cur).arr_val.len() {
            return 0;
        }
        let n = detach_slot(slot);
        (*n).arr_val.remove(index);
        1
    })
}
