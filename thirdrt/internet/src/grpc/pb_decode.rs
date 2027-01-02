//! 内置轻量 Protobuf Wire 解码器与 `ReflectStructDesc` v2 实例分配/释放管理。

use core::ffi::{c_char, c_void};
use core::ptr;
use std::collections::HashMap;

use edk::abi::{reflect_type, Bool};
use edk::reflect::{FieldDescRef, StructArgRef, StructDescRef};

use super::wire::{
    alloc_json_box_from_bytes, decode_zigzag32, decode_zigzag64, elem_byte_size, free_json_box,
    is_pb_ignored, read_fixed32, read_fixed64, read_len_slice, read_tag, read_varint,
    resolve_pb_field_tag, skip_field, PbTypeOverride, PbWireVal, MAX_PB_RECURSION_DEPTH,
    WIRE_END_GROUP, WIRE_FIXED32, WIRE_FIXED64, WIRE_LEN, WIRE_START_GROUP, WIRE_VARINT,
};

fn decode_signed_wire(val: &PbWireVal, ov: PbTypeOverride) -> Option<i64> {
    match val {
        PbWireVal::Varint(v) => Some(match ov {
            PbTypeOverride::Sint32 => decode_zigzag32(*v as u32) as i64,
            PbTypeOverride::Sint64 => decode_zigzag64(*v),
            _ => *v as i64,
        }),
        PbWireVal::Fixed32(v) => Some(*v as i32 as i64),
        PbWireVal::Fixed64(v) => Some(*v as i64),
        PbWireVal::Len(_) => None,
    }
}

fn decode_unsigned_wire(val: &PbWireVal, ov: PbTypeOverride) -> Option<u64> {
    match val {
        PbWireVal::Varint(v) => Some(match ov {
            PbTypeOverride::Sint32 => decode_zigzag32(*v as u32) as u64,
            PbTypeOverride::Sint64 => decode_zigzag64(*v) as u64,
            _ => *v,
        }),
        PbWireVal::Fixed32(v) => Some(*v as u64),
        PbWireVal::Fixed64(v) => Some(*v),
        PbWireVal::Len(_) => None,
    }
}

fn decode_f32_wire(val: &PbWireVal) -> Option<f32> {
    match val {
        PbWireVal::Fixed32(v) => Some(f32::from_bits(*v)),
        PbWireVal::Fixed64(v) => Some(f64::from_bits(*v) as f32),
        PbWireVal::Varint(v) => Some(*v as f32),
        PbWireVal::Len(_) => None,
    }
}

fn decode_f64_wire(val: &PbWireVal) -> Option<f64> {
    match val {
        PbWireVal::Fixed64(v) => Some(f64::from_bits(*v)),
        PbWireVal::Fixed32(v) => Some(f32::from_bits(*v) as f64),
        PbWireVal::Varint(v) => Some(*v as f64),
        PbWireVal::Len(_) => None,
    }
}

fn unpack_scalar_buf(kind: u8, ov: PbTypeOverride, buf: &[u8]) -> Result<Vec<PbWireVal>, String> {
    let mut out = Vec::new();
    let mut pos = 0usize;
    let is_fixed32 = matches!(ov, PbTypeOverride::Fixed32 | PbTypeOverride::Sfixed32)
        || (kind == reflect_type::FLOAT && ov != PbTypeOverride::Fixed64);
    let is_fixed64 = matches!(ov, PbTypeOverride::Fixed64 | PbTypeOverride::Sfixed64)
        || (matches!(kind, reflect_type::DOUBLE | reflect_type::DATE_TIME)
            && ov != PbTypeOverride::Fixed32);
    while pos < buf.len() {
        if is_fixed32 {
            out.push(PbWireVal::Fixed32(read_fixed32(buf, &mut pos)?));
        } else if is_fixed64 {
            out.push(PbWireVal::Fixed64(read_fixed64(buf, &mut pos)?));
        } else {
            out.push(PbWireVal::Varint(read_varint(buf, &mut pos)?));
        }
    }
    Ok(out)
}

unsafe fn alloc_host_text_bytes(bytes: &[u8]) -> *mut c_char {
    if bytes.is_empty() {
        return ptr::null_mut();
    }
    let p = edk::host::alloc(bytes.len() + 1) as *mut u8;
    if p.is_null() {
        return ptr::null_mut();
    }
    ptr::copy_nonoverlapping(bytes.as_ptr(), p, bytes.len());
    *p.add(bytes.len()) = 0;
    p as *mut c_char
}

