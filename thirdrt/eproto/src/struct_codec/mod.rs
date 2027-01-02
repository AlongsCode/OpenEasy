//! 零样板静态反射结构体 ↔ Protobuf Wire 编解码器（基于 `edk::reflect::StructArgRef`）。
//!
//! 易语言结构体内存模型约束（与 `easycl/src/codegen/llvm/records.cpp` 及
//! `ert/src/runtime/json/struct_codec.rs` 逐字节对齐）：
//! - 非数组 `BYTE`/`SHORT`/`UINT16` 成员在结构体槽内提升为 4 字节（`u32`/`i32`）；
//! - 数组元素内 `BYTE`=1B、`SHORT`/`UINT16`=2B、`INT`/`UINT32`/`FLOAT`/`BOOL`=4B、`INT64`/`UINT64`/`DOUBLE`/`DATE_TIME`=8B；
//! - `TEXT` 槽为 `*mut c_char`（空串可为 null）；`BIN` 槽为 `*mut u8` 指向 `[i32 dims=1, i32 len, u8...]`；
//! - 数组槽为 `*mut u8` 指向 `[i32 dims, i32 bound0, ..., elems...]`；
//! - 嵌套自定义结构体槽为 `*mut c_void`，经 `sub_desc.new_fn` / `sub_desc.release_fn` 管理生命周期。

use core::ffi::c_void;
use core::mem::size_of;

use edk::abi::reflect_type;
use edk::reflect::FieldDescRef;

use crate::wire::{is_valid_field_number, MAX_FIELD_NUMBER};

mod decode;
mod encode;

pub use decode::decode_struct_arg;
pub use encode::encode_struct_arg;

#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub(super) enum PbTypeOverride {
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
    pub(super) fn from_field(f: FieldDescRef<'_>) -> Self {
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
pub(super) fn is_pb_ignored(f: FieldDescRef<'_>) -> bool {
    f.attr_bool("忽略PB") == Some(true) || f.attr_bool("pb_ignore") == Some(true)
}

pub(super) fn resolve_field_tag(f: FieldDescRef<'_>, ordinal_1based: u32) -> Result<u32, String> {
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
pub(super) fn elem_byte_size(f: FieldDescRef<'_>) -> usize {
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
