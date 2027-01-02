//! Pure-Std `@kotlin.Metadata` decoder (BitEncoding + minimal ProtoBuf reader).

use super::annotations::AnnotValue;
use super::{KotlinClassMeta, KotlinCtorMeta, KotlinFuncMeta, KotlinPropMeta};

const MAX_PROTO_FIELDS: usize = 65_536;
const MAX_KOTLIN_META_BYTES: usize = 4 * 1024 * 1024;
pub(super) const MAX_KOTLIN_STRINGS: usize = 16_384;

pub(super) fn decode_kotlin_metadata(pairs: &[(String, AnnotValue)]) -> Option<KotlinClassMeta> {
    let mut kind: i32 = 1;
    let mut d1: Vec<String> = Vec::new();
    let mut d2: Vec<String> = Vec::new();

    for (key, val) in pairs {
        match (key.as_str(), val) {
            ("k", AnnotValue::Int(v)) => kind = *v,
            ("d1", AnnotValue::Array(items)) => {
                for item in items {
                    if let AnnotValue::Str(s) = item {
                        d1.push(s.clone());
                    }
                }
            }
            ("d2", AnnotValue::Array(items)) => {
                for item in items {
                    if let AnnotValue::Str(s) = item {
                        d2.push(s.clone());
                    }
                }
            }
            _ => {}
        }
    }

    // Synthetic classes (k=3) and multi-file class parts (k=5) are non-public implementation details.
    if kind == 3 || kind == 5 {
        return Some(KotlinClassMeta {
            kind,
            is_public: false,
            is_object: false,
            is_companion: false,
            is_annotation_class: false,
            has_type_params: false,
            constructors: Vec::new(),
            functions: Vec::new(),
            properties: Vec::new(),
        });
    }

    let raw = kotlin_bit_decode(&d1);
    if raw.is_empty() {
        return Some(KotlinClassMeta {
            kind,
            is_public: kind == 1 || kind == 2 || kind == 4,
            is_object: false,
            is_companion: false,
            is_annotation_class: false,
            has_type_params: false,
            constructors: Vec::new(),
            functions: Vec::new(),
            properties: Vec::new(),
        });
    }

    let (st_len, st_start) = read_proto_varint(&raw, 0)?;
    let st_len_usize = usize::try_from(st_len).ok()?;
    let st_end = st_start.checked_add(st_len_usize)?;
    if st_end > raw.len() {
        return None;
    }
    let strings = decode_kotlin_string_table(&raw[st_start..st_end], &d2);
    let msg = &raw[st_end..];

    match kind {
        1 => Some(parse_kotlin_class_proto(msg, &strings)),
        2 => Some(parse_kotlin_package_proto(msg, &strings)),
        _ => Some(KotlinClassMeta {
            kind,
            is_public: kind == 4,
            is_object: false,
            is_companion: false,
            is_annotation_class: false,
            has_type_params: false,
            constructors: Vec::new(),
            functions: Vec::new(),
            properties: Vec::new(),
        }),
    }
}

