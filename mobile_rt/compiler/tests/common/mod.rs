//! Shared test helpers for `openeasy-mobilec` integration test suites.

#![allow(dead_code)]

use std::fs;
use std::path::{Path, PathBuf};

use openeasy_mobilec::checker::CoreSpec;

pub fn load_real_spec() -> CoreSpec {
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    CoreSpec::load_from_file(&spec_path).expect("mobile_core.json should load cleanly")
}

pub fn temp_test_dir(name: &str) -> PathBuf {
    let dir = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("target")
        .join(format!("mobilec_{name}_tmp"));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).expect("create temp test dir");
    dir
}

pub fn contains_word(haystack: &str, word: &str) -> bool {
    let bytes = haystack.as_bytes();
    let wbytes = word.as_bytes();
    if wbytes.is_empty() || bytes.len() < wbytes.len() {
        return false;
    }
    let is_word_char = |b: u8| b.is_ascii_alphanumeric() || b == b'_';
    let mut start = 0;
    while let Some(pos) = haystack[start..].find(word) {
        let abs = start + pos;
        let left_ok = abs == 0 || !is_word_char(bytes[abs - 1]);
        let right_idx = abs + wbytes.len();
        let right_ok = right_idx == bytes.len() || !is_word_char(bytes[right_idx]);
        if left_ok && right_ok {
            return true;
        }
        start = abs + 1;
    }
    false
}

pub fn assert_strict_arkts_hygiene(ets: &str) {
    assert!(
        !contains_word(ets, "any"),
        "Generated ArkTS must contain ZERO `any`:\n{ets}"
    );
    assert!(
        !contains_word(ets, "unknown"),
        "Generated ArkTS must contain ZERO `unknown`:\n{ets}"
    );
    assert!(
        !contains_word(ets, "var"),
        "Generated ArkTS must contain ZERO `var`:\n{ets}"
    );
    assert!(
        !ets.contains("for (") || !ets.contains(" in "),
        "Generated ArkTS must not emit `for..in`:\n{ets}"
    );
    assert!(
        !ets.contains("'#"),
        "Generated ArkTS must not contain hardcoded hex colors:\n{ets}"
    );
    assert_balanced_delimiters(ets);
}

pub fn assert_balanced_delimiters(code: &str) {
    let chars: Vec<char> = code.chars().collect();
    let mut stack: Vec<char> = Vec::new();
    let mut i = 0;
    let mut in_single = false;
    let mut in_double = false;
    let mut in_template = false;
    let mut template_brace_depths: Vec<usize> = Vec::new();

    while i < chars.len() {
        let ch = chars[i];
        let next = chars.get(i + 1).copied();

        if !in_single && !in_double && !in_template && ch == '/' && next == Some('/') {
            while i < chars.len() && chars[i] != '\n' {
                i += 1;
            }
            continue;
        }
        if in_single {
            if ch == '\\' {
                i += 2;
                continue;
            }
            if ch == '\'' {
                in_single = false;
            }
            i += 1;
            continue;
        }
        if in_double {
            if ch == '\\' {
                i += 2;
                continue;
            }
            if ch == '"' {
                in_double = false;
            }
            i += 1;
            continue;
        }
        if in_template {
            if ch == '\\' {
                i += 2;
                continue;
            }
            if ch == '`' {
                in_template = false;
                i += 1;
                continue;
            }
            if ch == '$' && next == Some('{') {
                template_brace_depths.push(stack.len());
                stack.push('{');
                in_template = false;
                i += 2;
                continue;
            }
            i += 1;
            continue;
        }

        match ch {
            '\'' => in_single = true,
            '"' => in_double = true,
            '`' => in_template = true,
            '{' | '(' | '[' => stack.push(ch),
            '}' => {
                assert_eq!(
                    stack.pop(),
                    Some('{'),
                    "Unbalanced '}}' in generated code:\n{code}"
                );
                if template_brace_depths.last().copied() == Some(stack.len()) {
                    template_brace_depths.pop();
                    in_template = true;
                }
            }
            ')' => {
                assert_eq!(
                    stack.pop(),
                    Some('('),
                    "Unbalanced ')' in generated code:\n{code}"
                );
            }
            ']' => {
                assert_eq!(
                    stack.pop(),
                    Some('['),
                    "Unbalanced ']' in generated code:\n{code}"
                );
            }
            _ => {}
        }
        i += 1;
    }

    assert!(!in_single, "Unclosed single-quoted string:\n{code}");
    assert!(!in_double, "Unclosed double-quoted string:\n{code}");
    assert!(!in_template, "Unclosed template literal:\n{code}");
    assert!(
        stack.is_empty(),
        "Unclosed delimiters {:?} in generated code:\n{code}",
        stack
    );
}
