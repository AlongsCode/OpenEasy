//! JVM runtime visible/invisible annotation attribute parsers (JVMS §4.7.16-19).

use super::kotlin_meta::decode_kotlin_metadata;
use super::{resolve_utf8, ByteCursor, CpEntry, KotlinClassMeta};
use crate::model::BindgenError;

#[derive(Default)]
pub(super) struct MethodAnnotInfo {
    pub is_nullable: bool,
    pub is_restricted: bool,
    pub is_jvm_synthetic: bool,
    pub is_hidden_deprecated: bool,
}

#[derive(Default)]
pub(super) struct ClassAnnotInfo {
    pub is_restricted: bool,
    pub is_hidden_deprecated: bool,
    pub kotlin_meta: Option<KotlinClassMeta>,
}

#[derive(Debug, Clone)]
pub(super) enum AnnotValue {
    Int(i32),
    Str(String),
    Enum(String, String),
    Array(Vec<AnnotValue>),
    Other,
}

fn is_nullable_annotation_desc(desc: &str) -> bool {
    matches!(
        desc,
        "Landroidx/annotation/Nullable;"
            | "Landroid/annotation/Nullable;"
            | "Lorg/jetbrains/annotations/Nullable;"
            | "Ljavax/annotation/Nullable;"
            | "Lorg/jspecify/annotations/Nullable;"
            | "Landroid/support/annotation/Nullable;"
            | "Lorg/checkerframework/checker/nullness/qual/Nullable;"
            | "Ledu/umd/cs/findbugs/annotations/Nullable;"
    )
}

fn is_restricted_annotation_desc(desc: &str) -> bool {
    desc == "Landroidx/annotation/RestrictTo;"
}

fn is_hidden_kotlin_deprecated(pairs: &[(String, AnnotValue)]) -> bool {
    for (key, val) in pairs {
        if key == "level" {
            if let AnnotValue::Enum(type_desc, const_name) = val {
                if (type_desc.is_empty() || type_desc == "Lkotlin/DeprecationLevel;")
                    && (const_name == "HIDDEN" || const_name == "ERROR")
                {
                    return true;
                }
            }
        }
    }
    false
}

pub(super) fn parse_method_annotations(pool: &[CpEntry], bytes: &[u8]) -> MethodAnnotInfo {
    let mut info = MethodAnnotInfo::default();
    let mut cur = ByteCursor::new(bytes);
    let Ok(count) = cur.read_u16() else {
        return info;
    };
    for _ in 0..count {
        let Ok((desc, pairs)) = read_annotation(pool, &mut cur) else {
            break;
        };
        if is_nullable_annotation_desc(&desc) {
            info.is_nullable = true;
        } else if is_restricted_annotation_desc(&desc) {
            info.is_restricted = true;
        } else if desc == "Lkotlin/jvm/JvmSynthetic;" {
            info.is_jvm_synthetic = true;
        } else if desc == "Lkotlin/Deprecated;" && is_hidden_kotlin_deprecated(&pairs) {
            info.is_hidden_deprecated = true;
        }
    }
    info
}

pub(super) fn parse_class_annotations(pool: &[CpEntry], bytes: &[u8]) -> ClassAnnotInfo {
    let mut info = ClassAnnotInfo::default();
    let mut cur = ByteCursor::new(bytes);
    let Ok(count) = cur.read_u16() else {
        return info;
    };
    for _ in 0..count {
        let Ok((desc, pairs)) = read_annotation(pool, &mut cur) else {
            break;
        };
        if is_restricted_annotation_desc(&desc) {
            info.is_restricted = true;
        } else if desc == "Lkotlin/Deprecated;" && is_hidden_kotlin_deprecated(&pairs) {
            info.is_hidden_deprecated = true;
        } else if desc == "Lkotlin/Metadata;" {
            info.kotlin_meta = decode_kotlin_metadata(&pairs);
        }
    }
    info
}