/// Decodes Kotlin `BitEncoding.decodeBytes` (7-bit packed into UTF-16 code units).
fn kotlin_bit_decode(strings: &[String]) -> Vec<u8> {
    if strings.is_empty() {
        return Vec::new();
    }
    // Rare 8-bit encoding mode starts with U+0000 marker.
    if let Some(rest0) = strings[0].strip_prefix('\0') {
        let mut out = Vec::new();
        for ch in rest0.chars() {
            if out.len() >= MAX_KOTLIN_META_BYTES {
                return out;
            }
            out.push((ch as u32 & 0xFF) as u8);
        }
        for s in &strings[1..] {
            for ch in s.chars() {
                if out.len() >= MAX_KOTLIN_META_BYTES {
                    return out;
                }
                out.push((ch as u32 & 0xFF) as u8);
            }
        }
        return out;
    }

    let mut data: Vec<u8> = Vec::new();
    let max_units = MAX_KOTLIN_META_BYTES.saturating_mul(8) / 7 + 8;
    for s in strings {
        for unit in s.encode_utf16() {
            if data.len() >= max_units {
                break;
            }
            data.push((unit.wrapping_sub(1) & 0x7F) as u8);
        }
        if data.len() >= max_units {
            break;
        }
    }
    let res_len = (data.len().saturating_mul(7) / 8).min(MAX_KOTLIN_META_BYTES);
    let mut out = Vec::with_capacity(res_len);
    let mut bit: u32 = 0;
    let mut byte_idx: usize = 0;
    for _ in 0..res_len {
        if byte_idx + 1 >= data.len() {
            break;
        }
        let low = data[byte_idx] >> bit;
        byte_idx += 1;
        let mask = ((1u16 << (bit + 1)) - 1) as u8;
        let high = (data[byte_idx] & mask) << (7 - bit);
        out.push(low | high);
        if bit == 6 {
            byte_idx += 1;
            bit = 0;
        } else {
            bit += 1;
        }
    }
    out
}

pub(super) enum ProtoField<'a> {
    Varint(u64),
    Bytes(&'a [u8]),
}

pub(super) fn read_proto_varint(buf: &[u8], mut pos: usize) -> Option<(u64, usize)> {
    let mut val: u64 = 0;
    let mut shift: u32 = 0;
    while pos < buf.len() && shift < 64 {
        let b = buf[pos];
        pos += 1;
        val |= ((b & 0x7F) as u64) << shift;
        if (b & 0x80) == 0 {
            return Some((val, pos));
        }
        shift += 7;
    }
    None
}

pub(super) fn parse_proto_fields(buf: &[u8]) -> Vec<(u32, ProtoField<'_>)> {
    let mut out = Vec::new();
    let mut pos = 0usize;
    while pos < buf.len() && out.len() < MAX_PROTO_FIELDS {
        let Some((tag, next_pos)) = read_proto_varint(buf, pos) else {
            break;
        };
        pos = next_pos;
        let field_num = (tag >> 3) as u32;
        let wire = (tag & 0x7) as u8;
        match wire {
            0 => {
                let Some((v, np)) = read_proto_varint(buf, pos) else {
                    break;
                };
                pos = np;
                out.push((field_num, ProtoField::Varint(v)));
            }
            2 => {
                let Some((len, np)) = read_proto_varint(buf, pos) else {
                    break;
                };
                let Ok(len_usize) = usize::try_from(len) else {
                    break;
                };
                let end = match np.checked_add(len_usize) {
                    Some(e) if e <= buf.len() => e,
                    _ => break,
                };
                out.push((field_num, ProtoField::Bytes(&buf[np..end])));
                pos = end;
            }
            1 => {
                let Some(end) = pos.checked_add(8).filter(|&e| e <= buf.len()) else {
                    break;
                };
                pos = end;
            }
            5 => {
                let Some(end) = pos.checked_add(4).filter(|&e| e <= buf.len()) else {
                    break;
                };
                pos = end;
            }
            _ => break,
        }
    }
    out
}

pub(super) fn decode_kotlin_string_table(st_bytes: &[u8], d2: &[String]) -> Vec<String> {
    let mut strings = Vec::new();
    let mut d2_idx = 0usize;
    for (field, val) in parse_proto_fields(st_bytes) {
        if strings.len() >= MAX_KOTLIN_STRINGS {
            break;
        }
        if field == 1 {
            if let ProtoField::Bytes(rec) = val {
                let mut range = 1usize;
                let mut explicit_str: Option<String> = None;
                for (rf, rv) in parse_proto_fields(rec) {
                    match (rf, rv) {
                        (1, ProtoField::Varint(v)) => {
                            range = usize::try_from(v).unwrap_or(usize::MAX).min(4096);
                        }
                        (6, ProtoField::Bytes(b)) => {
                            explicit_str = Some(String::from_utf8_lossy(b).into_owned());
                        }
                        _ => {}
                    }
                }
                let allowed = MAX_KOTLIN_STRINGS.saturating_sub(strings.len());
                for _ in 0..range.min(allowed) {
                    if let Some(ref s) = explicit_str {
                        strings.push(s.clone());
                    } else if let Some(s) = d2.get(d2_idx) {
                        strings.push(s.clone());
                    } else {
                        strings.push(String::new());
                    }
                    d2_idx += 1;
                }
            }
        }
    }
    if strings.is_empty() {
        d2.to_vec()
    } else {
        strings
    }
}

