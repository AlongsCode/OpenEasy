//! 零样板静态反射结构体 ↔ Protobuf Wire 编解码器（基于 `edk::reflect::StructArgRef`）。
//!
//! 易语言结构体内存模型约束（与 `easycl/src/codegen/llvm/records.inc` 及
//! `ert/src/runtime/json/struct_codec.rs` 逐字节对齐）：
//! - 非数组 `BYTE`/`SHORT`/`UINT16` 成员在结构体槽内提升为 4 字节（`u32`/`i32`）；
//! - 数组元素内 `BYTE`=1B、`SHORT`/`UINT16`=2B、`INT`/`UINT32`/`FLOAT`/`BOOL`=4B、`INT64`/`UINT64`/`DOUBLE`/`DATE_TIME`=8B；
//! - `TEXT` 槽为 `*mut c_char`（空串可为 null）；`BIN` 槽为 `*mut u8` 指向 `[i32 dims=1, i32 len, u8...]`；
//! - 数组槽为 `*mut u8` 指向 `[i32 dims, i32 bound0, ..., elems...]`；
//! - 嵌套自定义结构体槽为 `*mut c_void`，经 `sub_desc.new_fn` / `sub_desc.release_fn` 管理生命周期。

use core::ffi::{c_char, c_void, CStr};
use core::mem::size_of;
use core::ptr;
use std::collections::HashMap;

use edk::abi::{reflect_type, Bool};
use edk::reflect::{FieldDescRef, StructArgRef, StructDescRef};

use crate::wire::{
    decode_zigzag32, decode_zigzag64, encode_zigzag32, encode_zigzag64, is_valid_field_number,
    read_fixed32, read_fixed64, read_len_slice, read_tag, read_varint, skip_field,
    write_bytes_field, write_fixed32, write_fixed64, write_tag, write_varint, WireValue,
    MAX_FIELD_NUMBER, MAX_RECURSION_DEPTH, WIRE_END_GROUP, WIRE_FIXED32, WIRE_FIXED64, WIRE_LEN,
    WIRE_START_GROUP, WIRE_VARINT,
};

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
enum PbTypeOverride {
    Auto,
    Varint,
    Sint32,
    Sint64,
    Fixed32,
    Fixed64,
    Sfixed32,
    Sfixed64,
    Bytes,
    String,
}

impl PbTypeOverride {
    fn from_field(f: FieldDescRef<'_>) -> Self {
        let raw = f.attr("PB类型").or_else(|| f.attr("pb_type")).unwrap_or("");
        match raw.trim().to_ascii_lowercase().as_str() {
            "" | "自动" | "auto" => Self::Auto,
            "varint" => Self::Varint,
            "sint32" => Self::Sint32,
            "sint64" => Self::Sint64,
            "fixed32" => Self::Fixed32,
            "fixed64" => Self::Fixed64,
            "sfixed32" => Self::Sfixed32,
            "sfixed64" => Self::Sfixed64,
            "bytes" => Self::Bytes,
            "string" => Self::String,
            _ => Self::Auto,
        }
    }
}

#[inline]
fn is_pb_ignored(f: FieldDescRef<'_>) -> bool {
    f.attr_bool("忽略PB") == Some(true) || f.attr_bool("pb_ignore") == Some(true)
}

fn resolve_field_tag(f: FieldDescRef<'_>, ordinal_1based: u32) -> Result<u32, String> {
    if let Some(raw_str) = f.attr("字段号").or_else(|| f.attr("pb_tag")) {
        let parsed = raw_str
            .trim()
            .parse::<i64>()
            .map_err(|_| format!("成员「{}」的 @字段号 不是有效整数: {raw_str}", f.name()))?;
        if parsed <= 0 || parsed > MAX_FIELD_NUMBER as i64 {
            return Err(format!(
                "成员「{}」的 @字段号 超出有效范围 (1..={MAX_FIELD_NUMBER}): {parsed}",
                f.name()
            ));
        }
        return Ok(parsed as u32);
    }
    if !is_valid_field_number(ordinal_1based) {
        return Err(format!(
            "成员「{}」自动序号超出字段号范围: {ordinal_1based}",
            f.name()
        ));
    }
    Ok(ordinal_1based)
}

