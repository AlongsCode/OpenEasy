//! Comment stripping and balanced-delimiter lexical helpers for ArkTS / JSON5 scanning.

/// Strips `//` and `/* ... */` comments while preserving string, template, and regex literals.
pub(super) fn strip_comments_preserve_strings(input: &str) -> String {
    let chars: Vec<char> = input.chars().collect();
    let mut out = String::with_capacity(input.len());
    let mut i = 0;
    let mut last_sig: char = '\0';

    while i < chars.len() {
        let ch = chars[i];
        if ch == '\'' || ch == '"' || ch == '`' {
            let (raw_end, _, _) = scan_string_end(&chars, i);
            for &c in &chars[i..raw_end] {
                out.push(c);
            }
            i = raw_end;
            last_sig = ch;
            continue;
        }
        if ch == '/' && chars.get(i + 1) == Some(&'/') {
            i += 2;
            while i < chars.len() && chars[i] != '\n' {
                i += 1;
            }
            out.push(' ');
            continue;
        }
        if ch == '/' && chars.get(i + 1) == Some(&'*') {
            i += 2;
            while i + 1 < chars.len() && !(chars[i] == '*' && chars[i + 1] == '/') {
                if chars[i] == '\n' {
                    out.push('\n');
                }
                i += 1;
            }
            i = (i + 2).min(chars.len());
            out.push(' ');
            continue;
        }
        // Handle JS/ArkTS regex literals (e.g. `/\\/g`) after expression-starting punctuation.
        if ch == '/'
            && matches!(
                last_sig,
                '\0' | '(' | '=' | ',' | ':' | '[' | '!' | '&' | '|' | '?' | ';' | '{' | '}'
            )
        {
            if let Some(regex_end) = try_scan_regex_literal(&chars, i) {
                for _ in i..regex_end {
                    out.push(' ');
                }
                i = regex_end;
                last_sig = '/';
                continue;
            }
        }
        out.push(ch);
        if !ch.is_whitespace() {
            last_sig = ch;
        }
        i += 1;
    }
    out
}

fn try_scan_regex_literal(chars: &[char], start: usize) -> Option<usize> {
    let mut i = start + 1;
    let mut in_class = false;
    while i < chars.len() {
        let ch = chars[i];
        if ch == '\n' || ch == '\r' {
            return None;
        }
        if ch == '\\' {
            i += 2;
            continue;
        }
        if ch == '[' {
            in_class = true;
        } else if ch == ']' {
            in_class = false;
        } else if ch == '/' && !in_class {
            i += 1;
            while i < chars.len() && chars[i].is_ascii_alphabetic() {
                i += 1;
            }
            return Some(i);
        }
        i += 1;
    }
    None
}

fn scan_string_end(chars: &[char], start: usize) -> (usize, String, bool) {
    let quote = chars[start];
    let mut i = start + 1;
    let mut val = String::new();
    while i < chars.len() {
        let ch = chars[i];
        if ch == '\\' && i + 1 < chars.len() {
            val.push(chars[i + 1]);
            i += 2;
            continue;
        }
        if ch == quote {
            return (i + 1, val, true);
        }
        val.push(ch);
        i += 1;
    }
    (i, val, false)
}

pub(super) fn read_quoted_string(chars: &[char], start: usize) -> (String, usize) {
    let (end, val, _) = scan_string_end(chars, start);
    (val, end)
}

pub(super) fn read_quoted_string_checked(chars: &[char], start: usize) -> (String, usize, bool) {
    let (end, val, closed) = scan_string_end(chars, start);
    (val, end, closed)
}

pub(super) fn read_balanced(
    chars: &[char],
    start: usize,
    open: char,
    close: char,
) -> Option<(String, usize)> {
    if chars.get(start) != Some(&open) {
        return None;
    }
    let mut depth = 0i32;
    let mut i = start;
    let mut prev = '\0';
    while i < chars.len() {
        let ch = chars[i];
        if ch == '\'' || ch == '"' || ch == '`' {
            let (next_i, _, _) = scan_string_end(chars, i);
            i = next_i;
            prev = ch;
            continue;
        }
        if ch == open {
            depth += 1;
        } else if ch == close && !(open == '<' && prev == '=') {
            depth -= 1;
            if depth == 0 {
                let inner: String = chars[start + 1..i].iter().collect();
                return Some((inner, i + 1));
            }
        }
        prev = ch;
        i += 1;
    }
    None
}

pub(super) fn skip_ws(chars: &[char], mut i: usize) -> usize {
    while i < chars.len() && chars[i].is_whitespace() {
        i += 1;
    }
    i
}

pub(super) fn is_ident_start(ch: char) -> bool {
    ch.is_alphabetic() || ch == '_' || ch == '$'
}

pub(super) fn is_ident_continue(ch: char) -> bool {
    ch.is_alphanumeric() || ch == '_' || ch == '$'
}

pub(super) fn read_ident(chars: &[char], start: usize) -> (String, usize) {
    let mut i = start;
    while i < chars.len() && is_ident_continue(chars[i]) {
        i += 1;
    }
    (chars[start..i].iter().collect(), i)
}

pub(super) fn normalize_ws(s: &str) -> String {
    s.split_whitespace().collect::<Vec<_>>().join(" ")
}
