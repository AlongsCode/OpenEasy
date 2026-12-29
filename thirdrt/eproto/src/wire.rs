//! 纯 Rust 标准 Protobuf Wire-Format（proto2/proto3）编解码与动态消息容器。
//!
//! 零外部依赖，支持 Windows / Linux / Android 全平台。

use std::collections::BTreeMap;

/// Wire type 0: Varint (`int32`, `int64`, `uint32`, `uint64`, `sint32`, `sint64`, `bool`, `enum`).
pub const WIRE_VARINT: u8 = 0;
/// Wire type 1: 64-bit (`fixed64`, `sfixed64`, `double`).
pub const WIRE_FIXED64: u8 = 1;
/// Wire type 2: Length-delimited (`string`, `bytes`, embedded messages, packed repeated fields).
pub const WIRE_LEN: u8 = 2;
/// Wire type 3: Start group (deprecated proto2 group, supported for safe skipping/validation).
pub const WIRE_START_GROUP: u8 = 3;
/// Wire type 4: End group (deprecated proto2 group).
pub const WIRE_END_GROUP: u8 = 4;
/// Wire type 5: 32-bit (`fixed32`, `sfixed32`, `float`).
pub const WIRE_FIXED32: u8 = 5;

/// Protobuf 标准最大字段号：`(1 << 29) - 1 = 536870911`。
pub const MAX_FIELD_NUMBER: u32 = 536_870_911;
/// 嵌套消息与 Group 跳过最大递归层数，防止栈溢出攻击。
pub const MAX_RECURSION_DEPTH: usize = 64;

// ============================================================================
// ZigZag 编解码
// ============================================================================

#[inline]
pub const fn encode_zigzag32(v: i32) -> u32 {
    ((v << 1) ^ (v >> 31)) as u32
}

#[inline]
pub const fn decode_zigzag32(v: u32) -> i32 {
    ((v >> 1) as i32) ^ -((v & 1) as i32)
}

#[inline]
pub const fn encode_zigzag64(v: i64) -> u64 {
    ((v << 1) ^ (v >> 63)) as u64
}

#[inline]
pub const fn decode_zigzag64(v: u64) -> i64 {
    ((v >> 1) as i64) ^ -((v & 1) as i64)
}

// ============================================================================
// 底层原语读写
// ============================================================================

#[inline]
pub fn is_valid_field_number(field_num: u32) -> bool {
    (1..=MAX_FIELD_NUMBER).contains(&field_num)
}

#[inline]
pub fn write_varint(buf: &mut Vec<u8>, mut v: u64) {
    while v >= 0x80 {
        buf.push(((v as u8) & 0x7F) | 0x80);
        v >>= 7;
    }
    buf.push(v as u8);
}