#[inline]
fn elem_byte_size(f: FieldDescRef<'_>) -> usize {
    let sz = f.elem_size();
    if sz > 0 {
        return sz;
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

// ============================================================================
// 1. 结构体 -> Protobuf 二进制（PB编码结构）
// ============================================================================

/// 将标量整数值按默认或 `@PB类型` 覆盖编码到目标缓冲区。
/// 返回 `false` 表示该标量不在 packed 模式下需要写入（仅当 `omit_zero && raw_is_zero`）。
fn encode_int_scalar(
    out: &mut Vec<u8>,
    tag: Option<u32>,
    kind: u8,
    ov: PbTypeOverride,
    signed_val: i64,
    unsigned_val: u64,
    omit_zero: bool,
) {
    let is_unsigned = matches!(
        kind,
        reflect_type::BYTE | reflect_type::UINT16 | reflect_type::UINT32 | reflect_type::UINT64 | reflect_type::UINT_PTR
    );
    if omit_zero && ((is_unsigned && unsigned_val == 0) || (!is_unsigned && signed_val == 0)) {
        return;
    }
    match ov {
        PbTypeOverride::Sint32 => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_VARINT);
            }
            write_varint(out, encode_zigzag32(signed_val as i32) as u64);
        }
        PbTypeOverride::Sint64 => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_VARINT);
            }
            write_varint(out, encode_zigzag64(signed_val));
        }
        PbTypeOverride::Fixed32 => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_FIXED32);
            }
            let v = if is_unsigned {
                unsigned_val as u32
            } else {
                signed_val as u32
            };
            write_fixed32(out, v);
        }
        PbTypeOverride::Sfixed32 => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_FIXED32);
            }
            write_fixed32(out, (signed_val as i32) as u32);
        }
        PbTypeOverride::Fixed64 => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_FIXED64);
            }
            let v = if is_unsigned {
                unsigned_val
            } else {
                signed_val as u64
            };
            write_fixed64(out, v);
        }
        PbTypeOverride::Sfixed64 => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_FIXED64);
            }
            write_fixed64(out, signed_val as u64);
        }
        PbTypeOverride::Auto | PbTypeOverride::Varint | PbTypeOverride::Bytes | PbTypeOverride::String => {
            if let Some(t) = tag {
                write_tag(out, t, WIRE_VARINT);
            }
            let v = if is_unsigned {
                unsigned_val
            } else {
                signed_val as u64
            };
            write_varint(out, v);
        }
    }
}

fn encode_float_scalar(
    out: &mut Vec<u8>,
    tag: Option<u32>,
    ov: PbTypeOverride,
    val: f32,
    omit_zero: bool,
) {
    if omit_zero && val.to_bits() == 0 {
        return;
    }
    if ov == PbTypeOverride::Fixed64 {
        if let Some(t) = tag {
            write_tag(out, t, WIRE_FIXED64);
        }
        write_fixed64(out, (val as f64).to_bits());
    } else {
        if let Some(t) = tag {
            write_tag(out, t, WIRE_FIXED32);
        }
        write_fixed32(out, val.to_bits());
    }
}

fn encode_double_scalar(
    out: &mut Vec<u8>,
    tag: Option<u32>,
    ov: PbTypeOverride,
    val: f64,
    omit_zero: bool,
) {
    if omit_zero && val.to_bits() == 0 {
        return;
    }
    if ov == PbTypeOverride::Fixed32 {
        if let Some(t) = tag {
            write_tag(out, t, WIRE_FIXED32);
        }
        write_fixed32(out, (val as f32).to_bits());
    } else {
        if let Some(t) = tag {
            write_tag(out, t, WIRE_FIXED64);
        }
        write_fixed64(out, val.to_bits());
    }
}

