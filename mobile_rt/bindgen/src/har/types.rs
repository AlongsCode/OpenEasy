//! ArkTS parameter, generic, union, and return type parsers.

use super::scanner::normalize_ws;
use crate::model::{split_top_level_commas, BoundParam, BoundType};

const MAX_ARKTS_TYPE_DEPTH: usize = 32;

pub(super) fn parse_type_param_names(raw: &str) -> Vec<String> {
    split_top_level_commas(raw)
        .into_iter()
        .filter_map(|part| {
            let name = part
                .split(|c: char| c.is_whitespace() || c == '=' || c == ':')
                .next()?
                .trim();
            if name.is_empty() {
                None
            } else {
                Some(name.to_owned())
            }
        })
        .collect()
}

pub(super) fn parse_arkts_params(params_raw: &str) -> Vec<BoundParam> {
    let mut params = Vec::new();
    for part in split_top_level_commas(params_raw) {
        let mut s = part.trim();
        if s.is_empty() {
            continue;
        }
        let mut variadic = false;
        if let Some(rest) = s.strip_prefix("...") {
            variadic = true;
            s = rest.trim_start();
        }

        // Split off top-level `= defaultExpr` (ignoring `=>` in function types).
        let (before_eq, has_default) = split_default_value(s);
        let mut optional = has_default;

        // Split parameter name and `: Type` at first top-level `:`.
        let (name_part, type_part) = match find_top_level_colon(before_eq) {
            Some(colon_idx) => (before_eq[..colon_idx].trim(), before_eq[colon_idx + 1..].trim()),
            None => (before_eq.trim(), "Object"),
        };

        let clean_name = if let Some(stripped) = name_part.strip_suffix('?') {
            optional = true;
            stripped.trim()
        } else {
            name_part
        };
        if clean_name.is_empty() {
            continue;
        }

        let clean_type = normalize_ws(type_part);
        let (bound_type, _) = parse_arkts_type(&clean_type);
        let nullable = matches!(bound_type, BoundType::Object { nullable: true, .. })
            || clean_type.contains("| null")
            || clean_type.contains("| undefined");
        params.push(BoundParam {
            name: clean_name.to_owned(),
            param_type: bound_type,
            native_type: clean_type,
            optional,
            nullable,
            variadic,
        });
    }
    params
}

fn split_default_value(s: &str) -> (&str, bool) {
    let bytes = s.as_bytes();
    let mut angle = 0i32;
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut quote: Option<u8> = None;
    let mut i = 0;
    while i < bytes.len() {
        let b = bytes[i];
        if let Some(q) = quote {
            if b == b'\\' {
                i += 2;
                continue;
            }
            if b == q {
                quote = None;
            }
            i += 1;
            continue;
        }
        match b {
            b'\'' | b'"' | b'`' => quote = Some(b),
            b'<' => angle += 1,
            b'>' if i > 0 && bytes[i - 1] != b'=' && angle > 0 => angle -= 1,
            b'(' => paren += 1,
            b')' if paren > 0 => paren -= 1,
            b'[' => bracket += 1,
            b']' if bracket > 0 => bracket -= 1,
            b'{' => brace += 1,
            b'}' if brace > 0 => brace -= 1,
            b'=' if angle == 0
                && paren == 0
                && bracket == 0
                && brace == 0
                && bytes.get(i + 1) != Some(&b'>')
                && bytes.get(i + 1) != Some(&b'=') =>
            {
                return (s[..i].trim(), true);
            }
            _ => {}
        }
        i += 1;
    }
    (s.trim(), false)
}

fn find_top_level_colon(s: &str) -> Option<usize> {
    let mut paren = 0i32;
    let mut angle = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    for (idx, ch) in s.char_indices() {
        match ch {
            '(' => paren += 1,
            ')' if paren > 0 => paren -= 1,
            '<' => angle += 1,
            '>' if angle > 0 => angle -= 1,
            '[' => bracket += 1,
            ']' if bracket > 0 => bracket -= 1,
            '{' => brace += 1,
            '}' if brace > 0 => brace -= 1,
            ':' if paren == 0 && angle == 0 && bracket == 0 && brace == 0 => return Some(idx),
            _ => {}
        }
    }
    None
}

pub(super) fn parse_arkts_return_type(raw: &str) -> (BoundType, bool, String) {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return (BoundType::Void, false, "void".to_owned());
    }
    let (ty, is_promise) = parse_arkts_type(trimmed);
    (ty, is_promise, trimmed.to_owned())
}

/// Parses an ArkTS type annotation into `(BoundType, is_promise)`.
pub fn parse_arkts_type(raw: &str) -> (BoundType, bool) {
    parse_arkts_type_depth(raw, 0)
}

