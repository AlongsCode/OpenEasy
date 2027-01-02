//! 标准 gRPC 状态码、Percent 编解码、5 字节帧编解码以及 Protobuf Wire 基础读写原语。

use core::ffi::{c_char, c_void};
use core::future::Future;
use core::mem::size_of;
use core::ptr;
use core::slice;
use std::collections::HashMap;
use std::io::{Read, Write};

use edk::abi::{reflect_type, JsonBox, JsonHandle};
use edk::reflect::FieldDescRef;
use flate2::read::GzDecoder;
use flate2::write::GzEncoder;
use flate2::Compression;

use crate::runtime::tokio_rt;

// ============================================================================
// 1. 标准 gRPC 状态码、Percent 编解码与 5 字节帧编解码
// ============================================================================

pub const GRPC_OK: i32 = 0;
pub const GRPC_CANCELLED: i32 = 1;
pub const GRPC_UNKNOWN: i32 = 2;
pub const GRPC_INVALID_ARGUMENT: i32 = 3;
pub const GRPC_DEADLINE_EXCEEDED: i32 = 4;
pub const GRPC_NOT_FOUND: i32 = 5;
pub const GRPC_ALREADY_EXISTS: i32 = 6;
pub const GRPC_PERMISSION_DENIED: i32 = 7;
pub const GRPC_RESOURCE_EXHAUSTED: i32 = 8;
pub const GRPC_FAILED_PRECONDITION: i32 = 9;
pub const GRPC_ABORTED: i32 = 10;
pub const GRPC_OUT_OF_RANGE: i32 = 11;
pub const GRPC_UNIMPLEMENTED: i32 = 12;
pub const GRPC_INTERNAL: i32 = 13;
pub const GRPC_UNAVAILABLE: i32 = 14;
pub const GRPC_DATA_LOSS: i32 = 15;
pub const GRPC_UNAUTHENTICATED: i32 = 16;

/// 默认最大单帧消息体大小（64 MiB）。
pub const MAX_GRPC_MESSAGE_BYTES: usize = 64 * 1024 * 1024;

/// 将易语言 `@可错误` 错误码规范映射为标准 gRPC 状态码（1..=16）。
pub fn map_error_code_to_grpc_status(code: i32) -> i32 {
    match code {
        1..=16 => code,
        400 => GRPC_INVALID_ARGUMENT,
        401 => GRPC_UNAUTHENTICATED,
        403 => GRPC_PERMISSION_DENIED,
        404 => GRPC_NOT_FOUND,
        409 => GRPC_ALREADY_EXISTS,
        429 => GRPC_RESOURCE_EXHAUSTED,
        500 => GRPC_INTERNAL,
        501 => GRPC_UNIMPLEMENTED,
        503 => GRPC_UNAVAILABLE,
        504 => GRPC_DEADLINE_EXCEEDED,
        _ => GRPC_UNKNOWN,
    }
}

/// 按 gRPC HTTP/2 规范对 `grpc-message` 执行 percent-encoding（保留可打印 ASCII 0x20..=0x7E，不含 `%`）。
pub fn grpc_percent_encode(s: &str) -> String {
    const HEX: &[u8; 16] = b"0123456789ABCDEF";
    let mut out = String::with_capacity(s.len());
    for &b in s.as_bytes() {
        if (0x20..=0x7E).contains(&b) && b != b'%' {
            out.push(b as char);
        } else {
            out.push('%');
            out.push(HEX[(b >> 4) as usize] as char);
            out.push(HEX[(b & 0x0F) as usize] as char);
        }
    }
    out
}