unsafe fn encode_array_field(
    f: FieldDescRef<'_>,
    tag: u32,
    ov: PbTypeOverride,
    arr_ptr: *const u8,
    out: &mut Vec<u8>,
    depth: usize,
) -> Result<(), String> {
    if arr_ptr.is_null() {
        return Ok(());
    }
    let dims = ptr::read_unaligned(arr_ptr as *const i32);
    if !(1..=16).contains(&dims) {
        return Ok(());
    }
    let mut total = 1usize;
    for d in 0..(dims as usize) {
        let bound = ptr::read_unaligned(arr_ptr.add(4 + d * 4) as *const i32);
        if bound <= 0 {
            return Ok(());
        }
        total = total.saturating_mul(bound as usize);
    }
    if total == 0 {
        return Ok(());
    }
    let elem_base = arr_ptr.add(4 + (dims as usize) * 4);
    let stride = elem_byte_size(f);
    let kind = f.type_kind();

    match kind {
        reflect_type::BYTE if ov == PbTypeOverride::Bytes => {
            let raw = core::slice::from_raw_parts(elem_base, total);
            write_bytes_field(out, tag, raw);
        }
        reflect_type::BYTE
        | reflect_type::SHORT
        | reflect_type::UINT16
        | reflect_type::INT
        | reflect_type::UINT32
        | reflect_type::INT64
        | reflect_type::UINT64
        | reflect_type::INT_PTR
        | reflect_type::UINT_PTR
        | reflect_type::FLOAT
        | reflect_type::DOUBLE
        | reflect_type::DATE_TIME
        | reflect_type::BOOL => {
            // Proto3 packed repeated 编码
            let mut packed = Vec::with_capacity(total * 4);
            for i in 0..total {
                let ep = elem_base.add(i * stride);
                match kind {
                    reflect_type::BYTE => {
                        let v = *ep;
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v as u64, false);
                    }
                    reflect_type::SHORT => {
                        let v = ptr::read_unaligned(ep as *const i16);
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v as u64, false);
                    }
                    reflect_type::UINT16 => {
                        let v = ptr::read_unaligned(ep as *const u16);
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v as u64, false);
                    }
                    reflect_type::INT => {
                        let v = ptr::read_unaligned(ep as *const i32);
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v as u64, false);
                    }
                    reflect_type::UINT32 => {
                        let v = ptr::read_unaligned(ep as *const u32);
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v as u64, false);
                    }
                    reflect_type::INT64 => {
                        let v = ptr::read_unaligned(ep as *const i64);
                        encode_int_scalar(&mut packed, None, kind, ov, v, v as u64, false);
                    }
                    reflect_type::UINT64 => {
                        let v = ptr::read_unaligned(ep as *const u64);
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v, false);
                    }
                    reflect_type::INT_PTR => {
                        let v = ptr::read_unaligned(ep as *const isize) as i64;
                        encode_int_scalar(&mut packed, None, kind, ov, v, v as u64, false);
                    }
                    reflect_type::UINT_PTR => {
                        let v = ptr::read_unaligned(ep as *const usize) as u64;
                        encode_int_scalar(&mut packed, None, kind, ov, v as i64, v, false);
                    }
                    reflect_type::FLOAT => {
                        let v = ptr::read_unaligned(ep as *const f32);
                        encode_float_scalar(&mut packed, None, ov, v, false);
                    }
                    reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                        let v = ptr::read_unaligned(ep as *const f64);
                        encode_double_scalar(&mut packed, None, ov, v, false);
                    }
                    reflect_type::BOOL => {
                        let v = ptr::read_unaligned(ep as *const Bool) != 0;
                        write_varint(&mut packed, if v { 1 } else { 0 });
                    }
                    _ => {}
                }
            }
            write_bytes_field(out, tag, &packed);
        }
        reflect_type::TEXT => {
            for i in 0..total {
                let tp = ptr::read_unaligned(elem_base.add(i * stride) as *const *const c_char);
                let bytes = if tp.is_null() {
                    &[][..]
                } else {
                    CStr::from_ptr(tp).to_bytes()
                };
                write_bytes_field(out, tag, bytes);
            }
        }
        reflect_type::BIN => {
            for i in 0..total {
                let bp = ptr::read_unaligned(elem_base.add(i * stride) as *const *const u8);
                let sp = edk::marshal::bin_to_slice(bp);
                write_bytes_field(out, tag, sp);
            }
        }
        reflect_type::STRUCT => {
            let Some(sub_desc) = f.sub_desc() else {
                return Err(format!("结构体数组成员「{}」缺少子类型描述表", f.name()));
            };
            for i in 0..total {
                let child_ptr =
                    ptr::read_unaligned(elem_base.add(i * stride) as *const *const c_void);
                let mut child_buf = Vec::new();
                if !child_ptr.is_null() {
                    encode_struct_inner(sub_desc, child_ptr, &mut child_buf, depth + 1)?;
                }
                write_bytes_field(out, tag, &child_buf);
            }
        }
        _ => {}
    }
    Ok(())
}

