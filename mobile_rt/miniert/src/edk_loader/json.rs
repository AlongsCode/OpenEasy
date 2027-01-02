//! Pure-Rust JSON escaping, formatting, and string-array parsing for EDK FFI bridges.

use super::{invoke_edk_text_command, load_edk_library, EdkInvokeOutcome, LoadedEdkSummary};

/// Escapes a UTF-8 string for embedding inside a JSON double-quoted string literal.
pub fn json_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 8);
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\u{08}' => out.push_str("\\b"),
            '\u{0C}' => out.push_str("\\f"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => {
                use core::fmt::Write as _;
                let _ = write!(&mut out, "\\u{:04x}", c as u32);
            }
            c => out.push(c),
        }
    }
    out
}

/// Formats a compact JSON error envelope `{"ok":false,"error":"..."}`.
pub fn format_error_json(err: &str) -> String {
    format!("{{\"ok\":false,\"error\":\"{}\"}}", json_escape(err))
}

impl LoadedEdkSummary {
    /// Serializes this loaded library summary into a compact JSON string.
    pub fn to_json(&self) -> String {
        let mut cmds = String::new();
        for (i, c) in self.commands.iter().enumerate() {
            if i > 0 {
                cmds.push(',');
            }
            cmds.push('"');
            cmds.push_str(&json_escape(c));
            cmds.push('"');
        }
        format!(
            "{{\"ok\":true,\"handle\":{},\"name\":\"{}\",\"guid\":\"{}\",\"major_ver\":{},\"minor_ver\":{},\"commands\":[{}]}}",
            self.handle,
            json_escape(&self.name),
            json_escape(&self.guid),
            self.major_ver,
            self.minor_ver,
            cmds
        )
    }
}

impl EdkInvokeOutcome {
    /// Serializes this invocation outcome into a compact JSON string.
    pub fn to_json(&self) -> String {
        let text_json = match &self.text {
            Some(s) => format!("\"{}\"", json_escape(s)),
            None => "null".to_owned(),
        };
        let bin_json = match &self.bin_hex {
            Some(h) => format!("\"{}\"", json_escape(h)),
            None => "null".to_owned(),
        };
        format!(
            "{{\"ok\":true,\"text\":{},\"bin_hex\":{},\"data_type\":{},\"active_blocks_delta\":{},\"active_bytes_delta\":{}}}",
            text_json,
            bin_json,
            self.data_type,
            self.active_blocks_delta,
            self.active_bytes_delta
        )
    }
}

/// Loads an EDK library and formats the result as compact JSON.
pub fn load_edk_library_json(path: &str) -> String {
    match load_edk_library(path) {
        Ok(summary) => summary.to_json(),
        Err(err) => format!(
            "{{\"ok\":false,\"handle\":0,\"error\":\"{}\"}}",
            json_escape(&err)
        ),
    }
}

/// Invokes a text-argument EDK command and formats the result as compact JSON.
pub fn invoke_edk_text_command_json(handle: u64, cmd_name: &str, text_args: &[String]) -> String {
    match invoke_edk_text_command(handle, cmd_name, text_args) {
        Ok(outcome) => outcome.to_json(),
        Err(err) => format_error_json(&err),
    }
}

