//! 原生 HTTP/2 gRPC 协议引擎（服务端 + 客户端 + Protobuf Wire ↔ `ReflectStructDesc` v2 桥接
//! + 基于 EDK `AttrSchema` v2 `hook_cmd_slot` 的 `@gRPC服务` / `@gRPC方法` 启动期自动挂载）。
//!
//! 零重型 proc-macro 依赖，完全复用 `internet` 现有 Hyper 1.x HTTP/2、Rustls 0.23（ALPN `h2`）、
//! `flate2` gzip 压缩与单例 Tokio 异步运行时。

use core::convert::Infallible;
use core::ffi::{c_char, c_void, CStr};
use core::future::Future;
use core::mem::size_of;
use core::pin::Pin;
use core::ptr;
use core::slice;
use core::task::{Context, Poll};
use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::fs::File;
use std::io::{BufReader, Read, Write};
use std::net::SocketAddr;
use std::sync::atomic::{AtomicBool, AtomicI32, AtomicU16, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock, RwLock};
use std::time::{Duration, Instant};

use bytes::Bytes;
use edk::abi::{
    reflect_type, Bool, DataType, ErrorInfoData, JsonBox, JsonHandle, MDataInf,
    PfnAttrHookInvoke, ReflectStructDesc, DT_IS_ARY, DT_IS_VAR, JSON_DATA_TYPE, SDT_BIN, SDT_BOOL,
    SDT_BYTE, SDT_DATE_TIME, SDT_DOUBLE, SDT_FLOAT, SDT_INT, SDT_INT64, SDT_INT_PTR, SDT_NULL,
    SDT_SHORT, SDT_TEXT, SDT_UINT16, SDT_UINT32, SDT_UINT64,
};
use edk::reflect::{AttrHookRegRef, FieldDescRef, StructArgRef, StructDescRef};
use flate2::read::GzDecoder;
use flate2::write::GzEncoder;
use flate2::Compression;
use http::header::{HeaderMap, HeaderName, HeaderValue};
use http::{Method, Request, Response, StatusCode, Uri, Version};
use http_body_util::{BodyExt, Full};
use hyper::body::{Body, Frame, Incoming};
use hyper::client::conn::http2 as h2_client;
use hyper::server::conn::http2 as h2_server;
use hyper::service::service_fn;
use hyper_util::rt::{TokioExecutor, TokioIo};
use rustls::pki_types::ServerName;
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{oneshot, watch, Mutex as AsyncMutex, Notify};
use tokio::time::timeout;
use tokio_rustls::{TlsAcceptor, TlsConnector};

use crate::runtime::{complete_async_error, ensure_rustls_provider, tokio_rt};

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
fn block_on_rt<F: Future>(fut: F) -> F::Output {
    if tokio::runtime::Handle::try_current().is_ok() {
        tokio::task::block_in_place(|| tokio_rt().block_on(fut))
    } else {
        tokio_rt().block_on(fut)
    }
}

// ============================================================================
// 2. 内置轻量 Protobuf Wire ↔ ReflectStructDesc v2 桥接编解码器
//    （与 easycl 内存布局及 eproto/struct_codec.rs 逐字节兼容）
// ============================================================================

const WIRE_VARINT: u8 = 0;
const WIRE_FIXED64: u8 = 1;
const WIRE_LEN: u8 = 2;
const WIRE_START_GROUP: u8 = 3;
const WIRE_END_GROUP: u8 = 4;
const WIRE_FIXED32: u8 = 5;

const MAX_PB_FIELD_NUMBER: u32 = 536_870_911;
const MAX_PB_RECURSION_DEPTH: usize = 64;

#[inline]
const fn encode_zigzag32(v: i32) -> u32 {
    ((v << 1) ^ (v >> 31)) as u32
}

#[inline]
const fn decode_zigzag32(v: u32) -> i32 {
    ((v >> 1) as i32) ^ -((v & 1) as i32)
}

#[inline]
const fn encode_zigzag64(v: i64) -> u64 {
    ((v << 1) ^ (v >> 63)) as u64
}

#[inline]
const fn decode_zigzag64(v: u64) -> i64 {
    ((v >> 1) as i64) ^ -((v & 1) as i64)
}

#[inline]
fn write_varint(buf: &mut Vec<u8>, mut v: u64) {
    while v >= 0x80 {
        buf.push(((v as u8) & 0x7F) | 0x80);
        v >>= 7;
    }
    buf.push(v as u8);
}