unsafe fn alloc_host_bin_opt(bytes: &[u8]) -> *mut u8 {
    if bytes.is_empty() {
        return ptr::null_mut();
    }
    edk::host::clone_bin(bytes)
}

unsafe fn ensure_struct_allocated(
    desc: StructDescRef<'_>,
    slot: *mut *mut c_void,
) -> Result<*mut c_void, String> {
    let mut cur = ptr::read_unaligned(slot);
    if !cur.is_null() {
        return Ok(cur);
    }
    if let Some(new_fn) = desc.new_fn() {
        new_fn(slot);
        cur = ptr::read_unaligned(slot);
    } else if desc.byte_size() > 0 {
        let sz = desc.byte_size() as usize;
        let mem = edk::host::alloc(sz);
        if mem.is_null() {
            return Err(format!("结构体「{}」内存分配失败", desc.name()));
        }
        ptr::write_bytes(mem as *mut u8, 0, sz);
        ptr::write_unaligned(slot, mem);
        cur = mem;
    }
    if cur.is_null() {
        return Err(format!("无法为结构体「{}」分配实例内存", desc.name()));
    }
    Ok(cur)
}

unsafe fn release_pb_array(f: FieldDescRef<'_>, arr_ptr: *mut u8) {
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
            reflect_type::STRUCT => {
                if let Some(sub_desc) = f.sub_desc() {
                    for i in 0..total {
                        let slot = elem_base.add(i * stride) as *mut *mut c_void;
                        let p = ptr::read_unaligned(slot);
                        if !p.is_null() {
                            release_pb_struct_ptr(sub_desc, p);
                            ptr::write_unaligned(slot, ptr::null_mut());
                        }
                    }
                }
            }
            _ => {}
        }
    }
    edk::host::free(arr_ptr as *mut c_void);
}

/// 释放由 `ReflectStructDesc` 描述的结构体实例（优先使用 `release_fn`，否则按成员描述递归释放后释放主体）。
pub unsafe fn release_pb_struct_ptr(desc: StructDescRef<'_>, struct_ptr: *mut c_void) {
    if struct_ptr.is_null() {
        return;
    }
    if let Some(rel) = desc.release_fn() {
        let mut slot = struct_ptr;
        rel(&mut slot);
        return;
    }
    let base = struct_ptr as *mut u8;
    for f in desc.fields() {
        let fp = base.add(f.offset());
        if f.is_array() {
            let arr_ptr = ptr::read_unaligned(fp as *const *mut u8);
            if !arr_ptr.is_null() {
                release_pb_array(f, arr_ptr);
                ptr::write_unaligned(fp as *mut *mut u8, ptr::null_mut());
            }
            continue;
        }
        match f.type_kind() {
            reflect_type::TEXT | reflect_type::BIN => {
                let p = ptr::read_unaligned(fp as *const *mut c_void);
                if !p.is_null() {
                    edk::host::free(p);
                    ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
                }
            }
            reflect_type::JSON => {
                let p = ptr::read_unaligned(fp as *const *mut c_void);
                if !p.is_null() {
                    free_json_box(p);
                    ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
                }
            }
            reflect_type::STRUCT => {
                let child = ptr::read_unaligned(fp as *const *mut c_void);
                if !child.is_null() {
                    if let Some(sub_desc) = f.sub_desc() {
                        release_pb_struct_ptr(sub_desc, child);
                    } else {
                        edk::host::free(child);
                    }
                    ptr::write_unaligned(fp as *mut *mut c_void, ptr::null_mut());
                }
            }
            _ => {}
        }
    }
    edk::host::free(struct_ptr);
}