unsafe fn encode_struct_inner(
    desc: StructDescRef<'_>,
    struct_ptr: *const c_void,
    out: &mut Vec<u8>,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_RECURSION_DEPTH {
        return Err("Protobuf 结构体编码嵌套层数超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Ok(());
    }
    let base = struct_ptr as *const u8;

    // 收集并按字段号升序排序，保证确定性输出
    let mut plan: Vec<(u32, FieldDescRef<'_>)> = Vec::with_capacity(desc.field_count());
    for (fi, f) in desc.fields().enumerate() {
        if is_pb_ignored(f) {
            continue;
        }
        let tag = resolve_field_tag(f, (fi + 1) as u32)?;
        plan.push((tag, f));
    }
    plan.sort_by_key(|(tag, _)| *tag);

    for (tag, f) in plan {
        let ov = PbTypeOverride::from_field(f);
        let fp = base.add(f.offset());

        if f.is_array() {
            let arr_ptr = ptr::read_unaligned(fp as *const *const u8);
            encode_array_field(f, tag, ov, arr_ptr, out, depth)?;
            continue;
        }

        let kind = f.type_kind();
        match kind {
            reflect_type::BYTE => {
                // easycl 将非数组 BYTE 提升为 4 字节 u32 槽位
                let v = (ptr::read_unaligned(fp as *const u32) & 0xFF) as u8;
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v as u64, true);
            }
            reflect_type::SHORT => {
                let v = ptr::read_unaligned(fp as *const i32) as i16;
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v as u64, true);
            }
            reflect_type::UINT16 => {
                let v = (ptr::read_unaligned(fp as *const u32) & 0xFFFF) as u16;
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v as u64, true);
            }
            reflect_type::INT => {
                let v = ptr::read_unaligned(fp as *const i32);
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v as u64, true);
            }
            reflect_type::UINT32 => {
                let v = ptr::read_unaligned(fp as *const u32);
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v as u64, true);
            }
            reflect_type::INT64 => {
                let v = ptr::read_unaligned(fp as *const i64);
                encode_int_scalar(out, Some(tag), kind, ov, v, v as u64, true);
            }
            reflect_type::UINT64 => {
                let v = ptr::read_unaligned(fp as *const u64);
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v, true);
            }
            reflect_type::INT_PTR => {
                let v = ptr::read_unaligned(fp as *const isize) as i64;
                encode_int_scalar(out, Some(tag), kind, ov, v, v as u64, true);
            }
            reflect_type::UINT_PTR => {
                let v = ptr::read_unaligned(fp as *const usize) as u64;
                encode_int_scalar(out, Some(tag), kind, ov, v as i64, v, true);
            }
            reflect_type::FLOAT => {
                let v = ptr::read_unaligned(fp as *const f32);
                encode_float_scalar(out, Some(tag), ov, v, true);
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                let v = ptr::read_unaligned(fp as *const f64);
                encode_double_scalar(out, Some(tag), ov, v, true);
            }
            reflect_type::BOOL => {
                let v = ptr::read_unaligned(fp as *const Bool) != 0;
                if v {
                    write_tag(out, tag, WIRE_VARINT);
                    write_varint(out, 1);
                }
            }
            reflect_type::TEXT => {
                let tp = ptr::read_unaligned(fp as *const *const c_char);
                if !tp.is_null() {
                    let bytes = CStr::from_ptr(tp).to_bytes();
                    if !bytes.is_empty() {
                        write_bytes_field(out, tag, bytes);
                    }
                }
            }
            reflect_type::BIN => {
                let bp = ptr::read_unaligned(fp as *const *const u8);
                let sp = edk::marshal::bin_to_slice(bp);
                if !sp.is_empty() {
                    write_bytes_field(out, tag, sp);
                }
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(fp as *const *const c_void);
                if !child_ptr.is_null() {
                    let Some(sub_desc) = f.sub_desc() else {
                        return Err(format!("嵌套结构体成员「{}」缺少子类型描述表", f.name()));
                    };
                    let mut child_buf = Vec::new();
                    encode_struct_inner(sub_desc, child_ptr, &mut child_buf, depth + 1)?;
                    write_bytes_field(out, tag, &child_buf);
                }
            }
            _ => {}
        }
    }
    Ok(())
}