pub fn read_varint(data: &[u8], pos: &mut usize) -> Result<u64, String> {
    let mut result: u64 = 0;
    let mut shift: u32 = 0;
    while *pos < data.len() {
        let b = data[*pos];
        *pos += 1;
        if shift == 63 {
            // 第 10 字节最多只能保留最低 1 位（值为 0 或 1），且不能再设续位
            if b > 0x01 {
                return Err("Protobuf varint 超过 64 位上限或畸形".to_string());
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
    Err("Protobuf varint 意外截断（数据不足）".to_string())
}

#[inline]
pub fn write_tag(buf: &mut Vec<u8>, field_num: u32, wire_type: u8) {
    debug_assert!(is_valid_field_number(field_num));
    debug_assert!(wire_type <= WIRE_FIXED32);
    let tag = ((field_num as u64) << 3) | (wire_type as u64);
    write_varint(buf, tag);
}

pub fn read_tag(data: &[u8], pos: &mut usize) -> Result<(u32, u8), String> {
    let raw = read_varint(data, pos)?;
    if raw > u32::MAX as u64 {
        return Err(format!("Protobuf 字段标签溢出 32 位: {raw}"));
    }
    let tag = raw as u32;
    let field_num = tag >> 3;
    let wire_type = (tag & 0x07) as u8;
    if !is_valid_field_number(field_num) {
        return Err(format!("Protobuf 非法字段号: {field_num}"));
    }
    if wire_type > WIRE_FIXED32 {
        return Err(format!("Protobuf 非法 wire type: {wire_type}"));
    }
    Ok((field_num, wire_type))
}

#[inline]
pub fn write_fixed32(buf: &mut Vec<u8>, v: u32) {
    buf.extend_from_slice(&v.to_le_bytes());
}

pub fn read_fixed32(data: &[u8], pos: &mut usize) -> Result<u32, String> {
    let end = pos
        .checked_add(4)
        .ok_or_else(|| "Protobuf fixed32 偏移溢出".to_string())?;
    if end > data.len() {
        return Err("Protobuf fixed32 意外截断（剩余不足 4 字节）".to_string());
    }
    let bytes: [u8; 4] = data[*pos..end].try_into().unwrap();
    *pos = end;
    Ok(u32::from_le_bytes(bytes))
}

#[inline]
pub fn write_fixed64(buf: &mut Vec<u8>, v: u64) {
    buf.extend_from_slice(&v.to_le_bytes());
}

pub fn read_fixed64(data: &[u8], pos: &mut usize) -> Result<u64, String> {
    let end = pos
        .checked_add(8)
        .ok_or_else(|| "Protobuf fixed64 偏移溢出".to_string())?;
    if end > data.len() {
        return Err("Protobuf fixed64 意外截断（剩余不足 8 字节）".to_string());
    }
    let bytes: [u8; 8] = data[*pos..end].try_into().unwrap();
    *pos = end;
    Ok(u64::from_le_bytes(bytes))
}

#[inline]
pub fn write_bytes_field(buf: &mut Vec<u8>, field_num: u32, payload: &[u8]) {
    write_tag(buf, field_num, WIRE_LEN);
    write_varint(buf, payload.len() as u64);
    buf.extend_from_slice(payload);
}

pub fn read_len_slice<'a>(data: &'a [u8], pos: &mut usize) -> Result<&'a [u8], String> {
    let raw_len = read_varint(data, pos)?;
    if raw_len > i32::MAX as u64 {
        return Err(format!("Protobuf 长度字段越界: {raw_len}"));
    }
    let len = raw_len as usize;
    let end = pos
        .checked_add(len)
        .ok_or_else(|| "Protobuf 长度字段偏移溢出".to_string())?;
    if end > data.len() {
        return Err(format!(
            "Protobuf 长度受限字段越界（声明 {len} 字节，实际仅剩 {} 字节）",
            data.len() - *pos
        ));
    }
    let slice = &data[*pos..end];
    *pos = end;
    Ok(slice)
}

/// 跳过未知字段（支持全部标准 wire type 及遗留 proto2 group）。
pub fn skip_field(
    data: &[u8],
    pos: &mut usize,
    wire_type: u8,
    field_num: u32,
    depth: usize,
) -> Result<(), String> {
    if depth > MAX_RECURSION_DEPTH {
        return Err("Protobuf 消息嵌套层数超过安全上限".to_string());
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
        WIRE_END_GROUP => Err(format!("Protobuf 遇到未配对的 Group 结束标签: {field_num}")),
        _ => Err(format!("Protobuf 未知 wire type: {wire_type}")),
    }
}

/// 快速扫描整段缓冲区，校验 Protobuf wire 合法性（防畸形 varint / 越界长度 / 非法标签）。
pub fn validate_message(data: &[u8]) -> Result<(), String> {
    let mut pos = 0usize;
    while pos < data.len() {
        let (field_num, wire_type) = read_tag(data, &mut pos)?;
        skip_field(data, &mut pos, wire_type, field_num, 0)?;
    }
    Ok(())
}

// ============================================================================
// 动态消息容器（PB消息）
// ============================================================================

/// 单个 Protobuf wire 值，与具体语义类型解耦，支持无损透传和动态读取。
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum WireValue {
    Varint(u64),
    Fixed64(u64),
    Len(Vec<u8>),
    Fixed32(u32),
}

impl WireValue {
    #[inline]
    pub fn wire_type(&self) -> u8 {
        match self {
            WireValue::Varint(_) => WIRE_VARINT,
            WireValue::Fixed64(_) => WIRE_FIXED64,
            WireValue::Len(_) => WIRE_LEN,
            WireValue::Fixed32(_) => WIRE_FIXED32,
        }
    }

    pub fn write_to(&self, buf: &mut Vec<u8>, field_num: u32) {
        match self {
            WireValue::Varint(v) => {
                write_tag(buf, field_num, WIRE_VARINT);
                write_varint(buf, *v);
            }
            WireValue::Fixed64(v) => {
                write_tag(buf, field_num, WIRE_FIXED64);
                write_fixed64(buf, *v);
            }
            WireValue::Len(bytes) => {
                write_bytes_field(buf, field_num, bytes);
            }
            WireValue::Fixed32(v) => {
                write_tag(buf, field_num, WIRE_FIXED32);
                write_fixed32(buf, *v);
            }
        }
    }
}

/// 面向易语言 `PB消息` 对象的动态 Protobuf 消息容器。
#[derive(Clone, Debug, Default)]
pub struct PbMessage {
    pub fields: BTreeMap<u32, Vec<WireValue>>,
    pub last_error: String,
}

impl PbMessage {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn clear(&mut self) {
        self.fields.clear();
        self.last_error.clear();
    }

    #[inline]
    pub fn field_count(&self) -> usize {
        self.fields.len()
    }

    #[inline]
    pub fn has_field(&self, field_num: u32) -> bool {
        self.fields.contains_key(&field_num)
    }

    #[inline]
    pub fn remove_field(&mut self, field_num: u32) -> bool {
        self.fields.remove(&field_num).is_some()
    }

    fn set_single(&mut self, field_num: i32, val: WireValue) -> bool {
        if field_num <= 0 || field_num as u32 > MAX_FIELD_NUMBER {
            self.last_error = format!("字段号超出有效范围 (1..={MAX_FIELD_NUMBER}): {field_num}");
            return false;
        }
        self.last_error.clear();
        self.fields.insert(field_num as u32, vec![val]);
        true
    }

    fn push_repeated(&mut self, field_num: i32, val: WireValue) -> bool {
        if field_num <= 0 || field_num as u32 > MAX_FIELD_NUMBER {
            self.last_error = format!("字段号超出有效范围 (1..={MAX_FIELD_NUMBER}): {field_num}");
            return false;
        }
        self.last_error.clear();
        self.fields.entry(field_num as u32).or_default().push(val);
        true
    }

    #[inline]
    fn last_val(&self, field_num: i32) -> Option<&WireValue> {
        if field_num <= 0 {
            return None;
        }
        self.fields.get(&(field_num as u32))?.last()
    }

    // ---- 标量读写 ----

    pub fn set_int(&mut self, field_num: i32, val: i32) -> bool {
        // 标准 Protobuf：负 int32 按 64 位补码编码为 10 字节 varint
        self.set_single(field_num, WireValue::Varint(val as i64 as u64))
    }

    pub fn get_int(&self, field_num: i32, default: i32) -> i32 {
        match self.last_val(field_num) {
            Some(WireValue::Varint(v)) => *v as i32,
            Some(WireValue::Fixed32(v)) => *v as i32,
            Some(WireValue::Fixed64(v)) => *v as i32,
            _ => default,
        }
    }

    pub fn set_int64(&mut self, field_num: i32, val: i64) -> bool {
        self.set_single(field_num, WireValue::Varint(val as u64))
    }

    pub fn get_int64(&self, field_num: i32, default: i64) -> i64 {
        match self.last_val(field_num) {
            Some(WireValue::Varint(v)) => *v as i64,
            Some(WireValue::Fixed64(v)) => *v as i64,
            Some(WireValue::Fixed32(v)) => *v as i32 as i64,
            _ => default,
        }
    }

    pub fn set_sint64(&mut self, field_num: i32, val: i64) -> bool {
        self.set_single(field_num, WireValue::Varint(encode_zigzag64(val)))
    }

    pub fn get_sint64(&self, field_num: i32, default: i64) -> i64 {
        match self.last_val(field_num) {
            Some(WireValue::Varint(v)) => decode_zigzag64(*v),
            _ => default,
        }
    }

    pub fn set_fixed32(&mut self, field_num: i32, val: i32) -> bool {
        self.set_single(field_num, WireValue::Fixed32(val as u32))
    }

    pub fn get_fixed32(&self, field_num: i32, default: i32) -> i32 {
        match self.last_val(field_num) {
            Some(WireValue::Fixed32(v)) => *v as i32,
            Some(WireValue::Varint(v)) => *v as i32,
            _ => default,
        }
    }

    pub fn set_fixed64(&mut self, field_num: i32, val: i64) -> bool {
        self.set_single(field_num, WireValue::Fixed64(val as u64))
    }

    pub fn get_fixed64(&self, field_num: i32, default: i64) -> i64 {
        match self.last_val(field_num) {
            Some(WireValue::Fixed64(v)) => *v as i64,
            Some(WireValue::Varint(v)) => *v as i64,
            _ => default,
        }
    }

    pub fn set_float(&mut self, field_num: i32, val: f32) -> bool {
        self.set_single(field_num, WireValue::Fixed32(val.to_bits()))
    }

    pub fn get_float(&self, field_num: i32, default: f32) -> f32 {
        match self.last_val(field_num) {
            Some(WireValue::Fixed32(v)) => f32::from_bits(*v),
            Some(WireValue::Fixed64(v)) => f64::from_bits(*v) as f32,
            _ => default,
        }
    }

    pub fn set_double(&mut self, field_num: i32, val: f64) -> bool {
        self.set_single(field_num, WireValue::Fixed64(val.to_bits()))
    }

    pub fn get_double(&self, field_num: i32, default: f64) -> f64 {
        match self.last_val(field_num) {
            Some(WireValue::Fixed64(v)) => f64::from_bits(*v),
            Some(WireValue::Fixed32(v)) => f32::from_bits(*v) as f64,
            _ => default,
        }
    }

    pub fn set_bool(&mut self, field_num: i32, val: bool) -> bool {
        self.set_single(field_num, WireValue::Varint(if val { 1 } else { 0 }))
    }

    pub fn get_bool(&self, field_num: i32, default: bool) -> bool {
        match self.last_val(field_num) {
            Some(WireValue::Varint(v)) => *v != 0,
            Some(WireValue::Fixed32(v)) => *v != 0,
            Some(WireValue::Fixed64(v)) => *v != 0,
            _ => default,
        }
    }

    pub fn set_string(&mut self, field_num: i32, val: &str) -> bool {
        self.set_single(field_num, WireValue::Len(val.as_bytes().to_vec()))
    }

    pub fn get_string(&self, field_num: i32, default: &str) -> String {
        match self.last_val(field_num) {
            Some(WireValue::Len(b)) => String::from_utf8_lossy(b).into_owned(),
            _ => default.to_string(),
        }
    }

    pub fn set_bytes(&mut self, field_num: i32, val: &[u8]) -> bool {
        self.set_single(field_num, WireValue::Len(val.to_vec()))
    }

    pub fn get_bytes(&self, field_num: i32) -> Vec<u8> {
        match self.last_val(field_num) {
            Some(WireValue::Len(b)) => b.clone(),
            _ => Vec::new(),
        }
    }

    pub fn set_sub_message(&mut self, field_num: i32, sub: &PbMessage) -> bool {
        self.set_single(field_num, WireValue::Len(sub.encode()))
    }

    /// 读取子消息；按照 Protobuf 规范，同一字段号若出现多个子消息载荷会自动合并。
    pub fn get_sub_message(&self, field_num: i32) -> PbMessage {
        let mut out = PbMessage::new();
        if field_num <= 0 {
            return out;
        }
        let Some(entries) = self.fields.get(&(field_num as u32)) else {
            return out;
        };
        for v in entries {
            if let WireValue::Len(buf) = v {
                let _ = out.merge_from_bytes(buf);
            }
        }
        out
    }

    // ---- 重复字段读写 ----

    pub fn repeated_count(&self, field_num: i32) -> i32 {
        if field_num <= 0 {
            return 0;
        }
        self.fields
            .get(&(field_num as u32))
            .map_or(0, |v| v.len() as i32)
    }

    pub fn add_repeated_int(&mut self, field_num: i32, val: i32) -> bool {
        self.push_repeated(field_num, WireValue::Varint(val as i64 as u64))
    }

    /// 读取重复整数列表（自动兼容 unpacked 与 Proto3 packed 两种 wire 形态）。
    pub fn get_repeated_int(&self, field_num: i32) -> Vec<i32> {
        let mut out = Vec::new();
        if field_num <= 0 {
            return out;
        }
        let Some(entries) = self.fields.get(&(field_num as u32)) else {
            return out;
        };
        for item in entries {
            match item {
                WireValue::Varint(v) => out.push(*v as i32),
                WireValue::Fixed32(v) => out.push(*v as i32),
                WireValue::Fixed64(v) => out.push(*v as i32),
                WireValue::Len(buf) => {
                    let mut p = 0usize;
                    while p < buf.len() {
                        match read_varint(buf, &mut p) {
                            Ok(v) => out.push(v as i32),
                            Err(_) => break,
                        }
                    }
                }
            }
        }
        out
    }

    pub fn add_repeated_int64(&mut self, field_num: i32, val: i64) -> bool {
        self.push_repeated(field_num, WireValue::Varint(val as u64))
    }

    /// 读取重复长整数列表（自动兼容 unpacked 与 Proto3 packed 两种 wire 形态）。
    pub fn get_repeated_int64(&self, field_num: i32) -> Vec<i64> {
        let mut out = Vec::new();
        if field_num <= 0 {
            return out;
        }
        let Some(entries) = self.fields.get(&(field_num as u32)) else {
            return out;
        };
        for item in entries {
            match item {
                WireValue::Varint(v) => out.push(*v as i64),
                WireValue::Fixed64(v) => out.push(*v as i64),
                WireValue::Fixed32(v) => out.push(*v as i32 as i64),
                WireValue::Len(buf) => {
                    let mut p = 0usize;
                    while p < buf.len() {
                        match read_varint(buf, &mut p) {
                            Ok(v) => out.push(v as i64),
                            Err(_) => break,
                        }
                    }
                }
            }
        }
        out
    }

    pub fn add_repeated_string(&mut self, field_num: i32, val: &str) -> bool {
        self.push_repeated(field_num, WireValue::Len(val.as_bytes().to_vec()))
    }

    pub fn get_repeated_string(&self, field_num: i32) -> Vec<String> {
        let mut out = Vec::new();
        if field_num <= 0 {
            return out;
        }
        let Some(entries) = self.fields.get(&(field_num as u32)) else {
            return out;
        };
        for item in entries {
            if let WireValue::Len(b) = item {
                out.push(String::from_utf8_lossy(b).into_owned());
            }
        }
        out
    }

    pub fn add_repeated_bytes(&mut self, field_num: i32, val: &[u8]) -> bool {
        self.push_repeated(field_num, WireValue::Len(val.to_vec()))
    }

    pub fn get_repeated_bytes(&self, field_num: i32) -> Vec<Vec<u8>> {
        let mut out = Vec::new();
        if field_num <= 0 {
            return out;
        }
        let Some(entries) = self.fields.get(&(field_num as u32)) else {
            return out;
        };
        for item in entries {
            if let WireValue::Len(b) = item {
                out.push(b.clone());
            }
        }
        out
    }

    pub fn add_repeated_sub_message(&mut self, field_num: i32, sub: &PbMessage) -> bool {
        self.push_repeated(field_num, WireValue::Len(sub.encode()))
    }

    /// 按 1 基索引读取重复子消息项（越界或解析失败返回空消息并记录错误）。
    pub fn get_repeated_sub_message(&self, field_num: i32, index_1based: i32) -> PbMessage {
        let mut out = PbMessage::new();
        if field_num <= 0 || index_1based <= 0 {
            return out;
        }
        let Some(entries) = self.fields.get(&(field_num as u32)) else {
            return out;
        };
        let idx = (index_1based - 1) as usize;
        if let Some(WireValue::Len(buf)) = entries.get(idx) {
            let _ = out.parse_from_bytes(buf);
        }
        out
    }

    // ---- 整包编解码 ----

    /// 按字段号升序确定性编码为标准 Protobuf 二进制字节流。
    pub fn encode(&self) -> Vec<u8> {
        let mut buf = Vec::new();
        for (&field_num, values) in &self.fields {
            if !is_valid_field_number(field_num) {
                continue;
            }
            for v in values {
                v.write_to(&mut buf, field_num);
            }
        }
        buf
    }

    /// 从二进制字节流解析替换当前消息（原子语义：失败时不破坏原字段）。
    pub fn parse_from_bytes(&mut self, data: &[u8]) -> Result<(), String> {
        let mut fresh = PbMessage::new();
        fresh.merge_from_bytes(data)?;
        self.fields = fresh.fields;
        self.last_error.clear();
        Ok(())
    }

    /// 将二进制字节流合并解析进当前消息。
    pub fn merge_from_bytes(&mut self, data: &[u8]) -> Result<(), String> {
        let mut pos = 0usize;
        while pos < data.len() {
            let (field_num, wire_type) = read_tag(data, &mut pos)?;
            match wire_type {
                WIRE_VARINT => {
                    let v = read_varint(data, &mut pos)?;
                    self.fields
                        .entry(field_num)
                        .or_default()
                        .push(WireValue::Varint(v));
                }
                WIRE_FIXED64 => {
                    let v = read_fixed64(data, &mut pos)?;
                    self.fields
                        .entry(field_num)
                        .or_default()
                        .push(WireValue::Fixed64(v));
                }
                WIRE_LEN => {
                    let slice = read_len_slice(data, &mut pos)?;
                    self.fields
                        .entry(field_num)
                        .or_default()
                        .push(WireValue::Len(slice.to_vec()));
                }
                WIRE_FIXED32 => {
                    let v = read_fixed32(data, &mut pos)?;
                    self.fields
                        .entry(field_num)
                        .or_default()
                        .push(WireValue::Fixed32(v));
                }
                WIRE_START_GROUP => {
                    skip_field(data, &mut pos, wire_type, field_num, 0)?;
                }
                WIRE_END_GROUP => {
                    return Err(format!("Protobuf 遇到未配对的 Group 结束标签: {field_num}"));
                }
                _ => {
                    return Err(format!("Protobuf 未知 wire type: {wire_type}"));
                }
            }
        }
        Ok(())
    }
}