unsafe fn decode_pb_array_field(
    f: FieldDescRef<'_>,
    ov: PbTypeOverride,
    fp: *mut u8,
    values: &[PbWireVal],
    depth: usize,
) -> Result<(), String> {
    let kind = f.type_kind();
    let old_arr = ptr::read_unaligned(fp as *const *mut u8);
    if !old_arr.is_null() {
        release_pb_array(f, old_arr);
        ptr::write_unaligned(fp as *mut *mut u8, ptr::null_mut());
    }

    if kind == reflect_type::BYTE && ov == PbTypeOverride::Bytes {
        let mut bytes = Vec::new();
        for v in values {
            match v {
                PbWireVal::Len(b) => bytes.extend_from_slice(b),
                PbWireVal::Varint(x) => bytes.push(*x as u8),
                _ => {}
            }
        }
        let total_bytes = 8 + bytes.len();
        let new_arr = edk::host::alloc(total_bytes) as *mut u8;
        if new_arr.is_null() {
            return Err("字节数组解码内存分配失败".to_string());
        }
        ptr::write_unaligned(new_arr as *mut i32, 1);
        ptr::write_unaligned(new_arr.add(4) as *mut i32, bytes.len() as i32);
        if !bytes.is_empty() {
            ptr::copy_nonoverlapping(bytes.as_ptr(), new_arr.add(8), bytes.len());
        }
        ptr::write_unaligned(fp as *mut *mut u8, new_arr);
        return Ok(());
    }

    let stride = elem_byte_size(f);
    match kind {
        reflect_type::TEXT => {
            let mut items = Vec::new();
            for v in values {
                if let PbWireVal::Len(b) = v {
                    items.push(b.as_slice());
                }
            }
            let total_bytes = 8 + items.len().saturating_mul(stride);
            let new_arr = edk::host::alloc(total_bytes) as *mut u8;
            if new_arr.is_null() {
                return Err("文本数组解码内存分配失败".to_string());
            }
            ptr::write_bytes(new_arr, 0, total_bytes);
            ptr::write_unaligned(new_arr as *mut i32, 1);
            ptr::write_unaligned(new_arr.add(4) as *mut i32, items.len() as i32);
            let elem_base = new_arr.add(8);
            for (i, b) in items.iter().enumerate() {
                ptr::write_unaligned(
                    elem_base.add(i * stride) as *mut *mut c_char,
                    alloc_host_text_bytes(b),
                );
            }
            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
        }
        reflect_type::BIN => {
            let mut items = Vec::new();
            for v in values {
                if let PbWireVal::Len(b) = v {
                    items.push(b.as_slice());
                }
            }
            let total_bytes = 8 + items.len().saturating_mul(stride);
            let new_arr = edk::host::alloc(total_bytes) as *mut u8;
            if new_arr.is_null() {
                return Err("字节集数组解码内存分配失败".to_string());
            }
            ptr::write_bytes(new_arr, 0, total_bytes);
            ptr::write_unaligned(new_arr as *mut i32, 1);
            ptr::write_unaligned(new_arr.add(4) as *mut i32, items.len() as i32);
            let elem_base = new_arr.add(8);
            for (i, b) in items.iter().enumerate() {
                ptr::write_unaligned(
                    elem_base.add(i * stride) as *mut *mut u8,
                    alloc_host_bin_opt(b),
                );
            }
            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
        }
        reflect_type::STRUCT => {
            let Some(sub_desc) = f.sub_desc() else {
                return Err(format!("结构体数组成员「{}」缺少子类型描述表", f.name()));
            };
            let mut items = Vec::new();
            for v in values {
                if let PbWireVal::Len(b) = v {
                    items.push(b.as_slice());
                }
            }
            let total_bytes = 8 + items.len().saturating_mul(stride);
            let new_arr = edk::host::alloc(total_bytes) as *mut u8;
            if new_arr.is_null() {
                return Err("结构体数组解码内存分配失败".to_string());
            }
            ptr::write_bytes(new_arr, 0, total_bytes);
            ptr::write_unaligned(new_arr as *mut i32, 1);
            ptr::write_unaligned(new_arr.add(4) as *mut i32, items.len() as i32);
            let elem_base = new_arr.add(8);
            for (i, b) in items.iter().enumerate() {
                let slot = elem_base.add(i * stride) as *mut *mut c_void;
                let child = match ensure_struct_allocated(sub_desc, slot) {
                    Ok(c) => c,
                    Err(e) => {
                        ptr::write_unaligned(fp as *mut *mut u8, new_arr);
                        return Err(e);
                    }
                };
                if let Err(e) = decode_pb_struct_inner(b, sub_desc, child, depth + 1) {
                    ptr::write_unaligned(fp as *mut *mut u8, new_arr);
                    return Err(e);
                }
            }
            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
        }
        _ => {
            let mut scalars = Vec::new();
            for v in values {
                match v {
                    PbWireVal::Len(buf) => scalars.extend(unpack_scalar_buf(kind, ov, buf)?),
                    other => scalars.push(other.clone()),
                }
            }
            let total_bytes = 8 + scalars.len().saturating_mul(stride);
            let new_arr = edk::host::alloc(total_bytes) as *mut u8;
            if new_arr.is_null() {
                return Err("标量数组解码内存分配失败".to_string());
            }
            ptr::write_bytes(new_arr, 0, total_bytes);
            ptr::write_unaligned(new_arr as *mut i32, 1);
            ptr::write_unaligned(new_arr.add(4) as *mut i32, scalars.len() as i32);
            let elem_base = new_arr.add(8);

            for (i, item) in scalars.iter().enumerate() {
                let ep = elem_base.add(i * stride);
                match kind {
                    reflect_type::BYTE => {
                        if let Some(v) = decode_unsigned_wire(item, ov) {
                            *ep = v as u8;
                        }
                    }
                    reflect_type::SHORT => {
                        if let Some(v) = decode_signed_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut i16, v as i16);
                        }
                    }
                    reflect_type::UINT16 => {
                        if let Some(v) = decode_unsigned_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut u16, v as u16);
                        }
                    }
                    reflect_type::INT => {
                        if let Some(v) = decode_signed_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut i32, v as i32);
                        }
                    }
                    reflect_type::UINT32 => {
                        if let Some(v) = decode_unsigned_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut u32, v as u32);
                        }
                    }
                    reflect_type::INT64 => {
                        if let Some(v) = decode_signed_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut i64, v);
                        }
                    }
                    reflect_type::UINT64 => {
                        if let Some(v) = decode_unsigned_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut u64, v);
                        }
                    }
                    reflect_type::INT_PTR => {
                        if let Some(v) = decode_signed_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut isize, v as isize);
                        }
                    }
                    reflect_type::UINT_PTR => {
                        if let Some(v) = decode_unsigned_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut usize, v as usize);
                        }
                    }
                    reflect_type::FLOAT => {
                        if let Some(v) = decode_f32_wire(item) {
                            ptr::write_unaligned(ep as *mut f32, v);
                        }
                    }
                    reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                        if let Some(v) = decode_f64_wire(item) {
                            ptr::write_unaligned(ep as *mut f64, v);
                        }
                    }
                    reflect_type::BOOL => {
                        if let Some(v) = decode_unsigned_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut Bool, if v != 0 { 1 } else { 0 });
                        }
                    }
                    _ => {}
                }
            }
            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
        }
    }
    Ok(())
}