fn parse_kotlin_class_proto(msg: &[u8], strings: &[String]) -> KotlinClassMeta {
    // ProtoBuf.Class.flags default = 6 (vis=3 PUBLIC, mod=0 FINAL, kind=0 CLASS)
    let mut flags: u64 = 6;
    let mut has_type_params = false;
    let mut constructors = Vec::new();
    let mut functions = Vec::new();
    let mut properties = Vec::new();

    for (field, val) in parse_proto_fields(msg) {
        match (field, val) {
            (1, ProtoField::Varint(v)) => flags = v,
            (5, ProtoField::Bytes(_)) => has_type_params = true,
            (8, ProtoField::Bytes(b)) => constructors.push(parse_kotlin_ctor_proto(b)),
            (9, ProtoField::Bytes(b)) => {
                if let Some(f) = parse_kotlin_func_proto(b, strings) {
                    functions.push(f);
                }
            }
            (10, ProtoField::Bytes(b)) => {
                if let Some(p) = parse_kotlin_prop_proto(b, strings) {
                    properties.push(p);
                }
            }
            _ => {}
        }
    }

    let vis = (flags >> 1) & 0x7;
    let class_kind = (flags >> 6) & 0x7;
    KotlinClassMeta {
        kind: 1,
        is_public: vis == 3,
        is_object: class_kind == 5 || class_kind == 6,
        is_companion: class_kind == 6,
        is_annotation_class: class_kind == 4,
        has_type_params,
        constructors,
        functions,
        properties,
    }
}

fn parse_kotlin_package_proto(msg: &[u8], strings: &[String]) -> KotlinClassMeta {
    let mut functions = Vec::new();
    let mut properties = Vec::new();

    for (field, val) in parse_proto_fields(msg) {
        match (field, val) {
            (3, ProtoField::Bytes(b)) => {
                if let Some(f) = parse_kotlin_func_proto(b, strings) {
                    functions.push(f);
                }
            }
            (4, ProtoField::Bytes(b)) => {
                if let Some(p) = parse_kotlin_prop_proto(b, strings) {
                    properties.push(p);
                }
            }
            _ => {}
        }
    }

    KotlinClassMeta {
        kind: 2,
        is_public: true,
        is_object: false,
        is_companion: false,
        is_annotation_class: false,
        has_type_params: false,
        constructors: Vec::new(),
        functions,
        properties,
    }
}

fn parse_kotlin_ctor_proto(buf: &[u8]) -> KotlinCtorMeta {
    // ProtoBuf.Constructor.flags default = 6 (vis=3 PUBLIC)
    let mut flags: u64 = 6;
    let mut param_count = 0usize;
    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (1, ProtoField::Varint(v)) => flags = v,
            (2, ProtoField::Bytes(_)) => param_count += 1,
            _ => {}
        }
    }
    KotlinCtorMeta {
        is_public: ((flags >> 1) & 0x7) == 3,
        param_count,
    }
}