/// 按 gRPC HTTP/2 规范对 `grpc-message` 执行 percent-decoding（保留字面 `+` 不转空格）。
pub fn grpc_percent_decode(s: &str) -> String {
    let bytes = s.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0usize;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            if let (Some(h), Some(l)) = (hex_nibble(bytes[i + 1]), hex_nibble(bytes[i + 2])) {
                out.push((h << 4) | l);
                i += 3;
                continue;
            }
        }
        out.push(bytes[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[inline]
fn hex_nibble(b: u8) -> Option<u8> {
    match b {
        b'0'..=b'9' => Some(b - b'0'),
        b'a'..=b'f' => Some(b - b'a' + 10),
        b'A'..=b'F' => Some(b - b'A' + 10),
        _ => None,
    }
}

/// 编码标准 gRPC 5 字节 Length-Prefixed 帧：`[compressed: u8, len: u32 BE] + payload`。
pub fn encode_grpc_frame(payload: &[u8], gzip: bool) -> Result<Vec<u8>, String> {
    let (flag, body_cow): (u8, Vec<u8>) = if gzip {
        let mut enc = GzEncoder::new(Vec::new(), Compression::fast());
        enc.write_all(payload)
            .map_err(|e| format!("gRPC gzip 压缩失败: {e}"))?;
        let compressed = enc
            .finish()
            .map_err(|e| format!("gRPC gzip 结束失败: {e}"))?;
        (1u8, compressed)
    } else {
        (0u8, payload.to_vec())
    };
    if body_cow.len() > MAX_GRPC_MESSAGE_BYTES {
        return Err(format!(
            "gRPC 消息帧超过最大限制 ({} > {} 字节)",
            body_cow.len(),
            MAX_GRPC_MESSAGE_BYTES
        ));
    }
    let mut out = Vec::with_capacity(5 + body_cow.len());
    out.push(flag);
    out.extend_from_slice(&(body_cow.len() as u32).to_be_bytes());
    out.extend_from_slice(&body_cow);
    Ok(out)
}

/// 解码标准 gRPC 5 字节 Length-Prefixed 帧（支持 `0=未压缩` 与 `1=gzip` 解压）。
pub fn decode_grpc_frame(frame: &[u8]) -> Result<Vec<u8>, (i32, String)> {
    decode_grpc_frame_with_encoding(frame, "gzip")
}

/// 按给定 `grpc-encoding` 头解码标准 gRPC 5 字节帧。
pub fn decode_grpc_frame_with_encoding(
    frame: &[u8],
    encoding: &str,
) -> Result<Vec<u8>, (i32, String)> {
    if frame.len() < 5 {
        return Err((
            GRPC_INVALID_ARGUMENT,
            format!("gRPC 帧头不完整（期望至少 5 字节，实际 {} 字节）", frame.len()),
        ));
    }
    let compressed = frame[0];
    if compressed != 0 && compressed != 1 {
        return Err((
            GRPC_INTERNAL,
            format!("gRPC 帧压缩标志非法: {compressed}（仅支持 0 或 1）"),
        ));
    }
    let len = u32::from_be_bytes([frame[1], frame[2], frame[3], frame[4]]) as usize;
    if len > MAX_GRPC_MESSAGE_BYTES {
        return Err((
            GRPC_RESOURCE_EXHAUSTED,
            format!("gRPC 消息长度超过上限 ({len} > {MAX_GRPC_MESSAGE_BYTES})"),
        ));
    }
    let expected = 5usize
        .checked_add(len)
        .ok_or_else(|| (GRPC_INVALID_ARGUMENT, "gRPC 帧长度溢出".to_string()))?;
    if frame.len() < expected {
        return Err((
            GRPC_INVALID_ARGUMENT,
            format!(
                "gRPC 帧数据被截断（声明 {len} 字节，实际仅余 {} 字节）",
                frame.len() - 5
            ),
        ));
    }
    if frame.len() > expected {
        return Err((
            GRPC_INVALID_ARGUMENT,
            format!(
                "gRPC 帧尾部包含多余字节（声明 {len} 字节，实际 {} 字节）",
                frame.len() - 5
            ),
        ));
    }
    let payload = &frame[5..expected];
    if compressed == 0 {
        return Ok(payload.to_vec());
    }
    let enc_norm = encoding.trim().to_ascii_lowercase();
    if !enc_norm.is_empty() && enc_norm != "gzip" && enc_norm != "identity" {
        return Err((
            GRPC_UNIMPLEMENTED,
            format!("不支持的 grpc-encoding 压缩算法: {encoding}"),
        ));
    }
    let mut dec = GzDecoder::new(payload).take((MAX_GRPC_MESSAGE_BYTES as u64) + 1);
    let mut out = Vec::new();
    dec.read_to_end(&mut out)
        .map_err(|e| (GRPC_INTERNAL, format!("gRPC gzip 解压失败: {e}")))?;
    if out.len() > MAX_GRPC_MESSAGE_BYTES {
        return Err((
            GRPC_RESOURCE_EXHAUSTED,
            "gRPC 解压后消息大小超过上限".to_string(),
        ));
    }
    Ok(out)
}

#[inline]
pub(super) fn block_on_rt<F: Future>(fut: F) -> F::Output {
    if tokio::runtime::Handle::try_current().is_ok() {
        tokio::task::block_in_place(|| tokio_rt().block_on(fut))
    } else {
        tokio_rt().block_on(fut)
    }
}

pub(super) fn metadata_map_to_json(map: &HashMap<String, String>) -> String {
    let mut obj = serde_json::Map::new();
    let mut keys: Vec<&String> = map.keys().collect();
    keys.sort();
    for k in keys {
        if let Some(v) = map.get(k) {
            obj.insert(k.clone(), serde_json::Value::String(v.clone()));
        }
    }
    serde_json::Value::Object(obj).to_string()
}

// ============================================================================
// 2. Protobuf Wire 基础常量、ZigZag / Varint / Fixed / Len 编解码与元数据工具
// ============================================================================

pub(super) const WIRE_VARINT: u8 = 0;
pub(super) const WIRE_FIXED64: u8 = 1;
pub(super) const WIRE_LEN: u8 = 2;
pub(super) const WIRE_START_GROUP: u8 = 3;
pub(super) const WIRE_END_GROUP: u8 = 4;
pub(super) const WIRE_FIXED32: u8 = 5;

pub(super) const MAX_PB_FIELD_NUMBER: u32 = 536_870_911;
pub(super) const MAX_PB_RECURSION_DEPTH: usize = 64;

#[inline]
pub(super) const fn encode_zigzag32(v: i32) -> u32 {
    ((v << 1) ^ (v >> 31)) as u32
}

#[inline]
pub(super) const fn decode_zigzag32(v: u32) -> i32 {
    ((v >> 1) as i32) ^ -((v & 1) as i32)
}

#[inline]
pub(super) const fn encode_zigzag64(v: i64) -> u64 {
    ((v << 1) ^ (v >> 63)) as u64
}

#[inline]
pub(super) const fn decode_zigzag64(v: u64) -> i64 {
    ((v >> 1) as i64) ^ -((v & 1) as i64)
}

#[inline]
pub(super) fn write_varint(buf: &mut Vec<u8>, mut v: u64) {
    while v >= 0x80 {
        buf.push(((v as u8) & 0x7F) | 0x80);
        v >>= 7;
    }
    buf.push(v as u8);
}

pub(super) fn read_varint(data: &[u8], pos: &mut usize) -> Result<u64, String> {
    let mut result = 0u64;
    let mut shift = 0u32;
    while *pos < data.len() {
        let b = data[*pos];
        *pos += 1;
        if shift == 63 {
            if b > 0x01 {
                return Err("Protobuf varint 溢出 64 位".to_string());
            }
            result |= (b as u64) << 63;
            return Ok(result);
        }
        result |= ((b & 0x7F) as u64) << shift;
        if (b & 0x80) == 0 {
            return Ok(result);
        }
        shift += 7;
    }
    Err("Protobuf varint 截断".to_string())
}

#[inline]
pub(super) fn write_tag(buf: &mut Vec<u8>, field_num: u32, wire_type: u8) {
    write_varint(buf, ((field_num as u64) << 3) | (wire_type as u64));
}

pub(super) fn read_tag(data: &[u8], pos: &mut usize) -> Result<(u32, u8), String> {
    let raw = read_varint(data, pos)?;
    if raw > u32::MAX as u64 {
        return Err(format!("Protobuf 字段标签溢出: {raw}"));
    }
    let tag = raw as u32;
    let field_num = tag >> 3;
    let wire_type = (tag & 0x07) as u8;
    if !(1..=MAX_PB_FIELD_NUMBER).contains(&field_num) {
        return Err(format!("Protobuf 非法字段号: {field_num}"));
    }
    if wire_type > WIRE_FIXED32 {
        return Err(format!("Protobuf 非法 wire type: {wire_type}"));
    }
    Ok((field_num, wire_type))
}

#[inline]
pub(super) fn write_fixed32(buf: &mut Vec<u8>, v: u32) {
    buf.extend_from_slice(&v.to_le_bytes());
}

pub(super) fn read_fixed32(data: &[u8], pos: &mut usize) -> Result<u32, String> {
    let end = pos.checked_add(4).ok_or_else(|| "fixed32 偏移溢出".to_string())?;
    let bytes: [u8; 4] = data
        .get(*pos..end)
        .and_then(|s| s.try_into().ok())
        .ok_or_else(|| "Protobuf fixed32 截断".to_string())?;
    *pos = end;
    Ok(u32::from_le_bytes(bytes))
}

#[inline]
pub(super) fn write_fixed64(buf: &mut Vec<u8>, v: u64) {
    buf.extend_from_slice(&v.to_le_bytes());
}

pub(super) fn read_fixed64(data: &[u8], pos: &mut usize) -> Result<u64, String> {
    let end = pos.checked_add(8).ok_or_else(|| "fixed64 偏移溢出".to_string())?;
    let bytes: [u8; 8] = data
        .get(*pos..end)
        .and_then(|s| s.try_into().ok())
        .ok_or_else(|| "Protobuf fixed64 截断".to_string())?;
    *pos = end;
    Ok(u64::from_le_bytes(bytes))
}

#[inline]
pub(super) fn write_bytes_field(buf: &mut Vec<u8>, field_num: u32, payload: &[u8]) {
    write_tag(buf, field_num, WIRE_LEN);
    write_varint(buf, payload.len() as u64);
    buf.extend_from_slice(payload);
}

pub(super) fn read_len_slice<'a>(data: &'a [u8], pos: &mut usize) -> Result<&'a [u8], String> {
    let raw_len = read_varint(data, pos)?;
    if raw_len > i32::MAX as u64 {
        return Err(format!("Protobuf 长度字段越界: {raw_len}"));
    }
    let len = raw_len as usize;
    let end = pos.checked_add(len).ok_or_else(|| "长度字段偏移溢出".to_string())?;
    if end > data.len() {
        return Err(format!(
            "Protobuf 长度受限字段越界（声明 {len} 字节，仅剩 {} 字节）",
            data.len() - *pos
        ));
    }
    let s = &data[*pos..end];
    *pos = end;
    Ok(s)
}

