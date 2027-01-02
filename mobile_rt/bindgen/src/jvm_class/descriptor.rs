//! JVM Modified UTF-8 decoder (JVMS §4.4.7) and method/field descriptor parser (JVMS §4.3).

use super::ParsedDescriptor;
use crate::model::{BindgenError, BoundType};

const MAX_ARRAY_DESCRIPTOR_DEPTH: usize = 64;

/// Decodes JVM Modified UTF-8 (JVMS §4.4.7) into a Rust `String`.
///
/// Properly handles two-byte null (`0xC0 0x80` -> `U+0000`) and CESU-8 6-byte
/// surrogate pairs (`0xED 0xA0..0xAF ... 0xED 0xB0..0xBF ...`).
pub fn decode_modified_utf8(bytes: &[u8]) -> String {
    // Fast path: valid standard UTF-8 with no overlong null or surrogate sequences.
    if let Ok(s) = std::str::from_utf8(bytes) {
        return s.to_owned();
    }

    let mut units: Vec<u16> = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        let b0 = bytes[i];
        if b0 < 0x80 {
            units.push(b0 as u16);
            i += 1;
        } else if (b0 & 0xE0) == 0xC0 && i + 1 < bytes.len() && (bytes[i + 1] & 0xC0) == 0x80 {
            let b1 = bytes[i + 1];
            let code = (((b0 & 0x1F) as u16) << 6) | ((b1 & 0x3F) as u16);
            units.push(code);
            i += 2;
        } else if (b0 & 0xF0) == 0xE0
            && i + 2 < bytes.len()
            && (bytes[i + 1] & 0xC0) == 0x80
            && (bytes[i + 2] & 0xC0) == 0x80
        {
            let b1 = bytes[i + 1];
            let b2 = bytes[i + 2];
            let code = (((b0 & 0x0F) as u16) << 12)
                | (((b1 & 0x3F) as u16) << 6)
                | ((b2 & 0x3F) as u16);
            units.push(code);
            i += 3;
        } else {
            units.push(0xFFFD);
            i += 1;
        }
    }
    String::from_utf16_lossy(&units)
}

/// Parses a full JVM method descriptor such as `(Ljava/lang/String;[BI)Z`.
pub fn parse_method_descriptor(desc: &str) -> Result<ParsedDescriptor, BindgenError> {
    let bytes = desc.as_bytes();
    if bytes.first() != Some(&b'(') {
        return Err(BindgenError::new(format!(
            "JVM method descriptor must start with '(': '{desc}'"
        )));
    }
    let mut pos = 1usize;
    let mut params = Vec::new();
    while pos < bytes.len() && bytes[pos] != b')' {
        let start = pos;
        let ty = parse_field_type(desc, &mut pos, 0)?;
        let raw = desc[start..pos].to_owned();
        params.push((ty, raw));
    }
    if pos >= bytes.len() || bytes[pos] != b')' {
        return Err(BindgenError::new(format!(
            "JVM method descriptor missing ')': '{desc}'"
        )));
    }
    pos += 1;
    let ret_start = pos;
    let return_type = if bytes.get(pos) == Some(&b'V') {
        pos += 1;
        BoundType::Void
    } else {
        parse_field_type(desc, &mut pos, 0)?
    };
    if pos != bytes.len() {
        return Err(BindgenError::new(format!(
            "trailing characters in JVM method descriptor: '{desc}'"
        )));
    }
    let native_return = desc[ret_start..pos].to_owned();
    Ok(ParsedDescriptor {
        params,
        return_type,
        native_return,
    })
}

fn parse_field_type(desc: &str, pos: &mut usize, depth: usize) -> Result<BoundType, BindgenError> {
    if depth > MAX_ARRAY_DESCRIPTOR_DEPTH {
        return Err(BindgenError::new(format!(
            "JVM array descriptor nesting exceeds limit ({MAX_ARRAY_DESCRIPTOR_DEPTH}): '{desc}'"
        )));
    }
    let bytes = desc.as_bytes();
    let ch = *bytes.get(*pos).ok_or_else(|| {
        BindgenError::new(format!("unexpected end of JVM field descriptor: '{desc}'"))
    })?;
    *pos += 1;
    match ch {
        b'B' | b'C' | b'I' | b'S' => Ok(BoundType::Int),
        b'J' => Ok(BoundType::Long),
        b'F' => Ok(BoundType::Float),
        b'D' => Ok(BoundType::Double),
        b'Z' => Ok(BoundType::Bool),
        b'[' => {
            if bytes.get(*pos) == Some(&b'B') {
                *pos += 1;
                Ok(BoundType::Bytes)
            } else {
                let elem = parse_field_type(desc, pos, depth + 1)?;
                Ok(BoundType::Array(Box::new(elem)))
            }
        }
        b'L' => {
            let start = *pos;
            while *pos < bytes.len() && bytes[*pos] != b';' {
                *pos += 1;
            }
            if *pos >= bytes.len() {
                return Err(BindgenError::new(format!(
                    "unterminated object descriptor in '{desc}'"
                )));
            }
            let internal = &desc[start..*pos];
            if internal.is_empty()
                || internal
                    .bytes()
                    .any(|b| matches!(b, b'(' | b')' | b'[' | b' ' | b'\t' | b'\r' | b'\n'))
            {
                return Err(BindgenError::new(format!(
                    "invalid class name '{internal}' in JVM descriptor '{desc}'"
                )));
            }
            *pos += 1; // consume ';'
            if internal == "java/lang/String" {
                Ok(BoundType::String)
            } else {
                Ok(BoundType::Object {
                    native_name: internal.replace('/', "."),
                    nullable: false,
                })
            }
        }
        other => Err(BindgenError::new(format!(
            "invalid JVM descriptor character '{}' in '{desc}'",
            other as char
        ))),
    }
}
