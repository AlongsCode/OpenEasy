//! Shared Easy language conformance test runner for `openeasy-mobilec` (Rust mobile frontend).
//!
//! Loads the exact same conformance manifest validated by the desktop C++
//! `easy_lang` test suite (`easy_lang/tests/test_easy_lang.cpp`) at
//! `spec/easy_conformance/manifest.json` (with legacy fallback lookup), and verifies every
//! `shared` and `mobile` positive/negative fixture across:
//! - Lexer / literals (`openeasy_mobilec::lexer::tokenize`)
//! - Declarations & control flow (`openeasy_mobilec::parse_for_target`)
//! - Conditional compilation (`openeasy_mobilec::preprocess::preprocess`)
//! - Unified `*.ui.ez` DSL (`openeasy_mobilec::ui_ez::parse_ui_ez_for_target`)

use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};

use openeasy_mobilec::checker::CoreSpec;
use openeasy_mobilec::json::{parse_json, JsonValue};

mod compat;
mod corpus;
mod parity;

pub(crate) fn locate_conformance_dir() -> PathBuf {
    let mut tried = Vec::new();
    if let Ok(env_root) = std::env::var("OPENEASY_REPO_ROOT") {
        let root = PathBuf::from(env_root);
        for rel in ["spec/easy_conformance", "spec/e26_conformance"] {
            let candidate = root.join(rel);
            if candidate.join("manifest.json").is_file() {
                return candidate;
            }
            tried.push(candidate);
        }
    }
    let manifest_dir = Path::new(env!("CARGO_MANIFEST_DIR"));
    for rel in ["../../spec/easy_conformance", "../../spec/e26_conformance"] {
        let candidate = manifest_dir.join(rel);
        if candidate.join("manifest.json").is_file() {
            return candidate;
        }
        tried.push(candidate);
    }
    panic!(
        "Could not locate conformance manifest.json (tried: {})",
        tried
            .iter()
            .map(|p| p.display().to_string())
            .collect::<Vec<_>>()
            .join(", ")
    );
}

pub(crate) fn load_manifest() -> (PathBuf, JsonValue) {
    let dir = locate_conformance_dir();
    let manifest_path = dir.join("manifest.json");
    let raw = fs::read_to_string(&manifest_path).unwrap_or_else(|e| {
        panic!("{} must be readable UTF-8: {e}", manifest_path.display())
    });
    let val = parse_json(&raw)
        .unwrap_or_else(|e| panic!("{} must be valid JSON: {e}", manifest_path.display()));
    (dir, val)
}

pub(crate) fn load_real_mobile_spec() -> CoreSpec {
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    CoreSpec::load_from_file(&spec_path).expect("mobile_core.json should load cleanly")
}

pub(crate) fn obj_str<'a>(val: &'a JsonValue, key: &str) -> &'a str {
    val.as_object()
        .and_then(|o| o.get(key))
        .and_then(JsonValue::as_str)
        .unwrap_or("")
}

pub(crate) fn obj_i64(val: &JsonValue, key: &str) -> Option<i64> {
    val.as_object()
        .and_then(|o| o.get(key))
        .and_then(JsonValue::as_i64)
}

pub(crate) fn obj_bool(val: &JsonValue, key: &str) -> Option<bool> {
    val.as_object()
        .and_then(|o| o.get(key))
        .and_then(JsonValue::as_bool)
}

pub(crate) fn obj_str_array(val: &JsonValue, key: &str) -> Vec<String> {
    val.as_object()
        .and_then(|o| o.get(key))
        .and_then(JsonValue::as_array)
        .map(|arr| {
            arr.iter()
                .filter_map(JsonValue::as_str)
                .map(str::to_string)
                .collect()
        })
        .unwrap_or_default()
}

pub(crate) fn collect_all_fixture_files(root: &Path, dir: &Path, out: &mut HashSet<String>) {
    let entries = fs::read_dir(dir).expect("read fixture dir");
    for entry in entries {
        let entry = entry.expect("dir entry");
        let path = entry.path();
        if path.is_dir() {
            collect_all_fixture_files(root, &path, out);
        } else if path.is_file() {
            let rel = path
                .strip_prefix(root)
                .expect("strip conformance root")
                .to_string_lossy()
                .replace('\\', "/");
            out.insert(rel);
        }
    }
}

pub(crate) fn cases_for_category<'a>(manifest: &'a JsonValue, category: &str) -> Vec<&'a JsonValue> {
    let cases = manifest
        .as_object()
        .and_then(|o| o.get("cases"))
        .and_then(JsonValue::as_array)
        .expect("manifest.cases must be an array");
    cases
        .iter()
        .filter(|c| obj_str(c, "category") == category)
        .filter(|c| matches!(obj_str(c, "capability"), "shared" | "mobile"))
        .collect()
}