unsafe fn decode_pb_struct_inner(
    data: &[u8],
    desc: StructDescRef<'_>,
    struct_ptr: *mut c_void,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_PB_RECURSION_DEPTH {
        return Err("Protobuf 结构体解码嵌套深度超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Err("目标结构体指针为空".to_string());
    }

    let mut field_map: HashMap<u32, FieldDescRef<'_>> = HashMap::with_capacity(desc.field_count());
    for (fi, f) in desc.fields().enumerate() {
        if is_pb_ignored(f) {
            continue;
        }
        let tag = resolve_pb_field_tag(f, (fi + 1) as u32)?;
        field_map.insert(tag, f);
    }

    let mut collected: HashMap<u32, Vec<PbWireVal>> = HashMap::new();
    let mut pos = 0usize;
    while pos < data.len() {
        let (field_num, wire_type) = read_tag(data, &mut pos)?;
        if !field_map.contains_key(&field_num) {
            skip_field(data, &mut pos, wire_type, field_num, depth)?;
            continue;
        }
        let wv = match wire_type {
            WIRE_VARINT => PbWireVal::Varint(read_varint(data, &mut pos)?),
            WIRE_FIXED64 => PbWireVal::Fixed64(read_fixed64(data, &mut pos)?),
            WIRE_LEN => PbWireVal::Len(read_len_slice(data, &mut pos)?.to_vec()),
            WIRE_FIXED32 => PbWireVal::Fixed32(read_fixed32(data, &mut pos)?),
            WIRE_START_GROUP => {
                skip_field(data, &mut pos, wire_type, field_num, depth)?;
                continue;
            }
            WIRE_END_GROUP => {
                return Err(format!("Protobuf 遇到未配对 Group 结束标签: {field_num}"));
            }
            _ => return Err(format!("Protobuf 未知 wire type: {wire_type}")),
        };
        collected.entry(field_num).or_default().push(wv);
    }

    let base = struct_ptr as *mut u8;
    for (tag, f) in &field_map {
        let Some(values) = collected.get(tag) else {
            continue;
        };
        if values.is_empty() {
            continue;
        }
        let ov = PbTypeOverride::from_field(*f);
        let fp = base.add(f.offset());

        if f.is_array() {
            decode_pb_array_field(*f, ov, fp, values, depth)?;
            continue;
        }

        let Some(last) = values.last() else {
            continue;
        };
        match f.type_kind() {
            reflect_type::BYTE => {
                if let Some(v) = decode_unsigned_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u32, (v as u8) as u32);
                }
            }
            reflect_type::SHORT => {
                if let Some(v) = decode_signed_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut i32, (v as i16) as i32);
                }
            }
            reflect_type::UINT16 => {
                if let Some(v) = decode_unsigned_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u32, (v as u16) as u32);
                }
            }
            reflect_type::INT => {
                if let Some(v) = decode_signed_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut i32, v as i32);
                }
            }
            reflect_type::UINT32 => {
                if let Some(v) = decode_unsigned_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u32, v as u32);
                }
            }
            reflect_type::INT64 => {
                if let Some(v) = decode_signed_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut i64, v);
                }
            }
            reflect_type::UINT64 => {
                if let Some(v) = decode_unsigned_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u64, v);
                }
            }
            reflect_type::INT_PTR => {
                if let Some(v) = decode_signed_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut isize, v as isize);
                }
            }
            reflect_type::UINT_PTR => {
                if let Some(v) = decode_unsigned_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut usize, v as usize);
                }
            }
            reflect_type::FLOAT => {
                if let Some(v) = decode_f32_wire(last) {
                    ptr::write_unaligned(fp as *mut f32, v);
                }
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                if let Some(v) = decode_f64_wire(last) {
                    ptr::write_unaligned(fp as *mut f64, v);
                }
            }
            reflect_type::BOOL => {
                if let Some(v) = decode_unsigned_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut Bool, if v != 0 { 1 } else { 0 });
                }
            }
            reflect_type::TEXT => {
                if let PbWireVal::Len(b) = last {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        edk::host::free(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut c_char, alloc_host_text_bytes(b));
                }
            }
            reflect_type::BIN => {
                if let PbWireVal::Len(b) = last {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        edk::host::free(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut u8, alloc_host_bin_opt(b));
                }
            }
            reflect_type::JSON => {
                if let PbWireVal::Len(b) = last {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        free_json_box(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut c_void, alloc_json_box_from_bytes(b));
                }
            }
            reflect_type::STRUCT => {
                let Some(sub_desc) = f.sub_desc() else {
                    return Err(format!("嵌套结构体成员「{}」缺少子类型描述表", f.name()));
                };
                let slot = fp as *mut *mut c_void;
                let mut child: *mut c_void = ptr::null_mut();
                for v in values {
                    if let PbWireVal::Len(b) = v {
                        if child.is_null() {
                            child = ensure_struct_allocated(sub_desc, slot)?;
                        }
                        decode_pb_struct_inner(b, sub_desc, child, depth + 1)?;
                    }
                }
            }
            _ => {}
        }
    }
    Ok(())
}

pub unsafe fn alloc_and_decode_pb_struct(
    data: &[u8],
    desc: StructDescRef<'_>,
) -> Result<*mut c_void, String> {
    let mut slot: *mut c_void = ptr::null_mut();
    let ptr = ensure_struct_allocated(desc, &mut slot)?;
    if let Err(e) = decode_pb_struct_inner(data, desc, ptr, 0) {
        release_pb_struct_ptr(desc, ptr);
        return Err(e);
    }
    Ok(ptr)
}

pub unsafe fn decode_pb_struct_arg(data: &[u8], sarg: StructArgRef<'_>) -> Result<(), String> {
    if sarg.is_array() {
        return Err("gRPC 响应结构参数必须是单个自定义数据类型变量，不能是数组".to_string());
    }
    let desc = sarg.desc();
    let target = if let Some(slot) = sarg.slot_ptr() {
        ensure_struct_allocated(desc, slot)?
    } else {
        let p = sarg.data_ptr();
        if p.is_null() {
            return Err("目标响应结构体变量为空且未以参考方式传入".to_string());
        }
        p
    };
    decode_pb_struct_inner(data, desc, target, 0)
}