fn parse_kotlin_func_proto(buf: &[u8], strings: &[String]) -> Option<KotlinFuncMeta> {
    // ProtoBuf.Function: f2=name, f4=type_parameter, f5/f11=receiver, f9=flags(default 6), f100=JvmMethodSignature
    let mut flags: u64 = 6;
    let mut name_idx: Option<usize> = None;
    let mut is_extension = false;
    let mut has_type_params = false;
    let mut jvm_name = None;
    let mut jvm_desc = None;

    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (2, ProtoField::Varint(v)) => name_idx = usize::try_from(v).ok(),
            (4, ProtoField::Bytes(_)) => has_type_params = true,
            (5, ProtoField::Bytes(_)) | (11, ProtoField::Varint(_)) => is_extension = true,
            (9, ProtoField::Varint(v)) => flags = v,
            (100, ProtoField::Bytes(sig_bytes)) => {
                let (jn, jd) = parse_jvm_method_sig(sig_bytes, strings);
                jvm_name = jn;
                jvm_desc = jd;
            }
            _ => {}
        }
    }

    let kotlin_name = strings.get(name_idx?)?.clone();
    Some(KotlinFuncMeta {
        kotlin_name,
        jvm_name,
        jvm_desc,
        is_public: ((flags >> 1) & 0x7) == 3,
        is_extension,
        has_type_params,
    })
}

fn parse_kotlin_prop_proto(buf: &[u8], strings: &[String]) -> Option<KotlinPropMeta> {
    // ProtoBuf.Property: f2=name, f5/f12=receiver, f7=getter_flags, f8=setter_flags, f11=flags(default 518), f100=JvmPropertySignature
    let mut flags: u64 = 518;
    let mut getter_flags: Option<u64> = None;
    let mut setter_flags: Option<u64> = None;
    let mut name_idx: Option<usize> = None;
    let mut is_extension = false;
    let mut getter_jvm_name = None;
    let mut setter_jvm_name = None;

    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (2, ProtoField::Varint(v)) => name_idx = usize::try_from(v).ok(),
            (5, ProtoField::Bytes(_)) | (12, ProtoField::Varint(_)) => is_extension = true,
            (7, ProtoField::Varint(v)) => getter_flags = Some(v),
            (8, ProtoField::Varint(v)) => setter_flags = Some(v),
            (11, ProtoField::Varint(v)) => flags = v,
            (100, ProtoField::Bytes(prop_sig)) => {
                for (pf, pv) in parse_proto_fields(prop_sig) {
                    match (pf, pv) {
                        (3, ProtoField::Bytes(g)) => {
                            let (gn, _) = parse_jvm_method_sig(g, strings);
                            getter_jvm_name = gn;
                        }
                        (4, ProtoField::Bytes(s)) => {
                            let (sn, _) = parse_jvm_method_sig(s, strings);
                            setter_jvm_name = sn;
                        }
                        _ => {}
                    }
                }
            }
            _ => {}
        }
    }

    let kotlin_name = strings.get(name_idx?)?.clone();
    let prop_public = ((flags >> 1) & 0x7) == 3;
    let is_var = ((flags >> 10) & 1) != 0;
    let getter_public = prop_public && getter_flags.map_or(true, |gf| ((gf >> 1) & 0x7) == 3);
    let setter_public = is_var
        && prop_public
        && setter_flags.map_or(true, |sf| ((sf >> 1) & 0x7) == 3);

    Some(KotlinPropMeta {
        kotlin_name,
        getter_jvm_name,
        setter_jvm_name,
        getter_public,
        setter_public,
        is_extension,
    })
}

fn parse_jvm_method_sig(buf: &[u8], strings: &[String]) -> (Option<String>, Option<String>) {
    let mut name = None;
    let mut desc = None;
    for (field, val) in parse_proto_fields(buf) {
        match (field, val) {
            (1, ProtoField::Varint(v)) => {
                name = usize::try_from(v).ok().and_then(|i| strings.get(i).cloned());
            }
            (2, ProtoField::Varint(v)) => {
                desc = usize::try_from(v).ok().and_then(|i| strings.get(i).cloned());
            }
            _ => {}
        }
    }
    (name, desc)
}