pub(super) fn parse_parameter_nullability(pool: &[CpEntry], bytes: &[u8]) -> Vec<bool> {
    let mut cur = ByteCursor::new(bytes);
    let Ok(param_count) = cur.read_u8() else {
        return Vec::new();
    };
    let mut out = vec![false; param_count as usize];
    for slot in &mut out {
        let Ok(annot_count) = cur.read_u16() else {
            break;
        };
        for _ in 0..annot_count {
            let Ok((desc, _)) = read_annotation(pool, &mut cur) else {
                return out;
            };
            if is_nullable_annotation_desc(&desc) {
                *slot = true;
            }
        }
    }
    out
}

pub(super) fn read_annotation(
    pool: &[CpEntry],
    cur: &mut ByteCursor<'_>,
) -> Result<(String, Vec<(String, AnnotValue)>), BindgenError> {
    read_annotation_depth(pool, cur, 0)
}

fn read_annotation_depth(
    pool: &[CpEntry],
    cur: &mut ByteCursor<'_>,
    depth: usize,
) -> Result<(String, Vec<(String, AnnotValue)>), BindgenError> {
    if depth > 16 {
        return Err(BindgenError::new("annotation nesting limit exceeded"));
    }
    let type_idx = cur.read_u16()?;
    let pair_count = cur.read_u16()? as usize;
    let desc = resolve_utf8(pool, type_idx)?.to_owned();
    let mut pairs = Vec::with_capacity(pair_count.min(cur.remaining() / 3).min(256));
    for _ in 0..pair_count {
        let name_idx = cur.read_u16()?;
        let key = resolve_utf8(pool, name_idx).unwrap_or("").to_owned();
        let val = read_element_value(pool, cur, depth + 1)?;
        pairs.push((key, val));
    }
    Ok((desc, pairs))
}

fn read_element_value(
    pool: &[CpEntry],
    cur: &mut ByteCursor<'_>,
    depth: usize,
) -> Result<AnnotValue, BindgenError> {
    if depth > 16 {
        return Err(BindgenError::new("annotation nesting limit exceeded"));
    }
    let tag = cur.read_u8()?;
    match tag {
        b'B' | b'C' | b'I' | b'S' | b'Z' => {
            let idx = cur.read_u16()?;
            match pool.get(idx as usize) {
                Some(CpEntry::Integer(v)) => Ok(AnnotValue::Int(*v)),
                _ => Ok(AnnotValue::Other),
            }
        }
        b'D' | b'F' | b'J' => {
            let _ = cur.read_u16()?;
            Ok(AnnotValue::Other)
        }
        b's' => {
            let idx = cur.read_u16()?;
            Ok(resolve_utf8(pool, idx)
                .map(|s| AnnotValue::Str(s.to_owned()))
                .unwrap_or(AnnotValue::Other))
        }
        b'e' => {
            let type_idx = cur.read_u16()?;
            let const_idx = cur.read_u16()?;
            let tn = resolve_utf8(pool, type_idx).unwrap_or("").to_owned();
            let cn = resolve_utf8(pool, const_idx).unwrap_or("").to_owned();
            Ok(AnnotValue::Enum(tn, cn))
        }
        b'c' => {
            let _ = cur.read_u16()?;
            Ok(AnnotValue::Other)
        }
        b'@' => {
            let _ = read_annotation_depth(pool, cur, depth + 1)?;
            Ok(AnnotValue::Other)
        }
        b'[' => {
            let count = cur.read_u16()? as usize;
            let mut items = Vec::with_capacity(count.min(cur.remaining()).min(256));
            for _ in 0..count {
                items.push(read_element_value(pool, cur, depth + 1)?);
            }
            Ok(AnnotValue::Array(items))
        }
        other => Err(BindgenError::new(format!(
            "unknown annotation element_value tag 0x{other:02X}"
        ))),
    }
}