/// 入口：从 `StructArgRef` 编码整个自定义结构体为 Protobuf 二进制。
pub unsafe fn encode_struct_arg(sarg: StructArgRef<'_>) -> Result<Vec<u8>, String> {
    if sarg.is_array() {
        return Err("PB编码结构 的顶层参数必须是单个自定义数据类型变量，不能是数组".to_string());
    }
    let ptr = sarg.data_ptr();
    let mut out = Vec::new();
    if !ptr.is_null() {
        encode_struct_inner(sarg.desc(), ptr, &mut out, 0)?;
    }
    Ok(out)
}

// ============================================================================
// 2. Protobuf 二进制 -> 结构体（PB解码到结构）
// ============================================================================

fn decode_signed_from_wire(val: &WireValue, ov: PbTypeOverride) -> Option<i64> {
    match val {
        WireValue::Varint(v) => Some(match ov {
            PbTypeOverride::Sint32 => decode_zigzag32(*v as u32) as i64,
            PbTypeOverride::Sint64 => decode_zigzag64(*v),
            _ => *v as i64,
        }),
        WireValue::Fixed32(v) => Some(*v as i32 as i64),
        WireValue::Fixed64(v) => Some(*v as i64),
        WireValue::Len(_) => None,
    }
}

fn decode_unsigned_from_wire(val: &WireValue, ov: PbTypeOverride) -> Option<u64> {
    match val {
        WireValue::Varint(v) => Some(match ov {
            PbTypeOverride::Sint32 => decode_zigzag32(*v as u32) as u64,
            PbTypeOverride::Sint64 => decode_zigzag64(*v) as u64,
            _ => *v,
        }),
        WireValue::Fixed32(v) => Some(*v as u64),
        WireValue::Fixed64(v) => Some(*v),
        WireValue::Len(_) => None,
    }
}

fn decode_f32_from_wire(val: &WireValue) -> Option<f32> {
    match val {
        WireValue::Fixed32(v) => Some(f32::from_bits(*v)),
        WireValue::Fixed64(v) => Some(f64::from_bits(*v) as f32),
        WireValue::Varint(v) => Some(*v as f32),
        WireValue::Len(_) => None,
    }
}

fn decode_f64_from_wire(val: &WireValue) -> Option<f64> {
    match val {
        WireValue::Fixed64(v) => Some(f64::from_bits(*v)),
        WireValue::Fixed32(v) => Some(f32::from_bits(*v) as f64),
        WireValue::Varint(v) => Some(*v as f64),
        WireValue::Len(_) => None,
    }
}