fn read_varint(data: &[u8], pos: &mut usize) -> Result<u64, String> {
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
fn write_tag(buf: &mut Vec<u8>, field_num: u32, wire_type: u8) {
    write_varint(buf, ((field_num as u64) << 3) | (wire_type as u64));
}

fn read_tag(data: &[u8], pos: &mut usize) -> Result<(u32, u8), String> {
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
fn write_fixed32(buf: &mut Vec<u8>, v: u32) {
    buf.extend_from_slice(&v.to_le_bytes());
}

fn read_fixed32(data: &[u8], pos: &mut usize) -> Result<u32, String> {
    let end = pos.checked_add(4).ok_or_else(|| "fixed32 偏移溢出".to_string())?;
    if end > data.len() {
        return Err("Protobuf fixed32 截断".to_string());
    }
    let bytes: [u8; 4] = data[*pos..end].try_into().unwrap();
    *pos = end;
    Ok(u32::from_le_bytes(bytes))
}

#[inline]
fn write_fixed64(buf: &mut Vec<u8>, v: u64) {
    buf.extend_from_slice(&v.to_le_bytes());
}

fn read_fixed64(data: &[u8], pos: &mut usize) -> Result<u64, String> {
    let end = pos.checked_add(8).ok_or_else(|| "fixed64 偏移溢出".to_string())?;
    if end > data.len() {
        return Err("Protobuf fixed64 截断".to_string());
    }
    let bytes: [u8; 8] = data[*pos..end].try_into().unwrap();
    *pos = end;
    Ok(u64::from_le_bytes(bytes))
}

#[inline]
fn write_bytes_field(buf: &mut Vec<u8>, field_num: u32, payload: &[u8]) {
    write_tag(buf, field_num, WIRE_LEN);
    write_varint(buf, payload.len() as u64);
    buf.extend_from_slice(payload);
}

fn read_len_slice<'a>(data: &'a [u8], pos: &mut usize) -> Result<&'a [u8], String> {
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

fn skip_field(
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
enum PbWireVal {
    Varint(u64),
    Fixed64(u64),
    Len(Vec<u8>),
    Fixed32(u32),
}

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

fn resolve_pb_field_tag(f: FieldDescRef<'_>, ordinal_1based: u32) -> Result<u32, String> {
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

unsafe fn stringify_json_box(box_ptr: *const c_void) -> Option<Vec<u8>> {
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
        if !data.is_null() && !user.is_null() && len > 0 {
            let out = &mut *(user as *mut Vec<u8>);
            out.extend_from_slice(slice::from_raw_parts(data as *const u8, len));
        }
    }
    (jvt.stringify)(h, 0, Some(sink), &mut buf as *mut Vec<u8> as *mut c_void);
    Some(buf)
}

unsafe fn alloc_json_box_from_bytes(bytes: &[u8]) -> *mut c_void {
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

unsafe fn free_json_box(box_ptr: *mut c_void) {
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

        let last = values.last().unwrap();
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

// ============================================================================
// 3. 全局 gRPC 自动路由表（`@gRPC服务` + `@gRPC方法` via `AttrHookRegRef`）
// ============================================================================

#[derive(Clone, Copy)]
struct SendStructDescPtr(*const ReflectStructDesc);
unsafe impl Send for SendStructDescPtr {}
unsafe impl Sync for SendStructDescPtr {}

impl SendStructDescPtr {
    #[inline]
    unsafe fn as_ref<'a>(self) -> Option<StructDescRef<'a>> {
        StructDescRef::from_ptr(self.0)
    }
}

#[derive(Clone)]
pub struct GrpcParamSpec {
    pub type_id: u32,
    struct_desc: Option<SendStructDescPtr>,
}

#[derive(Clone)]
pub struct GrpcAutoMethod {
    pub path: String,
    pub service: String,
    pub method: String,
    pub target_name: String,
    pub is_async: bool,
    pub is_fallible: bool,
    pub has_return: bool,
    pub return_type: u32,
    target_struct: Option<SendStructDescPtr>,
    pub params: Vec<GrpcParamSpec>,
    pub invoke_thunk: PfnAttrHookInvoke,
}

pub type CustomGrpcHandlerFn =
    Arc<dyn Fn(&[u8], &HashMap<String, String>) -> Result<Vec<u8>, (i32, String)> + Send + Sync>;

#[derive(Clone)]
pub enum GrpcHandler {
    Auto(Arc<GrpcAutoMethod>),
    Custom(CustomGrpcHandlerFn),
}

fn global_grpc_handlers() -> &'static RwLock<BTreeMap<String, GrpcHandler>> {
    static MAP: OnceLock<RwLock<BTreeMap<String, GrpcHandler>>> = OnceLock::new();
    MAP.get_or_init(|| RwLock::new(BTreeMap::new()))
}

#[cfg(test)]
pub fn clear_global_grpc_handlers_for_test() {
    global_grpc_handlers()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .clear();
}

/// 规范化 gRPC 路径为 `/<service>/<method>` 形式。
pub fn normalize_grpc_path(raw: &str) -> String {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return "/".to_string();
    }
    if trimmed.starts_with('/') {
        trimmed.to_string()
    } else {
        format!("/{trimmed}")
    }
}

/// 解析编译器启动期传入的 `AttrHookRegistration` 并注册到全局 gRPC 方法路由表。
pub fn register_grpc_hook(reg: AttrHookRegRef<'_>) -> Result<String, String> {
    let Some(thunk) = reg.invoke_thunk() else {
        return Err(format!(
            "gRPC 方法「{}」缺少 invoke_thunk 回调指针",
            reg.target_name()
        ));
    };

    let raw_method = reg.attr_value().trim();
    let raw_service = reg
        .owner_attr("gRPC服务")
        .or_else(|| reg.owner_attr("grpc_service"))
        .unwrap_or("")
        .trim();

    let (full_path, service, method) = if raw_method.starts_with('/') {
        let trimmed = raw_method.trim_start_matches('/');
        let (s, m) = trimmed.split_once('/').unwrap_or(("", trimmed));
        (raw_method.to_string(), s.to_string(), m.to_string())
    } else if let Some((s, m)) = raw_method.split_once('/') {
        let s = s.trim_matches('/');
        let m = m.trim_matches('/');
        (format!("/{s}/{m}"), s.to_string(), m.to_string())
    } else {
        let svc = if !raw_service.is_empty() {
            raw_service.trim_matches('/')
        } else if !reg.owner_name().trim().is_empty() {
            reg.owner_name().trim().trim_matches('/')
        } else {
            "default"
        };
        let m = if !raw_method.is_empty() {
            raw_method.trim_matches('/')
        } else {
            reg.target_name().trim().trim_matches('/')
        };
        (format!("/{svc}/{m}"), svc.to_string(), m.to_string())
    };

    let mut params = Vec::with_capacity(reg.params().len());
    for p in reg.params() {
        let sdesc = if !p.struct_desc.is_null() {
            Some(SendStructDescPtr(p.struct_desc))
        } else {
            None
        };
        params.push(GrpcParamSpec {
            type_id: p.type_id,
            struct_desc: sdesc,
        });
    }

    let target_struct = reg
        .target_struct()
        .map(|d| SendStructDescPtr(d.as_raw()));

    let entry = Arc::new(GrpcAutoMethod {
        path: full_path.clone(),
        service,
        method,
        target_name: reg.target_name().to_string(),
        is_async: reg.is_async(),
        is_fallible: reg.is_fallible(),
        has_return: reg.has_return(),
        return_type: reg.return_type(),
        target_struct,
        params,
        invoke_thunk: thunk,
    });

    global_grpc_handlers()
        .write()
        .unwrap_or_else(|e| e.into_inner())
        .insert(full_path.clone(), GrpcHandler::Auto(entry));
    Ok(full_path)
}

pub fn global_grpc_method_count() -> usize {
    global_grpc_handlers()
        .read()
        .unwrap_or_else(|e| e.into_inner())
        .len()
}

/// 持有通过宿主堆分配的输入参数缓冲区，在处理器执行结束后统一安全释放。
enum OwnedInputArg {
    Text(*mut c_char),
    Bin(*mut u8),
    Json(*mut c_void),
    Struct {
        desc: SendStructDescPtr,
        ptr: *mut c_void,
    },
}

unsafe impl Send for OwnedInputArg {}

struct InputArgsGuard {
    args: Vec<MDataInf>,
    owned: Vec<OwnedInputArg>,
}

// `args` 里的裸指针全部指向 `owned` 中独立分配的宿主堆内存，在调用完成前只由此守卫独占拥有。
unsafe impl Send for InputArgsGuard {}

impl Drop for InputArgsGuard {
    fn drop(&mut self) {
        for item in self.owned.drain(..) {
            unsafe {
                match item {
                    OwnedInputArg::Text(p) if !p.is_null() => edk::host::free(p as *mut c_void),
                    OwnedInputArg::Bin(p) if !p.is_null() => edk::host::free(p as *mut c_void),
                    OwnedInputArg::Json(p) if !p.is_null() => free_json_box(p),
                    OwnedInputArg::Struct { desc, ptr } if !ptr.is_null() => {
                        if let Some(d) = desc.as_ref() {
                            release_pb_struct_ptr(d, ptr);
                        } else {
                            edk::host::free(ptr);
                        }
                    }
                    _ => {}
                }
            }
        }
    }
}

fn prepare_auto_method_args(
    method: &GrpcAutoMethod,
    req_bytes: &[u8],
    metadata: &HashMap<String, String>,
) -> Result<InputArgsGuard, (i32, String)> {
    let mut guard = InputArgsGuard {
        args: Vec::with_capacity(method.params.len()),
        owned: Vec::new(),
    };

    for (idx, p) in method.params.iter().enumerate() {
        let mut md = MDataInf::zeroed();
        let base_ty = p.type_id & !(DT_IS_VAR | DT_IS_ARY);
        if idx == 0 {
            if let Some(sdesc_ptr) = p.struct_desc {
                let desc = unsafe { sdesc_ptr.as_ref() }.ok_or_else(|| {
                    (
                        GRPC_INTERNAL,
                        format!("gRPC 方法「{}」首参结构体描述表无效", method.path),
                    )
                })?;
                let obj_ptr = unsafe { alloc_and_decode_pb_struct(req_bytes, desc) }
                    .map_err(|e| (GRPC_INVALID_ARGUMENT, format!("请求 Protobuf 解码失败: {e}")))?;
                md.dt_data_type = p.type_id;
                md.value.compound_data = obj_ptr;
                guard.owned.push(OwnedInputArg::Struct {
                    desc: sdesc_ptr,
                    ptr: obj_ptr,
                });
            } else {
                match base_ty {
                    SDT_BIN => {
                        let bp = edk::host::clone_bin(req_bytes);
                        md.dt_data_type = SDT_BIN;
                        md.value.bin_ptr = bp;
                        guard.owned.push(OwnedInputArg::Bin(bp));
                    }
                    SDT_TEXT => {
                        let s = String::from_utf8_lossy(req_bytes);
                        let tp = edk::host::clone_text(&s);
                        md.dt_data_type = SDT_TEXT;
                        md.value.text_ptr = tp;
                        guard.owned.push(OwnedInputArg::Text(tp));
                    }
                    JSON_DATA_TYPE => {
                        let jp = unsafe { alloc_json_box_from_bytes(req_bytes) };
                        md.dt_data_type = JSON_DATA_TYPE;
                        md.value.compound_data = jp;
                        guard.owned.push(OwnedInputArg::Json(jp));
                    }
                    SDT_INT => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_INT;
                        md.value.int_val = s.trim().parse::<i32>().unwrap_or(0);
                    }
                    SDT_INT64 => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_INT64;
                        md.value.int64_val = s.trim().parse::<i64>().unwrap_or(0);
                    }
                    SDT_DOUBLE => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_DOUBLE;
                        md.value.double_val = s.trim().parse::<f64>().unwrap_or(0.0);
                    }
                    SDT_FLOAT => {
                        let s = String::from_utf8_lossy(req_bytes);
                        md.dt_data_type = SDT_FLOAT;
                        md.value.float_val = s.trim().parse::<f32>().unwrap_or(0.0);
                    }
                    SDT_BOOL => {
                        let s = String::from_utf8_lossy(req_bytes);
                        let t = s.trim();
                        md.dt_data_type = SDT_BOOL;
                        md.value.bool_val =
                            if t == "1" || t.eq_ignore_ascii_case("true") || t == "真" {
                                1
                            } else {
                                0
                            };
                    }
                    _ => {
                        md.dt_data_type = p.type_id;
                    }
                }
            }
        } else if idx == 1 && (base_ty == SDT_TEXT || base_ty == JSON_DATA_TYPE) {
            let meta_json = metadata_map_to_json(metadata);
            if base_ty == SDT_TEXT {
                let tp = edk::host::clone_text(&meta_json);
                md.dt_data_type = SDT_TEXT;
                md.value.text_ptr = tp;
                guard.owned.push(OwnedInputArg::Text(tp));
            } else {
                let jp = unsafe { alloc_json_box_from_bytes(meta_json.as_bytes()) };
                md.dt_data_type = JSON_DATA_TYPE;
                md.value.compound_data = jp;
                guard.owned.push(OwnedInputArg::Json(jp));
            }
        } else {
            md.dt_data_type = p.type_id;
        }
        guard.args.push(md);
    }

    Ok(guard)
}