pub(super) fn skip_field(
    data: &[u8],
    pos: &mut usize,
    wire_type: u8,
    field_num: u32,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_PB_RECURSION_DEPTH {
        return Err("Protobuf 嵌套深度超限".to_string());
    }
    match wire_type {
        WIRE_VARINT => {
            let _ = read_varint(data, pos)?;
            Ok(())
        }
        WIRE_FIXED64 => {
            let _ = read_fixed64(data, pos)?;
            Ok(())
        }
        WIRE_LEN => {
            let _ = read_len_slice(data, pos)?;
            Ok(())
        }
        WIRE_FIXED32 => {
            let _ = read_fixed32(data, pos)?;
            Ok(())
        }
        WIRE_START_GROUP => {
            while *pos < data.len() {
                let (inner_num, inner_wt) = read_tag(data, pos)?;
                if inner_wt == WIRE_END_GROUP {
                    if inner_num == field_num {
                        return Ok(());
                    }
                    return Err(format!(
                        "Protobuf Group 结束标签不匹配（期望 {field_num}，实际 {inner_num}）"
                    ));
                }
                skip_field(data, pos, inner_wt, inner_num, depth + 1)?;
            }
            Err(format!("Protobuf Group {field_num} 缺少结束标签"))
        }
        WIRE_END_GROUP => Err(format!("Protobuf 遇到未配对 Group 结束标签: {field_num}")),
        _ => Err(format!("Protobuf 未知 wire type: {wire_type}")),
    }
}