/// 将单条标量 packed 缓冲区解析为一系列 `WireValue`。
fn unpack_scalar_buf(kind: u8, ov: PbTypeOverride, buf: &[u8]) -> Result<Vec<WireValue>, String> {
    let mut out = Vec::new();
    let mut pos = 0usize;
    let is_fixed32 = matches!(ov, PbTypeOverride::Fixed32 | PbTypeOverride::Sfixed32)
        || (kind == reflect_type::FLOAT && ov != PbTypeOverride::Fixed64);
    let is_fixed64 = matches!(ov, PbTypeOverride::Fixed64 | PbTypeOverride::Sfixed64)
        || (matches!(kind, reflect_type::DOUBLE | reflect_type::DATE_TIME)
            && ov != PbTypeOverride::Fixed32);

    while pos < buf.len() {
        if is_fixed32 {
            out.push(WireValue::Fixed32(read_fixed32(buf, &mut pos)?));
        } else if is_fixed64 {
            out.push(WireValue::Fixed64(read_fixed64(buf, &mut pos)?));
        } else {
            out.push(WireValue::Varint(read_varint(buf, &mut pos)?));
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
        let mut aligned_slot: *mut c_void = ptr::null_mut();
        new_fn(&mut aligned_slot);
        ptr::write_unaligned(slot, aligned_slot);
        cur = aligned_slot;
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
            reflect_type::STRUCT => {
                let rel_fn = f.sub_desc().and_then(|d| d.release_fn());
                for i in 0..total {
                    let slot = elem_base.add(i * stride) as *mut *mut c_void;
                    if let Some(rel) = rel_fn {
                        let mut aligned_slot = ptr::read_unaligned(slot);
                        rel(&mut aligned_slot);
                        ptr::write_unaligned(slot, aligned_slot);
                    } else {
                        let p = ptr::read_unaligned(slot);
                        if !p.is_null() {
                            edk::host::free(p);
                        }
                    }
                }
            }
            _ => {}
        }
    }
    edk::host::free(arr_ptr as *mut c_void);
}

