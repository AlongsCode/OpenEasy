use core::ffi::{c_char, c_void};
use core::mem::size_of;
use core::ptr;

use edk::abi::{
    reflect_field_flag, reflect_type, Bool, JsonHandle, JsonKind, ReflectFieldDesc,
    ReflectStructDesc,
};

use crate::runtime::datetime;
use super::super::{add_ref, as_handle, as_node_const, base64_encode, dec_ref, format_finite_f64, set_last_error, JsonNode};
use super::{
    alloc_host_bin, alloc_host_text, base64_decode_opt, elem_byte_size, field_at, field_json_key,
    validate_desc, MAX_STRUCT_DEPTH,
};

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
        JsonKind::DOUBLE => format_finite_f64(n.dbl_val),
        JsonKind::BOOL => if n.bool_val { "true" } else { "false" }.to_string(),
        JsonKind::BYTES => base64_encode(&n.bin_val),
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