#[derive(Clone, Debug)]
pub(super) enum PbWireVal {
    Varint(u64),
    Fixed64(u64),
    Len(Vec<u8>),
    Fixed32(u32),
}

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

pub(super) fn resolve_pb_field_tag(f: FieldDescRef<'_>, ordinal_1based: u32) -> Result<u32, String> {
    if let Some(raw_str) = f.attr("字段号").or_else(|| f.attr("pb_tag")) {
        let parsed = raw_str
            .trim()
            .parse::<i64>()
            .map_err(|_| format!("成员「{}」的 @字段号 无效: {raw_str}", f.name()))?;
        if parsed <= 0 || parsed > MAX_PB_FIELD_NUMBER as i64 {
            return Err(format!(
                "成员「{}」的 @字段号 超出范围 (1..={MAX_PB_FIELD_NUMBER}): {parsed}",
                f.name()
            ));
        }
        return Ok(parsed as u32);
    }
    if !(1..=MAX_PB_FIELD_NUMBER).contains(&ordinal_1based) {
        return Err(format!("成员「{}」自动序号超界: {ordinal_1based}", f.name()));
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

pub(super) unsafe fn stringify_json_box(box_ptr: *const c_void) -> Option<Vec<u8>> {
    if box_ptr.is_null() {
        return None;
    }
    let jvt = edk::host::json_vtable().as_ref()?;
    let h = (*(box_ptr as *const JsonBox)).handle;
    if h.is_null() {
        return None;
    }
    let mut buf = Vec::<u8>::new();
    unsafe extern "C" fn sink(data: *const c_char, len: usize, user: *mut c_void) {
        let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| unsafe {
            if !data.is_null() && !user.is_null() && len > 0 {
                let out = &mut *(user as *mut Vec<u8>);
                out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
            }
        }));
    }
    (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
    Some(buf)
}

pub(super) unsafe fn alloc_json_box_from_bytes(bytes: &[u8]) -> *mut c_void {
    let box_ptr = edk::host::alloc(size_of::<*mut JsonHandle>()) as *mut *mut JsonHandle;
    if box_ptr.is_null() {
        return ptr::null_mut();
    }
    *box_ptr = ptr::null_mut();
    if let Some(jvt) = edk::host::json_vtable().as_ref() {
        if !bytes.is_empty() {
            let ok = (jvt.parse)(
                box_ptr,
                bytes.as_ptr() as *const c_char,
                bytes.len(),
                None,
                ptr::null_mut(),
            );
            if ok == 0 && (*box_ptr).is_null() {
                *box_ptr = (jvt.create_null)();
            }
        } else {
            *box_ptr = (jvt.create_null)();
        }
    }
    box_ptr as *mut c_void
}

pub(super) unsafe fn free_json_box(box_ptr: *mut c_void) {
    if box_ptr.is_null() {
        return;
    }
    if let Some(jvt) = edk::host::json_vtable().as_ref() {
        let jb = box_ptr as *mut JsonBox;
        if !(*jb).handle.is_null() {
            (jvt.release)((*jb).handle);
        }
    }
    edk::host::free(box_ptr);
}