unsafe fn decode_array_field(
    f: FieldDescRef<'_>,
    ov: PbTypeOverride,
    fp: *mut u8,
    values: &[WireValue],
    depth: usize,
) -> Result<(), String> {
    let kind = f.type_kind();

    // 释放旧数组
    let old_arr = ptr::read_unaligned(fp as *const *mut u8);
    if !old_arr.is_null() {
        release_old_array(f, old_arr);
        ptr::write_unaligned(fp as *mut *mut u8, ptr::null_mut());
    }

    // 特殊形态：字节型[] + @PB类型="bytes" 直接解包为原始字节数组
    if kind == reflect_type::BYTE && ov == PbTypeOverride::Bytes {
        let mut bytes = Vec::new();
        for v in values {
            match v {
                WireValue::Len(b) => bytes.extend_from_slice(b),
                WireValue::Varint(x) => bytes.push(*x as u8),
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
            let mut items: Vec<&[u8]> = Vec::new();
            for v in values {
                if let WireValue::Len(b) = v {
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
            let mut items: Vec<&[u8]> = Vec::new();
            for v in values {
                if let WireValue::Len(b) = v {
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
            let mut items: Vec<&[u8]> = Vec::new();
            for v in values {
                if let WireValue::Len(b) = v {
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
                if let Err(e) = decode_struct_inner(b, sub_desc, child, depth + 1) {
                    ptr::write_unaligned(fp as *mut *mut u8, new_arr);
                    return Err(e);
                }
            }
            ptr::write_unaligned(fp as *mut *mut u8, new_arr);
        }
        _ => {
            // 标量数组：同时兼容 packed (WireValue::Len) 与 unpacked（单个标量条目）
            let mut scalars: Vec<WireValue> = Vec::new();
            for v in values {
                match v {
                    WireValue::Len(buf) => {
                        let unpacked = unpack_scalar_buf(kind, ov, buf)?;
                        scalars.extend(unpacked);
                    }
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
                        if let Some(v) = decode_unsigned_from_wire(item, ov) {
                            *ep = v as u8;
                        }
                    }
                    reflect_type::SHORT => {
                        if let Some(v) = decode_signed_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut i16, v as i16);
                        }
                    }
                    reflect_type::UINT16 => {
                        if let Some(v) = decode_unsigned_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut u16, v as u16);
                        }
                    }
                    reflect_type::INT => {
                        if let Some(v) = decode_signed_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut i32, v as i32);
                        }
                    }
                    reflect_type::UINT32 => {
                        if let Some(v) = decode_unsigned_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut u32, v as u32);
                        }
                    }
                    reflect_type::INT64 => {
                        if let Some(v) = decode_signed_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut i64, v);
                        }
                    }
                    reflect_type::UINT64 => {
                        if let Some(v) = decode_unsigned_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut u64, v);
                        }
                    }
                    reflect_type::INT_PTR => {
                        if let Some(v) = decode_signed_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut isize, v as isize);
                        }
                    }
                    reflect_type::UINT_PTR => {
                        if let Some(v) = decode_unsigned_from_wire(item, ov) {
                            ptr::write_unaligned(ep as *mut usize, v as usize);
                        }
                    }
                    reflect_type::FLOAT => {
                        if let Some(v) = decode_f32_from_wire(item) {
                            ptr::write_unaligned(ep as *mut f32, v);
                        }
                    }
                    reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                        if let Some(v) = decode_f64_from_wire(item) {
                            ptr::write_unaligned(ep as *mut f64, v);
                        }
                    }
                    reflect_type::BOOL => {
                        if let Some(v) = decode_unsigned_from_wire(item, ov) {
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

unsafe fn decode_struct_inner(
    data: &[u8],
    desc: StructDescRef<'_>,
    struct_ptr: *mut c_void,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_RECURSION_DEPTH {
        return Err("Protobuf 结构体解码嵌套层数超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Err("目标结构体指针为空".to_string());
    }

    // 1. 建立 tag -> FieldDescRef 索引表（跳过 @忽略PB 成员）
    let mut field_map: HashMap<u32, FieldDescRef<'_>> = HashMap::with_capacity(desc.field_count());
    for (fi, f) in desc.fields().enumerate() {
        if is_pb_ignored(f) {
            continue;
        }
        let tag = resolve_field_tag(f, (fi + 1) as u32)?;
        field_map.insert(tag, f);
    }

    // 2. 扫描整段二进制，仅收集匹配到已知成员的字段值，未知字段安全跳过
    let mut collected: HashMap<u32, Vec<WireValue>> = HashMap::new();
    let mut pos = 0usize;
    while pos < data.len() {
        let (field_num, wire_type) = read_tag(data, &mut pos)?;
        if !field_map.contains_key(&field_num) {
            skip_field(data, &mut pos, wire_type, field_num, depth)?;
            continue;
        }
        let wv = match wire_type {
            WIRE_VARINT => WireValue::Varint(read_varint(data, &mut pos)?),
            WIRE_FIXED64 => WireValue::Fixed64(read_fixed64(data, &mut pos)?),
            WIRE_LEN => WireValue::Len(read_len_slice(data, &mut pos)?.to_vec()),
            WIRE_FIXED32 => WireValue::Fixed32(read_fixed32(data, &mut pos)?),
            WIRE_START_GROUP => {
                skip_field(data, &mut pos, wire_type, field_num, depth)?;
                continue;
            }
            WIRE_END_GROUP => {
                return Err(format!("Protobuf 遇到未配对的 Group 结束标签: {field_num}"));
            }
            _ => return Err(format!("Protobuf 未知 wire type: {wire_type}")),
        };
        collected.entry(field_num).or_default().push(wv);
    }

    // 3. 按成员表写回结构体内存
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
            decode_array_field(*f, ov, fp, values, depth)?;
            continue;
        }

        let last = values.last().unwrap();
        match f.type_kind() {
            reflect_type::BYTE => {
                if let Some(v) = decode_unsigned_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u32, (v as u8) as u32);
                }
            }
            reflect_type::SHORT => {
                if let Some(v) = decode_signed_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut i32, (v as i16) as i32);
                }
            }
            reflect_type::UINT16 => {
                if let Some(v) = decode_unsigned_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u32, (v as u16) as u32);
                }
            }
            reflect_type::INT => {
                if let Some(v) = decode_signed_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut i32, v as i32);
                }
            }
            reflect_type::UINT32 => {
                if let Some(v) = decode_unsigned_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u32, v as u32);
                }
            }
            reflect_type::INT64 => {
                if let Some(v) = decode_signed_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut i64, v);
                }
            }
            reflect_type::UINT64 => {
                if let Some(v) = decode_unsigned_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut u64, v);
                }
            }
            reflect_type::INT_PTR => {
                if let Some(v) = decode_signed_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut isize, v as isize);
                }
            }
            reflect_type::UINT_PTR => {
                if let Some(v) = decode_unsigned_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut usize, v as usize);
                }
            }
            reflect_type::FLOAT => {
                if let Some(v) = decode_f32_from_wire(last) {
                    ptr::write_unaligned(fp as *mut f32, v);
                }
            }
            reflect_type::DOUBLE | reflect_type::DATE_TIME => {
                if let Some(v) = decode_f64_from_wire(last) {
                    ptr::write_unaligned(fp as *mut f64, v);
                }
            }
            reflect_type::BOOL => {
                if let Some(v) = decode_unsigned_from_wire(last, ov) {
                    ptr::write_unaligned(fp as *mut Bool, if v != 0 { 1 } else { 0 });
                }
            }
            reflect_type::TEXT => {
                if let WireValue::Len(b) = last {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        edk::host::free(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut c_char, alloc_host_text_bytes(b));
                }
            }
            reflect_type::BIN => {
                if let WireValue::Len(b) = last {
                    let old = ptr::read_unaligned(fp as *const *mut c_void);
                    if !old.is_null() {
                        edk::host::free(old);
                    }
                    ptr::write_unaligned(fp as *mut *mut u8, alloc_host_bin_opt(b));
                }
            }
            reflect_type::STRUCT => {
                let Some(sub_desc) = f.sub_desc() else {
                    return Err(format!("嵌套结构体成员「{}」缺少子类型描述表", f.name()));
                };
                // 按照 Protobuf 规范：同一字段号多个子消息出现时按顺序合并解码
                let slot = fp as *mut *mut c_void;
                let mut child: *mut c_void = ptr::null_mut();
                for v in values {
                    if let WireValue::Len(b) = v {
                        if child.is_null() {
                            child = ensure_struct_allocated(sub_desc, slot)?;
                        }
                        decode_struct_inner(b, sub_desc, child, depth + 1)?;
                    }
                }
            }
            _ => {}
        }
    }

    Ok(())
}

/// 入口：将 Protobuf 二进制解码写入 `StructArgRef` 指向的目标结构体（为空槽位时自动构造）。
pub unsafe fn decode_struct_arg(data: &[u8], sarg: StructArgRef<'_>) -> Result<(), String> {
    if sarg.is_array() {
        return Err("PB解码到结构 的目标参数必须是单个自定义数据类型变量，不能是数组".to_string());
    }
    let desc = sarg.desc();
    let target = if let Some(slot) = sarg.slot_ptr() {
        ensure_struct_allocated(desc, slot)?
    } else {
        let p = sarg.data_ptr();
        if p.is_null() {
            return Err("目标结构体变量为空且未以参考方式传入，无法自动分配".to_string());
        }
        p
    };
    decode_struct_inner(data, desc, target, 0)
}