/// Strictly parses a JSON array of strings (e.g. `["a", "b"]`) with zero external crates.
///
/// Supports full UTF-8, standard JSON escapes (`\"`, `\\`, `\/`, `\b`, `\f`,
/// `\n`, `\r`, `\t`), and `\uXXXX` escapes including UTF-16 surrogate pairs.
pub fn parse_json_string_array(input: &str) -> Result<Vec<String>, String> {
    let bytes = input.as_bytes();
    let len = bytes.len();
    let mut pos = 0usize;

    let skip_ws = |p: &mut usize| {
        while *p < len && matches!(bytes[*p], b' ' | b'\t' | b'\r' | b'\n') {
            *p += 1;
        }
    };

    let parse_hex4 = |p: &mut usize| -> Result<u16, String> {
        if *p + 4 > len {
            return Err("truncated \\uXXXX unicode escape in JSON string".to_owned());
        }
        let mut val: u16 = 0;
        for _ in 0..4 {
            let b = bytes[*p];
            *p += 1;
            let digit = match b {
                b'0'..=b'9' => (b - b'0') as u16,
                b'a'..=b'f' => (b - b'a' + 10) as u16,
                b'A'..=b'F' => (b - b'A' + 10) as u16,
                _ => return Err("invalid hex digit in \\uXXXX unicode escape".to_owned()),
            };
            val = (val << 4) | digit;
        }
        Ok(val)
    };

    skip_ws(&mut pos);
    if pos >= len || bytes[pos] != b'[' {
        return Err("expected '[' at start of JSON string array".to_owned());
    }
    pos += 1;
    skip_ws(&mut pos);

    let mut out = Vec::new();
    if pos < len && bytes[pos] == b']' {
        pos += 1;
        skip_ws(&mut pos);
        if pos != len {
            return Err("unexpected trailing characters after JSON array".to_owned());
        }
        return Ok(out);
    }

    loop {
        skip_ws(&mut pos);
        if pos >= len || bytes[pos] != b'"' {
            return Err(format!(
                "expected '\"' starting string element at byte offset {pos}"
            ));
        }
        pos += 1;

        let mut elem = String::new();
        let mut closed = false;
        while pos < len {
            let b = bytes[pos];
            match b {
                b'"' => {
                    pos += 1;
                    closed = true;
                    break;
                }
                b'\\' => {
                    pos += 1;
                    if pos >= len {
                        return Err("unterminated escape sequence in JSON string".to_owned());
                    }
                    let esc = bytes[pos];
                    pos += 1;
                    match esc {
                        b'"' => elem.push('"'),
                        b'\\' => elem.push('\\'),
                        b'/' => elem.push('/'),
                        b'b' => elem.push('\u{08}'),
                        b'f' => elem.push('\u{0C}'),
                        b'n' => elem.push('\n'),
                        b'r' => elem.push('\r'),
                        b't' => elem.push('\t'),
                        b'u' => {
                            let code = parse_hex4(&mut pos)?;
                            if (0xD800..=0xDBFF).contains(&code) {
                                if pos + 2 > len || bytes[pos] != b'\\' || bytes[pos + 1] != b'u' {
                                    return Err(
                                        "unpaired UTF-16 high surrogate in JSON string".to_owned()
                                    );
                                }
                                pos += 2;
                                let low = parse_hex4(&mut pos)?;
                                if !(0xDC00..=0xDFFF).contains(&low) {
                                    return Err(
                                        "invalid UTF-16 low surrogate in JSON string".to_owned()
                                    );
                                }
                                let cp = 0x10000
                                    + (((code as u32 - 0xD800) << 10) | (low as u32 - 0xDC00));
                                let ch = char::from_u32(cp)
                                    .ok_or_else(|| "invalid unicode scalar value".to_owned())?;
                                elem.push(ch);
                            } else if (0xDC00..=0xDFFF).contains(&code) {
                                return Err(
                                    "unexpected UTF-16 low surrogate in JSON string".to_owned()
                                );
                            } else {
                                let ch = char::from_u32(code as u32)
                                    .ok_or_else(|| "invalid unicode scalar value".to_owned())?;
                                elem.push(ch);
                            }
                        }
                        other => {
                            return Err(format!(
                                "invalid escape sequence '\\{}' in JSON string",
                                other as char
                            ));
                        }
                    }
                }
                0x00..=0x1F => {
                    return Err(format!(
                        "unescaped control character 0x{b:02X} inside JSON string"
                    ));
                }
                _ => {
                    // Advance one full UTF-8 character safely (since `input` is valid `&str`).
                    let rest = &input[pos..];
                    let ch = rest
                        .chars()
                        .next()
                        .ok_or_else(|| "unexpected end of UTF-8 string".to_owned())?;
                    elem.push(ch);
                    pos += ch.len_utf8();
                }
            }
        }

        if !closed {
            return Err("unterminated JSON string literal".to_owned());
        }
        out.push(elem);

        skip_ws(&mut pos);
        if pos >= len {
            return Err("unterminated JSON array (expected ',' or ']')".to_owned());
        }
        match bytes[pos] {
            b',' => {
                pos += 1;
            }
            b']' => {
                pos += 1;
                break;
            }
            other => {
                return Err(format!(
                    "expected ',' or ']' after JSON string element, found '{}'",
                    other as char
                ));
            }
        }
    }

    skip_ws(&mut pos);
    if pos != len {
        return Err("unexpected trailing characters after JSON array".to_owned());
    }
    Ok(out)
}

/// Parses an argument specification string accepted by JNI / C-ABI bridges.
///
/// Accepts:
/// - Empty string `""` -> zero arguments (`vec![]`)
/// - JSON string array (leading `'['`, e.g. `["a", "b"]`) -> strictly parsed via
///   [`parse_json_string_array`]
/// - Unit-separator delimited string (`'\u{001F}'`) -> split into arguments
pub fn parse_edk_args_spec(input: &str) -> Result<Vec<String>, String> {
    if input.is_empty() {
        return Ok(Vec::new());
    }
    let trimmed = input.trim_start();
    if trimmed.starts_with('[') {
        parse_json_string_array(trimmed)
    } else {
        Ok(input.split('\u{001F}').map(str::to_owned).collect())
    }
}