unsafe fn extract_error_info(err: &ErrorInfoData) -> (i32, String) {
    let ecode = { err.code };
    let msg_ptr = { err.msg };
    let src_ptr = { err.source };
    let trace_ptr = { err.trace };

    let emsg = if msg_ptr.is_null() {
        String::new()
    } else {
        let s = CStr::from_ptr(msg_ptr).to_string_lossy().into_owned();
        edk::host::free(msg_ptr as *mut c_void);
        s
    };
    if !src_ptr.is_null() {
        edk::host::free(src_ptr as *mut c_void);
    }
    if !trace_ptr.is_null() {
        edk::host::free(trace_ptr as *mut c_void);
    }
    let grpc_code = map_error_code_to_grpc_status(ecode);
    (grpc_code, emsg)
}

/// 将处理器返回的 `MDataInf` 编码为 gRPC 响应体字节，并释放返回值占用的宿主堆资源。
unsafe fn encode_and_free_return_mdata(
    ret: MDataInf,
    target_struct: Option<SendStructDescPtr>,
    declared_ret_type: u32,
) -> Result<Vec<u8>, (i32, String)> {
    let dt = { ret.dt_data_type };
    let is_var = (dt & DT_IS_VAR) != 0;
    let base: DataType = dt & !(DT_IS_VAR | DT_IS_ARY);

    if let Some(sdesc_ptr) = target_struct {
        let obj_ptr = if is_var && !ret.value.pp_compound_data.is_null() {
            *ret.value.pp_compound_data
        } else {
            ret.value.compound_data
        };
        if obj_ptr.is_null() {
            return Ok(Vec::new());
        }
        let desc = sdesc_ptr.as_ref().ok_or_else(|| {
            (
                GRPC_INTERNAL,
                "gRPC 响应结构体描述表无效".to_string(),
            )
        })?;
        let encoded = encode_pb_struct_ptr(desc, obj_ptr)
            .map_err(|e| (GRPC_INTERNAL, format!("响应结构体 Protobuf 编码失败: {e}")));
        release_pb_struct_ptr(desc, obj_ptr);
        return encoded;
    }

    let effective = if base != SDT_NULL {
        base
    } else {
        declared_ret_type & !(DT_IS_VAR | DT_IS_ARY)
    };

    match effective {
        SDT_NULL => Ok(Vec::new()),
        SDT_BIN => {
            let bp = if is_var && !ret.value.pp_bin.is_null() {
                *ret.value.pp_bin
            } else {
                ret.value.bin_ptr
            };
            let out = edk::marshal::bin_to_slice(bp).to_vec();
            if !bp.is_null() && !is_var {
                edk::host::free(bp as *mut c_void);
            }
            Ok(out)
        }
        SDT_TEXT => {
            let tp = if is_var && !ret.value.pp_text.is_null() {
                *ret.value.pp_text
            } else {
                ret.value.text_ptr
            };
            let out = if tp.is_null() {
                Vec::new()
            } else {
                CStr::from_ptr(tp).to_bytes().to_vec()
            };
            if !tp.is_null() && !is_var {
                edk::host::free(tp as *mut c_void);
            }
            Ok(out)
        }
        JSON_DATA_TYPE => {
            let jp = if is_var && !ret.value.pp_compound_data.is_null() {
                *ret.value.pp_compound_data
            } else {
                ret.value.compound_data
            };
            let out = stringify_json_box(jp).unwrap_or_default();
            if !jp.is_null() && !is_var {
                free_json_box(jp);
            }
            Ok(out)
        }
        SDT_INT => {
            let v = if is_var && !ret.value.p_int.is_null() {
                *ret.value.p_int
            } else {
                ret.value.int_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_INT64 => {
            let v = if is_var && !ret.value.p_int64.is_null() {
                *ret.value.p_int64
            } else {
                ret.value.int64_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_UINT32 => {
            let v = if is_var && !ret.value.p_uint.is_null() {
                *ret.value.p_uint
            } else {
                ret.value.uint_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_UINT64 => {
            let v = if is_var && !ret.value.p_uint64.is_null() {
                *ret.value.p_uint64
            } else {
                ret.value.uint64_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_SHORT => {
            let v = if is_var && !ret.value.p_short.is_null() {
                *ret.value.p_short
            } else {
                ret.value.short_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_UINT16 => {
            let v = if is_var && !ret.value.p_uint16.is_null() {
                *ret.value.p_uint16
            } else {
                ret.value.uint16_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_BYTE => {
            let v = if is_var && !ret.value.p_byte.is_null() {
                *ret.value.p_byte
            } else {
                ret.value.byte_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_FLOAT => {
            let v = if is_var && !ret.value.p_float.is_null() {
                *ret.value.p_float
            } else {
                ret.value.float_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_DOUBLE | SDT_DATE_TIME => {
            let v = if is_var && !ret.value.p_double.is_null() {
                *ret.value.p_double
            } else {
                ret.value.double_val
            };
            Ok(v.to_string().into_bytes())
        }
        SDT_BOOL => {
            let v = if is_var && !ret.value.p_bool.is_null() {
                *ret.value.p_bool != 0
            } else {
                ret.value.bool_val != 0
            };
            Ok((if v { "true" } else { "false" }).as_bytes().to_vec())
        }
        SDT_INT_PTR => {
            let v = if is_var && !ret.value.p_intptr.is_null() {
                *ret.value.p_intptr
            } else {
                ret.value.intptr_val
            };
            Ok(v.to_string().into_bytes())
        }
        _ => Ok(Vec::new()),
    }
}

unsafe fn consume_completed_grpc_task(
    avt: &edk::abi::AsyncVTable,
    tid: i64,
    target_struct: Option<SendStructDescPtr>,
    declared_ret_type: u32,
) -> Result<Vec<u8>, (i32, String)> {
    let mut err_res: Option<(i32, String)> = None;
    if (avt.struct_size as usize) >= size_of::<edk::abi::AsyncVTable>() {
        let mut err = ErrorInfoData::zeroed();
        if (avt.take_error)(tid, &mut err) != 0 {
            err_res = Some(extract_error_info(&err));
        }
    }
    if let Some(e) = err_res {
        Err(e)
    } else {
        let mut val = MDataInf::zeroed();
        if (avt.take_result)(tid, &mut val) != 0 {
            encode_and_free_return_mdata(val, target_struct, declared_ret_type)
        } else {
            Ok(Vec::new())
        }
    }
}

/// 异步等待 `ert` 协程任务 `task_id` 完成（经 `AsyncVTable::on_complete` 零线程阻塞桥接）。
async fn await_grpc_async_task(
    task_id: i64,
    target_struct: Option<SendStructDescPtr>,
    declared_ret_type: u32,
) -> Result<Vec<u8>, (i32, String)> {
    let avt = unsafe { edk::host::async_vtable().as_ref() }.ok_or_else(|| {
        (
            GRPC_INTERNAL,
            "宿主未提供 AsyncVTable，无法等待异步 gRPC 处理器".to_string(),
        )
    })?;

    if unsafe { (avt.is_done)(task_id) != 0 } {
        let res = unsafe {
            consume_completed_grpc_task(avt, task_id, target_struct, declared_ret_type)
        };
        unsafe { (avt.release_task)(task_id) };
        return res;
    }

    struct CbCtx {
        tx: Option<oneshot::Sender<Result<Vec<u8>, (i32, String)>>>,
        target_struct: Option<SendStructDescPtr>,
        declared_ret_type: u32,
    }

    unsafe extern "C" fn on_done(tid: i64, user: *mut c_void) {
        if user.is_null() {
            return;
        }
        let mut ctx = Box::from_raw(user as *mut CbCtx);
        let outcome = if let Some(avt2) = edk::host::async_vtable().as_ref() {
            consume_completed_grpc_task(avt2, tid, ctx.target_struct, ctx.declared_ret_type)
        } else {
            Err((GRPC_INTERNAL, "AsyncVTable 不可用".to_string()))
        };
        if let Some(tx) = ctx.tx.take() {
            let _ = tx.send(outcome);
        }
    }

    let (tx, rx) = oneshot::channel::<Result<Vec<u8>, (i32, String)>>();
    let raw = Box::into_raw(Box::new(CbCtx {
        tx: Some(tx),
        target_struct,
        declared_ret_type,
    })) as *mut c_void;
    let already_done = unsafe { (avt.on_complete)(task_id, on_done, raw) };
    if already_done != 0 {
        unsafe { on_done(task_id, raw) };
    }
    let res = rx
        .await
        .unwrap_or_else(|_| Err((GRPC_INTERNAL, "异步 gRPC 处理器通道意外关闭".to_string())));
    unsafe { (avt.release_task)(task_id) };
    res
}

async fn invoke_auto_method(
    method: Arc<GrpcAutoMethod>,
    req_bytes: Vec<u8>,
    metadata: HashMap<String, String>,
) -> Result<Vec<u8>, (i32, String)> {
    let args_guard = prepare_auto_method_args(&method, &req_bytes, &metadata)?;
    let thunk = method.invoke_thunk;
    let target_struct = method.target_struct;
    let return_type = method.return_type;
    let is_async = method.is_async;

    if !is_async {
        let res = tokio::task::spawn_blocking(move || {
            let _keep_alive = &args_guard;
            let mut out_ret = MDataInf::zeroed();
            let mut out_err = ErrorInfoData::zeroed();
            let status = unsafe {
                thunk(
                    args_guard.args.len() as i32,
                    args_guard.args.as_ptr(),
                    &mut out_ret as *mut MDataInf,
                    &mut out_err as *mut ErrorInfoData as *mut c_void,
                )
            };
            if status == 1 {
                return Err(unsafe { extract_error_info(&out_err) });
            }
            if status < 0 {
                return Err((
                    GRPC_INTERNAL,
                    format!("gRPC 处理器调用参数不匹配或内部异常 (status={status})"),
                ));
            }
            unsafe { encode_and_free_return_mdata(out_ret, target_struct, return_type) }
        })
        .await
        .map_err(|e| (GRPC_INTERNAL, format!("gRPC 处理器执行线程异常: {e}")))?;
        return res;
    }

    // 异步处理器：先同步启动协程拿 task_id，再非阻塞 await，期间保留 args_guard 存活！
    let start_res: Result<i64, (i32, String)> = {
        let mut out_ret = MDataInf::zeroed();
        let mut out_err = ErrorInfoData::zeroed();
        let status = unsafe {
            thunk(
                args_guard.args.len() as i32,
                args_guard.args.as_ptr(),
                &mut out_ret as *mut MDataInf,
                &mut out_err as *mut ErrorInfoData as *mut c_void,
            )
        };
        if status == 1 {
            Err(unsafe { extract_error_info(&out_err) })
        } else if status < 0 {
            Err((
                GRPC_INTERNAL,
                format!("异步 gRPC 处理器启动失败 (status={status})"),
            ))
        } else {
            let tid = unsafe { out_ret.value.int64_val };
            if tid <= 0 {
                Err((GRPC_INTERNAL, "异步 gRPC 处理器未返回有效任务 ID".to_string()))
            } else {
                Ok(tid)
            }
        }
    };
    let task_id = match start_res {
        Ok(tid) => tid,
        Err(e) => {
            drop(args_guard);
            return Err(e);
        }
    };
    let outcome = await_grpc_async_task(task_id, target_struct, return_type).await;
    drop(args_guard);
    outcome
}

// ============================================================================
// 4. HTTP/2 gRPC Body（精确输出 DATA + HTTP/2 TRAILERS）与 TLS 工具
// ============================================================================

struct GrpcBody {
    data: Option<Bytes>,
    trailers: Option<HeaderMap>,
}

impl Body for GrpcBody {
    type Data = Bytes;
    type Error = Infallible;

    fn poll_frame(
        mut self: Pin<&mut Self>,
        _cx: &mut Context<'_>,
    ) -> Poll<Option<Result<Frame<Self::Data>, Self::Error>>> {
        if let Some(d) = self.data.take() {
            if !d.is_empty() {
                return Poll::Ready(Some(Ok(Frame::data(d))));
            }
        }
        if let Some(t) = self.trailers.take() {
            if !t.is_empty() {
                return Poll::Ready(Some(Ok(Frame::trailers(t))));
            }
        }
        Poll::Ready(None)
    }

    fn is_end_stream(&self) -> bool {
        let no_data = self.data.as_ref().map_or(true, |d| d.is_empty());
        let no_trailers = self.trailers.as_ref().map_or(true, |t| t.is_empty());
        no_data && no_trailers
    }
}

fn build_grpc_ok_response(payload: &[u8]) -> Response<GrpcBody> {
    let frame = match encode_grpc_frame(payload, false) {
        Ok(f) => f,
        Err(e) => return build_grpc_error_response(GRPC_INTERNAL, &e),
    };
    let mut trailers = HeaderMap::new();
    trailers.insert(
        HeaderName::from_static("grpc-status"),
        HeaderValue::from_static("0"),
    );
    Response::builder()
        .status(StatusCode::OK)
        .version(Version::HTTP_2)
        .header("content-type", "application/grpc")
        .header("grpc-encoding", "identity")
        .body(GrpcBody {
            data: Some(Bytes::from(frame)),
            trailers: Some(trailers),
        })
        .unwrap()
}

fn build_grpc_error_response(code: i32, msg: &str) -> Response<GrpcBody> {
    let norm_code = if code == 0 { GRPC_UNKNOWN } else { code };
    let mut trailers = HeaderMap::new();
    if let Ok(v) = HeaderValue::from_str(&norm_code.to_string()) {
        trailers.insert(HeaderName::from_static("grpc-status"), v);
    } else {
        trailers.insert(
            HeaderName::from_static("grpc-status"),
            HeaderValue::from_static("2"),
        );
    }
    if !msg.is_empty() {
        let encoded = grpc_percent_encode(msg);
        if let Ok(v) = HeaderValue::from_str(&encoded) {
            trailers.insert(HeaderName::from_static("grpc-message"), v);
        }
    }
    Response::builder()
        .status(StatusCode::OK)
        .version(Version::HTTP_2)
        .header("content-type", "application/grpc")
        .body(GrpcBody {
            data: None,
            trailers: Some(trailers),
        })
        .unwrap()
}

fn metadata_map_to_json(map: &HashMap<String, String>) -> String {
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

fn load_h2_tls_acceptor(cert_path: &str, key_path: &str) -> Result<TlsAcceptor, String> {
    ensure_rustls_provider();
    let cert_file = File::open(cert_path).map_err(|e| format!("打开证书文件失败: {e}"))?;
    let mut cert_reader = BufReader::new(cert_file);
    let certs: Vec<_> = rustls_pemfile::certs(&mut cert_reader)
        .collect::<Result<_, _>>()
        .map_err(|e| format!("解析证书 PEM 失败: {e}"))?;
    if certs.is_empty() {
        return Err("证书 PEM 文件为空".to_string());
    }

    let key_file = File::open(key_path).map_err(|e| format!("打开私钥文件失败: {e}"))?;
    let mut key_reader = BufReader::new(key_file);
    let key = rustls_pemfile::private_key(&mut key_reader)
        .map_err(|e| format!("解析私钥 PEM 失败: {e}"))?
        .ok_or_else(|| "私钥 PEM 文件中未找到有效私钥".to_string())?;

    let mut cfg = rustls::ServerConfig::builder()
        .with_no_client_auth()
        .with_single_cert(certs, key)
        .map_err(|e| format!("构造 TLS 服务端配置失败: {e}"))?;
    cfg.alpn_protocols = vec![b"h2".to_vec()];
    Ok(TlsAcceptor::from(Arc::new(cfg)))
}

#[derive(Debug)]
struct GrpcInsecureCertVerifier;

impl rustls::client::danger::ServerCertVerifier for GrpcInsecureCertVerifier {
    fn verify_server_cert(
        &self,
        _end_entity: &rustls::pki_types::CertificateDer<'_>,
        _intermediates: &[rustls::pki_types::CertificateDer<'_>],
        _server_name: &ServerName<'_>,
        _ocsp_response: &[u8],
        _now: rustls::pki_types::UnixTime,
    ) -> Result<rustls::client::danger::ServerCertVerified, rustls::Error> {
        Ok(rustls::client::danger::ServerCertVerified::assertion())
    }

    fn verify_tls12_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn verify_tls13_signature(
        &self,
        _message: &[u8],
        _cert: &rustls::pki_types::CertificateDer<'_>,
        _dss: &rustls::DigitallySignedStruct,
    ) -> Result<rustls::client::danger::HandshakeSignatureValid, rustls::Error> {
        Ok(rustls::client::danger::HandshakeSignatureValid::assertion())
    }

    fn supported_verify_schemes(&self) -> Vec<rustls::SignatureScheme> {
        #[allow(deprecated)]
        rustls::crypto::ring::default_provider()
            .signature_verification_algorithms
            .supported_schemes()
    }
}

fn build_h2_tls_client_config(insecure: bool) -> Arc<rustls::ClientConfig> {
    ensure_rustls_provider();
    if insecure {
        static INSECURE_H2: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
        return Arc::clone(INSECURE_H2.get_or_init(|| {
            let mut cfg = rustls::ClientConfig::builder()
                .dangerous()
                .with_custom_certificate_verifier(Arc::new(GrpcInsecureCertVerifier))
                .with_no_client_auth();
            cfg.alpn_protocols = vec![b"h2".to_vec()];
            Arc::new(cfg)
        }));
    }
    static SECURE_H2: OnceLock<Arc<rustls::ClientConfig>> = OnceLock::new();
    Arc::clone(SECURE_H2.get_or_init(|| {
        let mut roots = rustls::RootCertStore::empty();
        roots.extend(webpki_roots::TLS_SERVER_ROOTS.iter().cloned());
        let mut cfg = rustls::ClientConfig::builder()
            .with_root_certificates(roots)
            .with_no_client_auth();
        cfg.alpn_protocols = vec![b"h2".to_vec()];
        Arc::new(cfg)
    }))
}

fn normalize_listen_addr(raw: &str) -> String {
    let s = raw.trim();
    if s.is_empty() {
        return "0.0.0.0:50051".to_string();
    }
    if s.starts_with(':') {
        return format!("0.0.0.0{s}");
    }
    if s.chars().all(|c| c.is_ascii_digit()) {
        return format!("0.0.0.0:{s}");
    }
    s.to_string()
}

// ============================================================================
// 5. gRPC 服务器（`GrpcServerInner`）
// ============================================================================

pub struct GrpcServerInner {
    explicit_handlers: RwLock<BTreeMap<String, GrpcHandler>>,
    running: AtomicBool,
    bound_port: AtomicU16,
    active_conns: AtomicUsize,
    drain_notify: Notify,
    stop_tx: Mutex<Option<watch::Sender<bool>>>,
    last_error: RwLock<String>,
}

impl GrpcServerInner {
    pub fn new() -> Self {
        Self {
            explicit_handlers: RwLock::new(BTreeMap::new()),
            running: AtomicBool::new(false),
            bound_port: AtomicU16::new(0),
            active_conns: AtomicUsize::new(0),
            drain_notify: Notify::new(),
            stop_tx: Mutex::new(None),
            last_error: RwLock::new(String::new()),
        }
    }

    fn set_last_error(&self, msg: &str) {
        *self.last_error.write().unwrap_or_else(|e| e.into_inner()) = msg.to_string();
    }

    pub fn last_error(&self) -> String {
        self.last_error
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .clone()
    }

    /// 显式向当前服务器实例注册处理器（优先级高于全局 `@gRPC方法` 表）。
    pub fn register_handler(&self, path: &str, handler: GrpcHandler) {
        let norm = normalize_grpc_path(path);
        self.explicit_handlers
            .write()
            .unwrap_or_else(|e| e.into_inner())
            .insert(norm, handler);
    }

    fn lookup_handler(&self, path: &str) -> Option<GrpcHandler> {
        if let Some(h) = self
            .explicit_handlers
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .get(path)
            .cloned()
        {
            return Some(h);
        }
        global_grpc_handlers()
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .get(path)
            .cloned()
    }

    pub fn method_names(&self) -> Vec<String> {
        let mut set = BTreeSet::new();
        for k in global_grpc_handlers()
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .keys()
        {
            set.insert(k.clone());
        }
        for k in self
            .explicit_handlers
            .read()
            .unwrap_or_else(|e| e.into_inner())
            .keys()
        {
            set.insert(k.clone());
        }
        set.into_iter().collect()
    }

    pub fn method_count(&self) -> usize {
        self.method_names().len()
    }

    pub fn methods_json(&self) -> String {
        serde_json::to_string(&self.method_names()).unwrap_or_else(|_| "[]".to_string())
    }

    pub fn is_running(&self) -> bool {
        self.running.load(Ordering::Acquire)
    }

    pub fn port(&self) -> u16 {
        self.bound_port.load(Ordering::Acquire)
    }

    /// 启动 HTTP/2 gRPC 服务器（支持明文 h2c 与提供证书/私钥时的 TLS ALPN `h2`）。
    pub fn start(
        self: &Arc<Self>,
        listen_addr: &str,
        cert_file: &str,
        key_file: &str,
    ) -> bool {
        if self.running.load(Ordering::Acquire) {
            return true;
        }
        self.set_last_error("");

        let cert_t = cert_file.trim();
        let key_t = key_file.trim();
        let tls = if !cert_t.is_empty() || !key_t.is_empty() {
            if cert_t.is_empty() || key_t.is_empty() {
                self.set_last_error("启用 TLS 时必须同时提供证书文件与私钥文件");
                return false;
            }
            match load_h2_tls_acceptor(cert_t, key_t) {
                Ok(a) => Some(a),
                Err(e) => {
                    self.set_last_error(&e);
                    return false;
                }
            }
        } else {
            None
        };

        let bind_addr = normalize_listen_addr(listen_addr);
        let listener = match block_on_rt(TcpListener::bind(&bind_addr)) {
            Ok(l) => l,
            Err(e) => {
                self.set_last_error(&format!("绑定 gRPC 监听地址 {bind_addr} 失败: {e}"));
                return false;
            }
        };
        let actual_port = listener.local_addr().map(|a| a.port()).unwrap_or(0);
        self.bound_port.store(actual_port, Ordering::Release);
        self.running.store(true, Ordering::Release);

        let (stop_tx, mut stop_rx) = watch::channel(false);
        *self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()) = Some(stop_tx);

        let server = Arc::clone(self);
        tokio_rt().spawn(async move {
            loop {
                tokio::select! {
                    changed = stop_rx.changed() => {
                        if changed.is_err() || *stop_rx.borrow() {
                            break;
                        }
                    }
                    accepted = listener.accept() => {
                        match accepted {
                            Ok((stream, peer)) => {
                                let _ = stream.set_nodelay(true);
                                let srv = Arc::clone(&server);
                                let tls_clone = tls.clone();
                                let conn_stop_rx = stop_rx.clone();
                                tokio::spawn(async move {
                                    srv.active_conns.fetch_add(1, Ordering::AcqRel);
                                    serve_grpc_h2_conn(Arc::clone(&srv), stream, peer, tls_clone, conn_stop_rx).await;
                                    if srv.active_conns.fetch_sub(1, Ordering::AcqRel) == 1 {
                                        srv.drain_notify.notify_waiters();
                                    }
                                });
                            }
                            Err(_) => break,
                        }
                    }
                }
            }
            server.running.store(false, Ordering::Release);
        });
        true
    }

    /// 优雅停止 gRPC 服务器（停止接收新连接并向活跃 HTTP/2 连接发送 GOAWAY）。
    pub fn stop(&self) {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        if let Some(tx) = tx {
            let _ = tx.send(true);
        }
        if self.active_conns.load(Ordering::Acquire) == 0 {
            return;
        }
        let _ = block_on_rt(async {
            let deadline = Instant::now() + Duration::from_millis(1500);
            while self.active_conns.load(Ordering::Acquire) > 0 {
                let Some(rem) = deadline.checked_duration_since(Instant::now()) else {
                    break;
                };
                let _ = timeout(rem, self.drain_notify.notified()).await;
            }
        });
    }
}

impl Drop for GrpcServerInner {
    fn drop(&mut self) {
        let tx = self.stop_tx.lock().unwrap_or_else(|e| e.into_inner()).take();
        self.running.store(false, Ordering::Release);
        if let Some(tx) = tx {
            let _ = tx.send(true);
        }
    }
}

async fn serve_grpc_h2_conn(
    server: Arc<GrpcServerInner>,
    stream: TcpStream,
    _peer: SocketAddr,
    tls: Option<TlsAcceptor>,
    mut stop_rx: watch::Receiver<bool>,
) {
    let svc = service_fn(move |req: Request<Incoming>| {
        let srv = Arc::clone(&server);
        async move { Ok::<_, Infallible>(handle_grpc_request(srv, req).await) }
    });

    if let Some(acceptor) = tls {
        let Ok(tls_stream) = acceptor.accept(stream).await else {
            return;
        };
        let io = TokioIo::new(tls_stream);
        let conn = h2_server::Builder::new(TokioExecutor::new()).serve_connection(io, svc);
        tokio::pin!(conn);
        tokio::select! {
            _ = &mut conn => {}
            _ = stop_rx.changed() => {
                conn.as_mut().graceful_shutdown();
                let _ = timeout(Duration::from_millis(1000), &mut conn).await;
            }
        }
    } else {
        let io = TokioIo::new(stream);
        let conn = h2_server::Builder::new(TokioExecutor::new()).serve_connection(io, svc);
        tokio::pin!(conn);
        tokio::select! {
            _ = &mut conn => {}
            _ = stop_rx.changed() => {
                conn.as_mut().graceful_shutdown();
                let _ = timeout(Duration::from_millis(1000), &mut conn).await;
            }
        }
    }
}

async fn collect_incoming_limited(
    mut body: Incoming,
    max_bytes: usize,
) -> Result<Vec<u8>, (i32, String)> {
    let mut out = Vec::new();
    while let Some(next) = body.frame().await {
        let frame = next.map_err(|e| (GRPC_INTERNAL, format!("读取 gRPC 请求流失败: {e}")))?;
        if let Ok(data) = frame.into_data() {
            if out.len().saturating_add(data.len()) > max_bytes {
                return Err((
                    GRPC_RESOURCE_EXHAUSTED,
                    format!("gRPC 请求体超过最大限制 ({max_bytes} 字节)"),
                ));
            }
            out.extend_from_slice(&data);
        }
    }
    Ok(out)
}

async fn handle_grpc_request(
    server: Arc<GrpcServerInner>,
    req: Request<Incoming>,
) -> Response<GrpcBody> {
    if req.method() != Method::POST {
        return build_grpc_error_response(
            GRPC_UNIMPLEMENTED,
            &format!("gRPC 仅支持 POST 方法，收到: {}", req.method()),
        );
    }

    let content_type = req
        .headers()
        .get("content-type")
        .and_then(|v| v.to_str().ok())
        .unwrap_or("")
        .to_ascii_lowercase();
    if !content_type.starts_with("application/grpc") {
        return build_grpc_error_response(
            GRPC_INVALID_ARGUMENT,
            &format!("无效的 gRPC Content-Type: {content_type}"),
        );
    }

    let path = req.uri().path().to_string();
    let Some(handler) = server.lookup_handler(&path) else {
        return build_grpc_error_response(
            GRPC_UNIMPLEMENTED,
            &format!("未注册的 gRPC 方法: {path}"),
        );
    };

    let grpc_encoding = req
        .headers()
        .get("grpc-encoding")
        .and_then(|v| v.to_str().ok())
        .unwrap_or("identity")
        .to_string();

    let mut metadata = HashMap::new();
    for (k, v) in req.headers() {
        let key = k.as_str().to_ascii_lowercase();
        if matches!(
            key.as_str(),
            "content-type"
                | "te"
                | "user-agent"
                | "content-length"
                | "grpc-encoding"
                | "grpc-accept-encoding"
        ) {
            continue;
        }
        if let Ok(s) = v.to_str() {
            metadata.insert(key, s.to_string());
        }
    }

    let raw_body = match collect_incoming_limited(req.into_body(), MAX_GRPC_MESSAGE_BYTES + 5).await
    {
        Ok(b) => b,
        Err((code, msg)) => return build_grpc_error_response(code, &msg),
    };

    let payload = match decode_grpc_frame_with_encoding(&raw_body, &grpc_encoding) {
        Ok(p) => p,
        Err((code, msg)) => return build_grpc_error_response(code, &msg),
    };

    let result = match handler {
        GrpcHandler::Auto(auto_m) => invoke_auto_method(auto_m, payload, metadata).await,
        GrpcHandler::Custom(f) => tokio::task::spawn_blocking(move || f(&payload, &metadata))
            .await
            .unwrap_or_else(|e| Err((GRPC_INTERNAL, format!("自定义 gRPC 处理器异常: {e}")))),
    };

    match result {
        Ok(resp_bytes) => build_grpc_ok_response(&resp_bytes),
        Err((code, msg)) => build_grpc_error_response(code, &msg),
    }
}

// ============================================================================
// 6. gRPC 客户端（`GrpcClientInner`）
// ============================================================================

#[derive(Clone, Debug)]
struct GrpcEndpoint {
    is_tls: bool,
    host: String,
    port: u16,
    authority: String,
    scheme: String,
}

fn parse_grpc_endpoint(raw: &str) -> Result<GrpcEndpoint, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("gRPC 服务器地址不能为空".to_string());
    }
    let with_scheme = if trimmed.contains("://") {
        trimmed.to_string()
    } else {
        format!("http://{trimmed}")
    };
    let uri: Uri = with_scheme
        .parse()
        .map_err(|e| format!("无效的 gRPC 目标 URL「{trimmed}」: {e}"))?;
    let scheme = uri
        .scheme_str()
        .unwrap_or("http")
        .to_ascii_lowercase();
    let is_tls = match scheme.as_str() {
        "https" => true,
        "http" => false,
        other => return Err(format!("不支持的 gRPC 协议前缀: {other}（仅支持 http / https）")),
    };
    let host = uri
        .host()
        .ok_or_else(|| format!("gRPC 目标 URL 缺少主机名: {trimmed}"))?
        .to_string();
    let port = uri.port_u16().unwrap_or(if is_tls { 443 } else { 80 });
    let clean_host = host.trim_matches(&['[', ']'][..]).to_string();
    let authority = if host.starts_with('[') || !clean_host.contains(':') {
        format!("{host}:{port}")
    } else {
        format!("[{clean_host}]:{port}")
    };
    Ok(GrpcEndpoint {
        is_tls,
        host: clean_host,
        port,
        authority,
        scheme,
    })
}

struct H2ClientConn {
    endpoint: GrpcEndpoint,
    sender: h2_client::SendRequest<Full<Bytes>>,
}

struct GrpcClientMeta {
    endpoint: Option<GrpcEndpoint>,
    default_headers: HashMap<String, String>,
    last_status: i32,
    last_message: String,
    last_response_metadata_json: String,
    last_error: String,
}

impl Default for GrpcClientMeta {
    fn default() -> Self {
        Self {
            endpoint: None,
            default_headers: HashMap::new(),
            last_status: 0,
            last_message: String::new(),
            last_response_metadata_json: "{}".to_string(),
            last_error: String::new(),
        }
    }
}

pub struct GrpcClientInner {
    conn: AsyncMutex<Option<H2ClientConn>>,
    meta: Mutex<GrpcClientMeta>,
    timeout_ms: AtomicI32,
    insecure_tls: AtomicBool,
}

impl GrpcClientInner {
    pub fn new() -> Self {
        ensure_rustls_provider();
        Self {
            conn: AsyncMutex::new(None),
            meta: Mutex::new(GrpcClientMeta::default()),
            timeout_ms: AtomicI32::new(15_000),
            insecure_tls: AtomicBool::new(false),
        }
    }

    pub fn set_timeout(&self, ms: i32) {
        self.timeout_ms
            .store(ms.clamp(100, 600_000), Ordering::Release);
    }

    pub fn set_insecure_tls(&self, insecure: bool) {
        let prev = self.insecure_tls.swap(insecure, Ordering::AcqRel);
        if prev != insecure {
            // 下次调用按新的 TLS 验证策略重建连接
            let _ = block_on_rt(async {
                *self.conn.lock().await = None;
            });
        }
    }

    pub fn set_header(&self, key: &str, val: &str) {
        let k = key.trim().to_ascii_lowercase();
        if k.is_empty() || k.starts_with(':') {
            return;
        }
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .default_headers
            .insert(k, val.to_string());
    }

    pub fn clear_headers(&self) {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .default_headers
            .clear();
    }

    pub fn last_status(&self) -> i32 {
        self.meta.lock().unwrap_or_else(|e| e.into_inner()).last_status
    }

    pub fn last_message(&self) -> String {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_message
            .clone()
    }

    pub fn response_metadata_json(&self) -> String {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_response_metadata_json
            .clone()
    }

    pub fn last_error(&self) -> String {
        self.meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .last_error
            .clone()
    }

    fn record_result(
        &self,
        status: i32,
        message: String,
        meta_json: String,
        error: String,
    ) {
        let mut g = self.meta.lock().unwrap_or_else(|e| e.into_inner());
        g.last_status = status;
        g.last_message = message;
        g.last_response_metadata_json = meta_json;
        g.last_error = error;
    }

    pub fn close(&self) {
        let _ = block_on_rt(async {
            *self.conn.lock().await = None;
        });
    }

    async fn handshake_endpoint(
        ep: &GrpcEndpoint,
        insecure_tls: bool,
        dur: Duration,
    ) -> Result<h2_client::SendRequest<Full<Bytes>>, (i32, String)> {
        let addr = format!("{}:{}", ep.host, ep.port);
        let tcp = timeout(dur, TcpStream::connect(&addr))
            .await
            .map_err(|_| (GRPC_DEADLINE_EXCEEDED, format!("连接 gRPC 服务超时: {addr}")))?
            .map_err(|e| (GRPC_UNAVAILABLE, format!("连接 gRPC 服务 {addr} 失败: {e}")))?;
        let _ = tcp.set_nodelay(true);

        if ep.is_tls {
            let sni = ServerName::try_from(ep.host.clone()).map_err(|_| {
                (
                    GRPC_INVALID_ARGUMENT,
                    format!("无效的 TLS 服务器主机名: {}", ep.host),
                )
            })?;
            let connector = TlsConnector::from(build_h2_tls_client_config(insecure_tls));
            let tls_stream = timeout(dur, connector.connect(sni, tcp))
                .await
                .map_err(|_| (GRPC_DEADLINE_EXCEEDED, "gRPC TLS 握手超时".to_string()))?
                .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC TLS 握手失败: {e}")))?;
            let io = TokioIo::new(tls_stream);
            let (sender, conn) = timeout(
                dur,
                h2_client::Builder::new(TokioExecutor::new()).handshake(io),
            )
            .await
            .map_err(|_| (GRPC_DEADLINE_EXCEEDED, "gRPC HTTP/2 握手超时".to_string()))?
            .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC HTTP/2 握手失败: {e}")))?;
            tokio::spawn(async move {
                let _ = conn.await;
            });
            Ok(sender)
        } else {
            let io = TokioIo::new(tcp);
            let (sender, conn) = timeout(
                dur,
                h2_client::Builder::new(TokioExecutor::new()).handshake(io),
            )
            .await
            .map_err(|_| (GRPC_DEADLINE_EXCEEDED, "gRPC h2c 握手超时".to_string()))?
            .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC h2c 握手失败: {e}")))?;
            tokio::spawn(async move {
                let _ = conn.await;
            });
            Ok(sender)
        }
    }

    pub fn connect_sync(&self, url: &str, timeout_override_ms: Option<i32>) -> bool {
        if let Some(ms) = timeout_override_ms {
            if ms > 0 {
                self.set_timeout(ms);
            }
        }
        let ep = match parse_grpc_endpoint(url) {
            Ok(e) => e,
            Err(e) => {
                self.record_result(GRPC_INVALID_ARGUMENT, e.clone(), "{}".to_string(), e);
                return false;
            }
        };
        let dur = Duration::from_millis(self.timeout_ms.load(Ordering::Acquire) as u64);
        let insecure = self.insecure_tls.load(Ordering::Acquire);
        match block_on_rt(Self::handshake_endpoint(&ep, insecure, dur)) {
            Ok(sender) => {
                {
                    let mut m = self.meta.lock().unwrap_or_else(|e| e.into_inner());
                    m.endpoint = Some(ep.clone());
                    m.last_status = GRPC_OK;
                    m.last_message.clear();
                    m.last_error.clear();
                }
                let _ = block_on_rt(async {
                    *self.conn.lock().await = Some(H2ClientConn {
                        endpoint: ep,
                        sender,
                    });
                });
                true
            }
            Err((code, msg)) => {
                self.record_result(code, msg.clone(), "{}".to_string(), msg);
                false
            }
        }
    }

    async fn get_or_connect_sender(
        &self,
        dur: Duration,
    ) -> Result<(GrpcEndpoint, h2_client::SendRequest<Full<Bytes>>), (i32, String)> {
        let mut guard = self.conn.lock().await;
        if let Some(existing) = guard.as_ref() {
            if !existing.sender.is_closed() {
                return Ok((existing.endpoint.clone(), existing.sender.clone()));
            }
        }
        let ep = self
            .meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .endpoint
            .clone()
            .ok_or_else(|| (GRPC_FAILED_PRECONDITION, "gRPC客户端尚未连接，请先调用 连接()".to_string()))?;
        let insecure = self.insecure_tls.load(Ordering::Acquire);
        let sender = Self::handshake_endpoint(&ep, insecure, dur).await?;
        let cloned = sender.clone();
        *guard = Some(H2ClientConn {
            endpoint: ep.clone(),
            sender,
        });
        Ok((ep, cloned))
    }

    pub async fn call_bytes_impl(
        &self,
        path: &str,
        req_bytes: &[u8],
        metadata_json: &str,
    ) -> Result<Vec<u8>, (i32, String)> {
        let norm_path = normalize_grpc_path(path);
        let frame = encode_grpc_frame(req_bytes, false).map_err(|e| {
            self.record_result(GRPC_INVALID_ARGUMENT, e.clone(), "{}".to_string(), e.clone());
            (GRPC_INVALID_ARGUMENT, e)
        })?;

        let dur = Duration::from_millis(self.timeout_ms.load(Ordering::Acquire) as u64);
        let (ep, mut sender) = match self.get_or_connect_sender(dur).await {
            Ok(v) => v,
            Err((code, msg)) => {
                self.record_result(code, msg.clone(), "{}".to_string(), msg.clone());
                return Err((code, msg));
            }
        };

        let uri_str = format!("{}://{}{}", ep.scheme, ep.authority, norm_path);
        let uri: Uri = uri_str.parse().map_err(|e| {
            let msg = format!("构造 gRPC 请求 URI 失败「{uri_str}」: {e}");
            self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg.clone());
            (GRPC_INVALID_ARGUMENT, msg)
        })?;

        let mut req_builder = Request::builder()
            .method(Method::POST)
            .uri(uri)
            .version(Version::HTTP_2)
            .header("content-type", "application/grpc")
            .header("te", "trailers")
            .header("grpc-accept-encoding", "identity, gzip")
            .header("user-agent", "openeasy-grpc/3.1")
            .header("grpc-timeout", format!("{}m", dur.as_millis().max(1)));

        let default_hdrs = self
            .meta
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .default_headers
            .clone();
        for (k, v) in &default_hdrs {
            if let (Ok(hn), Ok(hv)) = (
                HeaderName::from_bytes(k.as_bytes()),
                HeaderValue::from_str(v),
            ) {
                req_builder = req_builder.header(hn, hv);
            }
        }

        let meta_t = metadata_json.trim();
        if !meta_t.is_empty() {
            let parsed: serde_json::Value = serde_json::from_str(meta_t).map_err(|e| {
                let msg = format!("解析调用元数据 JSON 失败: {e}");
                self.record_result(
                    GRPC_INVALID_ARGUMENT,
                    msg.clone(),
                    "{}".to_string(),
                    msg.clone(),
                );
                (GRPC_INVALID_ARGUMENT, msg)
            })?;
            if let Some(obj) = parsed.as_object() {
                for (k, v) in obj {
                    let key_low = k.trim().to_ascii_lowercase();
                    if key_low.is_empty() || key_low.starts_with(':') {
                        continue;
                    }
                    let val_s = match v {
                        serde_json::Value::String(s) => s.clone(),
                        other => other.to_string(),
                    };
                    if let (Ok(hn), Ok(hv)) = (
                        HeaderName::from_bytes(key_low.as_bytes()),
                        HeaderValue::from_str(&val_s),
                    ) {
                        req_builder = req_builder.header(hn, hv);
                    }
                }
            }
        }

        let request = req_builder
            .body(Full::new(Bytes::from(frame)))
            .map_err(|e| {
                let msg = format!("构造 gRPC HTTP/2 请求失败: {e}");
                self.record_result(GRPC_INTERNAL, msg.clone(), "{}".to_string(), msg.clone());
                (GRPC_INTERNAL, msg)
            })?;

        let response = timeout(dur, async {
            sender
                .ready()
                .await
                .map_err(|e| (GRPC_UNAVAILABLE, format!("gRPC 连接未就绪: {e}")))?;
            sender
                .send_request(request)
                .await
                .map_err(|e| (GRPC_UNAVAILABLE, format!("发送 gRPC HTTP/2 请求失败: {e}")))
        })
        .await
        .map_err(|_| {
            let msg = format!("gRPC 调用超时 ({} ms)", dur.as_millis());
            self.record_result(
                GRPC_DEADLINE_EXCEEDED,
                msg.clone(),
                "{}".to_string(),
                msg.clone(),
            );
            (GRPC_DEADLINE_EXCEEDED, msg)
        })?
        .map_err(|(code, msg)| {
            self.record_result(code, msg.clone(), "{}".to_string(), msg.clone());
            (code, msg)
        })?;

        let http_status = response.status();
        let initial_headers = response.headers().clone();
        let resp_encoding = initial_headers
            .get("grpc-encoding")
            .and_then(|v| v.to_str().ok())
            .unwrap_or("identity")
            .to_string();

        let collected = timeout(dur, response.into_body().collect())
            .await
            .map_err(|_| {
                let msg = format!("gRPC 读取响应超时 ({} ms)", dur.as_millis());
                self.record_result(
                    GRPC_DEADLINE_EXCEEDED,
                    msg.clone(),
                    "{}".to_string(),
                    msg.clone(),
                );
                (GRPC_DEADLINE_EXCEEDED, msg)
            })?
            .map_err(|e| {
                let msg = format!("gRPC 读取响应流失败: {e}");
                self.record_result(GRPC_INTERNAL, msg.clone(), "{}".to_string(), msg.clone());
                (GRPC_INTERNAL, msg)
            })?;

        let trailers = collected.trailers().cloned().unwrap_or_default();
        let body_bytes = collected.to_bytes();

        // 合并初始响应头与 HTTP/2 Trailers 作为响应元数据
        let mut resp_meta = HashMap::new();
        for (k, v) in &initial_headers {
            if let Ok(s) = v.to_str() {
                resp_meta.insert(k.as_str().to_ascii_lowercase(), s.to_string());
            }
        }
        for (k, v) in &trailers {
            if let Ok(s) = v.to_str() {
                resp_meta.insert(k.as_str().to_ascii_lowercase(), s.to_string());
            }
        }
        let resp_meta_json = metadata_map_to_json(&resp_meta);

        let grpc_status_raw = trailers
            .get("grpc-status")
            .or_else(|| initial_headers.get("grpc-status"))
            .and_then(|v| v.to_str().ok());
        let grpc_message_raw = trailers
            .get("grpc-message")
            .or_else(|| initial_headers.get("grpc-message"))
            .and_then(|v| v.to_str().ok())
            .unwrap_or("");
        let grpc_message = grpc_percent_decode(grpc_message_raw);

        let grpc_status = if let Some(s) = grpc_status_raw {
            s.trim().parse::<i32>().unwrap_or(GRPC_UNKNOWN)
        } else if http_status != StatusCode::OK {
            match http_status.as_u16() {
                400 => GRPC_INTERNAL,
                401 => GRPC_UNAUTHENTICATED,
                403 => GRPC_PERMISSION_DENIED,
                404 => GRPC_UNIMPLEMENTED,
                429 | 502 | 503 | 504 => GRPC_UNAVAILABLE,
                _ => GRPC_UNKNOWN,
            }
        } else {
            GRPC_UNKNOWN
        };

        if grpc_status != GRPC_OK {
            let err_text = if grpc_message.is_empty() {
                format!("gRPC 调用失败 (grpc-status={grpc_status}, http={http_status})")
            } else {
                grpc_message.clone()
            };
            self.record_result(grpc_status, grpc_message, resp_meta_json, err_text.clone());
            return Err((grpc_status, err_text));
        }

        let decoded = if body_bytes.is_empty() {
            Vec::new()
        } else {
            match decode_grpc_frame_with_encoding(&body_bytes, &resp_encoding) {
                Ok(p) => p,
                Err((code, msg)) => {
                    self.record_result(code, msg.clone(), resp_meta_json, msg.clone());
                    return Err((code, msg));
                }
            }
        };

        self.record_result(GRPC_OK, grpc_message, resp_meta_json, String::new());
        Ok(decoded)
    }

    pub fn call_bytes_sync(
        &self,
        path: &str,
        req_bytes: &[u8],
        metadata_json: &str,
    ) -> Result<Vec<u8>, (i32, String)> {
        block_on_rt(self.call_bytes_impl(path, req_bytes, metadata_json))
    }

    pub fn call_bytes_async(
        self: &Arc<Self>,
        path: String,
        req_bytes: Vec<u8>,
        metadata_json: String,
    ) -> i64 {
        let Some(avt) = (unsafe { edk::host::async_vtable().as_ref() }) else {
            self.record_result(
                GRPC_INTERNAL,
                "宿主未提供 AsyncVTable".to_string(),
                "{}".to_string(),
                "宿主未提供 AsyncVTable".to_string(),
            );
            return 0;
        };
        let tid = unsafe { (avt.create_task)() };
        if tid <= 0 {
            return 0;
        }
        let me = Arc::clone(self);
        tokio_rt().spawn(async move {
            match me.call_bytes_impl(&path, &req_bytes, &metadata_json).await {
                Ok(bytes) => unsafe {
                    (avt.complete_bin)(tid, bytes.as_ptr(), bytes.len());
                },
                Err((code, msg)) => unsafe {
                    complete_async_error(avt, tid, code, &msg, "gRPC客户端.异步调用字节集");
                },
            }
        });
        tid
    }

    pub unsafe fn call_struct_sync(
        &self,
        path: &str,
        req_arg: &MDataInf,
        resp_arg: &MDataInf,
        metadata_json: &str,
    ) -> bool {
        let Some(req_sarg) = StructArgRef::from_arg(req_arg) else {
            let msg = "请求结构参数无效（未收到有效的 ReflectStructArg）".to_string();
            self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg);
            return false;
        };
        let req_bytes = match encode_pb_struct_arg(req_sarg) {
            Ok(b) => b,
            Err(e) => {
                let msg = format!("请求结构 Protobuf 编码失败: {e}");
                self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg);
                return false;
            }
        };
        let resp_bytes = match self.call_bytes_sync(path, &req_bytes, metadata_json) {
            Ok(b) => b,
            Err(_) => return false,
        };
        let Some(resp_sarg) = StructArgRef::from_arg(resp_arg) else {
            let msg = "响应结构参数无效（未收到有效的 ReflectStructArg）".to_string();
            self.record_result(GRPC_INVALID_ARGUMENT, msg.clone(), "{}".to_string(), msg);
            return false;
        };
        if let Err(e) = decode_pb_struct_arg(&resp_bytes, resp_sarg) {
            let msg = format!("响应结构 Protobuf 解码失败: {e}");
            let meta_json = self.response_metadata_json();
            self.record_result(GRPC_INTERNAL, msg.clone(), meta_json, msg);
            return false;
        }
        true
    }
}
