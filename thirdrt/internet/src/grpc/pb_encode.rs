//! 内置轻量 Protobuf Wire 编码器（`ReflectStructDesc` v2 → Protobuf 字节流，
//! 与 `easycl` 内存布局及 `eproto/struct_codec.rs` 逐字节兼容）。

use core::ffi::{c_char, c_void, CStr};
use core::ptr;
use core::slice;

use edk::abi::{reflect_type, Bool};
use edk::reflect::{FieldDescRef, StructArgRef, StructDescRef};

use super::wire::{
    elem_byte_size, encode_zigzag32, encode_zigzag64, is_pb_ignored, resolve_pb_field_tag,
    stringify_json_box, write_bytes_field, write_fixed32, write_fixed64, write_tag, write_varint,
    PbTypeOverride, MAX_PB_RECURSION_DEPTH, WIRE_FIXED32, WIRE_FIXED64, WIRE_VARINT,
};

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
        reflect_type::BYTE
            | reflect_type::UINT16
            | reflect_type::UINT32
            | reflect_type::UINT64
            | reflect_type::UINT_PTR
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
        PbTypeOverride::Auto
        | PbTypeOverride::Varint
        | PbTypeOverride::Bytes
        | PbTypeOverride::String => {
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

unsafe fn encode_pb_array_field(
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
            let raw = slice::from_raw_parts(elem_base, total);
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
                    encode_pb_struct_inner(sub_desc, child_ptr, &mut child_buf, depth + 1)?;
                }
                write_bytes_field(out, tag, &child_buf);
            }
        }
        _ => {}
    }
    Ok(())
}

unsafe fn encode_pb_struct_inner(
    desc: StructDescRef<'_>,
    struct_ptr: *const c_void,
    out: &mut Vec<u8>,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_PB_RECURSION_DEPTH {
        return Err("Protobuf 结构体编码嵌套深度超过上限".to_string());
    }
    if struct_ptr.is_null() {
        return Ok(());
    }
    let base = struct_ptr as *const u8;

    let mut plan: Vec<(u32, FieldDescRef<'_>)> = Vec::with_capacity(desc.field_count());
    for (fi, f) in desc.fields().enumerate() {
        if is_pb_ignored(f) {
            continue;
        }
        let tag = resolve_pb_field_tag(f, (fi + 1) as u32)?;
        plan.push((tag, f));
    }
    plan.sort_by_key(|(tag, _)| *tag);

    for (tag, f) in plan {
        let ov = PbTypeOverride::from_field(f);
        let fp = base.add(f.offset());

        if f.is_array() {
            let arr_ptr = ptr::read_unaligned(fp as *const *const u8);
            encode_pb_array_field(f, tag, ov, arr_ptr, out, depth)?;
            continue;
        }

        let kind = f.type_kind();
        match kind {
            reflect_type::BYTE => {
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
            reflect_type::JSON => {
                let jp = ptr::read_unaligned(fp as *const *const c_void);
                if let Some(bytes) = stringify_json_box(jp) {
                    if !bytes.is_empty() {
                        write_bytes_field(out, tag, &bytes);
                    }
                }
            }
            reflect_type::STRUCT => {
                let child_ptr = ptr::read_unaligned(fp as *const *const c_void);
                if !child_ptr.is_null() {
                    let Some(sub_desc) = f.sub_desc() else {
                        return Err(format!("嵌套结构体成员「{}」缺少子类型描述表", f.name()));
                    };
                    let mut child_buf = Vec::new();
                    encode_pb_struct_inner(sub_desc, child_ptr, &mut child_buf, depth + 1)?;
                    write_bytes_field(out, tag, &child_buf);
                }
            }
            _ => {}
        }
    }
    Ok(())
}

pub unsafe fn encode_pb_struct_ptr(
    desc: StructDescRef<'_>,
    struct_ptr: *const c_void,
) -> Result<Vec<u8>, String> {
    let mut out = Vec::new();
    if !struct_ptr.is_null() {
        encode_pb_struct_inner(desc, struct_ptr, &mut out, 0)?;
    }
    Ok(out)
}

pub unsafe fn encode_pb_struct_arg(sarg: StructArgRef<'_>) -> Result<Vec<u8>, String> {
    if sarg.is_array() {
        return Err("gRPC 请求结构参数必须是单个自定义数据类型变量，不能是数组".to_string());
    }
    encode_pb_struct_ptr(sarg.desc(), sarg.data_ptr())
}