fn parse_arkts_type_depth(raw: &str, depth: usize) -> (BoundType, bool) {
    if depth > MAX_ARKTS_TYPE_DEPTH {
        return (
            BoundType::Object {
                native_name: "Object".to_owned(),
                nullable: false,
            },
            false,
        );
    }
    let s = raw
        .trim()
        .strip_prefix("readonly ")
        .unwrap_or(raw.trim())
        .trim();
    if s.is_empty() || s == "void" || s == "undefined" {
        return (BoundType::Void, false);
    }

    // Split top-level union `T | undefined | null` before unwrapping generics so
    // `Promise<string> | Promise<number>` is not mis-parsed as a single Promise.
    let union_parts = split_top_level_union(s);
    if union_parts.len() > 1 {
        let mut nullable = false;
        let mut non_null = Vec::new();
        for part in union_parts {
            let p = part.trim();
            if p == "undefined" || p == "null" {
                nullable = true;
            } else {
                non_null.push(p.to_owned());
            }
        }
        if non_null.len() == 1 {
            let (mut base, is_p) = parse_arkts_type_depth(&non_null[0], depth + 1);
            if nullable {
                if let BoundType::Object {
                    nullable: ref mut n,
                    ..
                } = base
                {
                    *n = true;
                }
            }
            return (base, is_p);
        }
        return (
            BoundType::Object {
                native_name: "Object".to_owned(),
                nullable,
            },
            false,
        );
    }

    // Unwrap `Promise<T>`
    if let Some(inner) = strip_generic_wrapper(s, "Promise") {
        let (inner_ty, _) = parse_arkts_type_depth(inner, depth + 1);
        return (inner_ty, true);
    }

    // Array forms: `T[]` or `Array<T>`
    if let Some(elem) = s.strip_suffix("[]") {
        let elem_trimmed = elem.trim();
        let inner_clean = elem_trimmed
            .strip_prefix('(')
            .and_then(|x| x.strip_suffix(')'))
            .unwrap_or(elem_trimmed);
        let (elem_ty, _) = parse_arkts_type_depth(inner_clean, depth + 1);
        return (BoundType::Array(Box::new(elem_ty)), false);
    }
    if let Some(inner) = strip_generic_wrapper(s, "Array") {
        let (elem_ty, _) = parse_arkts_type_depth(inner, depth + 1);
        return (BoundType::Array(Box::new(elem_ty)), false);
    }

    let ty = match s {
        "string" => BoundType::String,
        "number" => BoundType::Double,
        "bigint" => BoundType::Long,
        "boolean" => BoundType::Bool,
        "Uint8Array" | "ArrayBuffer" => BoundType::Bytes,
        "void" | "never" => BoundType::Void,
        other => BoundType::Object {
            native_name: other.to_owned(),
            nullable: false,
        },
    };
    (ty, false)
}

fn strip_generic_wrapper<'a>(s: &'a str, wrapper: &str) -> Option<&'a str> {
    let rest = s.strip_prefix(wrapper)?.trim_start();
    if !rest.starts_with('<') || !rest.ends_with('>') {
        return None;
    }
    // Verify the leading `<` matches the VERY LAST `>` (balanced angle brackets).
    let mut depth = 0i32;
    let mut prev = '\0';
    let last_idx = rest.len() - 1;
    for (idx, ch) in rest.char_indices() {
        if ch == '<' {
            depth += 1;
        } else if ch == '>' && prev != '=' {
            depth -= 1;
            if depth == 0 {
                if idx != last_idx {
                    return None;
                }
                return Some(rest[1..last_idx].trim());
            }
        }
        prev = ch;
    }
    None
}

fn split_top_level_union(s: &str) -> Vec<String> {
    let mut parts = Vec::new();
    let mut cur = String::new();
    let mut angle = 0i32;
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut prev = '\0';

    for ch in s.chars() {
        match ch {
            '<' => {
                angle += 1;
                cur.push(ch);
            }
            '>' => {
                if prev != '=' && angle > 0 {
                    angle -= 1;
                }
                cur.push(ch);
            }
            '(' => {
                paren += 1;
                cur.push(ch);
            }
            ')' => {
                if paren > 0 {
                    paren -= 1;
                }
                cur.push(ch);
            }
            '[' => {
                bracket += 1;
                cur.push(ch);
            }
            ']' => {
                if bracket > 0 {
                    bracket -= 1;
                }
                cur.push(ch);
            }
            '{' => {
                brace += 1;
                cur.push(ch);
            }
            '}' => {
                if brace > 0 {
                    brace -= 1;
                }
                cur.push(ch);
            }
            '|' if angle == 0 && paren == 0 && bracket == 0 && brace == 0 => {
                parts.push(cur.trim().to_owned());
                cur.clear();
            }
            _ => cur.push(ch),
        }
        prev = ch;
    }
    if !cur.trim().is_empty() {
        parts.push(cur.trim().to_owned());
    }
    parts
}
