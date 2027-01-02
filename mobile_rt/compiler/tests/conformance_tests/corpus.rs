//! Manifest integrity and shared/mobile corpus fixture runner tests.

use std::collections::HashSet;
use std::fs;
use std::path::Path;

use openeasy_mobilec::checker::{check_program, CoreSpec};
use openeasy_mobilec::json::JsonValue;
use openeasy_mobilec::lexer::{tokenize, TokenKind};
use openeasy_mobilec::parse_for_target;
use openeasy_mobilec::preprocess::preprocess;
use openeasy_mobilec::project::LanguageEdition;
use openeasy_mobilec::span::Target;
use openeasy_mobilec::ui_ez::parse_ui_ez_for_target;

use crate::{
    cases_for_category, collect_all_fixture_files, load_manifest, load_real_mobile_spec, obj_bool,
    obj_i64, obj_str, obj_str_array,
};

#[test]
fn manifest_integrity_and_no_orphan_fixtures() {
    let (dir, manifest) = load_manifest();
    let root_obj = manifest.as_object().expect("manifest root must be object");
    assert_eq!(
        root_obj.get("schema_version").and_then(JsonValue::as_i64),
        Some(1)
    );
    let standard = root_obj
        .get("standard")
        .and_then(JsonValue::as_str)
        .unwrap_or("");
    assert!(
        matches!(standard, "easy" | "e26"),
        "manifest standard must be 'easy' (or legacy 'e26'), got '{standard}'"
    );
    if let Some(edition) = root_obj.get("edition").and_then(JsonValue::as_str) {
        LanguageEdition::parse(edition).unwrap_or_else(|e| {
            panic!("manifest edition '{edition}' must be a supported LanguageEdition: {e}")
        });
    }

    let cases = root_obj
        .get("cases")
        .and_then(JsonValue::as_array)
        .expect("cases array");
    assert!(!cases.is_empty(), "manifest must list conformance cases");

    let mut seen_ids = HashSet::new();
    let mut referenced_files = HashSet::new();

    for c in cases {
        let id = obj_str(c, "id");
        let rel_file = obj_str(c, "file");
        let cap = obj_str(c, "capability");
        let expect = obj_str(c, "expect");

        assert!(!id.is_empty(), "case id must not be empty");
        assert!(seen_ids.insert(id.to_string()), "duplicate case id: {id}");
        assert!(
            matches!(cap, "shared" | "desktop" | "mobile"),
            "invalid capability '{cap}' on case '{id}'"
        );
        assert!(
            matches!(expect, "pass" | "fail"),
            "invalid expect '{expect}' on case '{id}'"
        );

        let abs = dir.join(rel_file);
        assert!(
            abs.is_file(),
            "missing fixture file '{}' referenced by case '{id}'",
            abs.display()
        );
        referenced_files.insert(rel_file.to_string());
    }

    let mut disk_files = HashSet::new();
    collect_all_fixture_files(&dir, &dir.join("cases"), &mut disk_files);
    assert_eq!(
        disk_files,
        referenced_files,
        "orphan or unreferenced fixture files detected under {}/cases/",
        dir.display()
    );
}

#[test]
fn conformance_shared_and_mobile_lexer_cases() {
    let (dir, manifest) = load_manifest();
    let cases = cases_for_category(&manifest, "lexer");
    assert!(
        cases.len() >= 5,
        "expected >= 5 shared/mobile lexer conformance cases, got {}",
        cases.len()
    );

    for c in cases {
        let id = obj_str(c, "id");
        let stage = obj_str(c, "stage");
        assert_eq!(stage, "lex", "unexpected stage '{stage}' in lexer case {id}");
        let expect_pass = obj_str(c, "expect") == "pass";
        let content = fs::read_to_string(dir.join(obj_str(c, "file")))
            .unwrap_or_else(|e| panic!("failed reading fixture for {id}: {e}"));

        let res = tokenize(&content);
        assert_eq!(
            res.is_ok(),
            expect_pass,
            "lexer case '{id}' mismatch: expected pass={expect_pass}, got {res:?}"
        );

        if let Ok(tokens) = res {
            assert!(
                matches!(tokens.last().map(|t| &t.kind), Some(TokenKind::Eof)),
                "lexer case '{id}' must terminate with Eof"
            );
            for expected_str in obj_str_array(c, "expected_strings") {
                let found = tokens
                    .iter()
                    .any(|t| matches!(&t.kind, TokenKind::Str(s) if s == &expected_str));
                assert!(
                    found,
                    "lexer case '{id}' missing decoded string literal {expected_str:?}"
                );
            }
            for expected_ident in obj_str_array(c, "expected_idents") {
                let found = tokens
                    .iter()
                    .any(|t| matches!(&t.kind, TokenKind::Ident(s) if s == &expected_ident));
                assert!(
                    found,
                    "lexer case '{id}' missing identifier {expected_ident:?}"
                );
            }
        }
    }
}

fn run_decl_or_parse_case(dir: &Path, c: &JsonValue, spec: &CoreSpec) {
    let id = obj_str(c, "id");
    let stage = obj_str(c, "stage");
    assert!(
        matches!(stage, "parse" | "decl"),
        "mobile frontend expects stage=parse|decl for declarations case {id}, got '{stage}'"
    );
    let expect_pass = obj_str(c, "expect") == "pass";
    let expected_err_code = obj_str(c, "expected_error_code");
    let content = fs::read_to_string(dir.join(obj_str(c, "file")))
        .unwrap_or_else(|e| panic!("failed reading fixture for {id}: {e}"));

    for target in [Target::Android, Target::Harmony] {
        let parsed = parse_for_target(&content, target);
        if stage == "parse" {
            assert_eq!(
                parsed.is_ok(),
                expect_pass,
                "parse case '{id}' ({target:?}) mismatch: expected pass={expect_pass}, got {parsed:?}"
            );
            continue;
        }

        let (ok, diags, prog_opt) = match parsed {
            Ok(prog) => {
                let errs = check_program(&prog, target, spec);
                (errs.is_empty(), errs, Some(prog))
            }
            Err(errs) => (false, errs, None),
        };
        assert_eq!(
            ok, expect_pass,
            "decl case '{id}' ({target:?}) mismatch: expected pass={expect_pass}, diags={diags:?}"
        );
        if expect_pass {
            let prog = prog_opt.expect("parsed program");
            if let Some(exp) = obj_i64(c, "expected_globals") {
                assert_eq!(
                    prog.globals.len() as i64,
                    exp,
                    "decl case '{id}' expected_globals mismatch"
                );
            }
            if let Some(exp) = obj_i64(c, "expected_datatypes") {
                assert_eq!(
                    prog.data_types.len() as i64,
                    exp,
                    "decl case '{id}' expected_datatypes mismatch"
                );
            }
            if let Some(exp) = obj_i64(c, "expected_handlers") {
                assert_eq!(
                    prog.subroutines.len() as i64,
                    exp,
                    "decl case '{id}' expected_handlers mismatch"
                );
            }
            if let Some(exp) = obj_i64(c, "expected_constants") {
                assert_eq!(
                    prog.constants.len() as i64,
                    exp,
                    "decl case '{id}' expected_constants mismatch"
                );
            }
            if let Some(exp) = obj_i64(c, "expected_attrs") {
                assert_eq!(
                    prog.total_attribute_count() as i64,
                    exp,
                    "decl case '{id}' expected_attrs mismatch"
                );
            }
        } else if !expected_err_code.is_empty() {
            let has_code = diags
                .iter()
                .any(|d| d.code.as_deref() == Some(expected_err_code));
            assert!(
                has_code,
                "decl case '{id}' expected error code '{expected_err_code}', got: {diags:?}"
            );
        }
    }
}

fn wrap_stmt_conformance_snippet(snippet: &str, handler_is_fallible: bool) -> String {
    let mut wrapped = String::from(
        ".版本 2\n\
.程序集 一致性语句测试\n\
.全局变量 甲, 整数型\n\
.全局变量 乙, 整数型\n\
.全局变量 结果, 整数型\n\
.全局变量 计数, 整数型\n\
.全局变量 载荷, JSON\n\
\n\
.子程序 易错查询, 整数型\n\
    .属性 可错误, 真\n\
    .参数 编号, 整数型\n\
    返回 (编号)\n\
\n\
.子程序 记录日志\n\
    .参数 内容, 文本型\n\
\n\
.子程序 _一致性语句入口\n",
    );
    if handler_is_fallible {
        wrapped.push_str("    .属性 可错误, 真\n");
    }
    for line in snippet.lines() {
        wrapped.push_str("    ");
        wrapped.push_str(line);
        wrapped.push('\n');
    }
    wrapped
}

fn run_modern_cond_or_stmt_case(dir: &Path, c: &JsonValue, spec: &CoreSpec) {
    let id = obj_str(c, "id");
    let stage = obj_str(c, "stage");
    let expect_pass = obj_str(c, "expect") == "pass";
    let content = fs::read_to_string(dir.join(obj_str(c, "file")))
        .unwrap_or_else(|e| panic!("failed reading fixture for {id}: {e}"));

    if stage == "stmt" {
        let fallible = obj_bool(c, "handler_is_fallible").unwrap_or(false);
        let wrapped = wrap_stmt_conformance_snippet(&content, fallible);
        for target in [Target::Android, Target::Harmony] {
            let (ok, diags) = match parse_for_target(&wrapped, target) {
                Ok(prog) => {
                    let errs = check_program(&prog, target, spec);
                    (errs.is_empty(), errs)
                }
                Err(errs) => (false, errs),
            };
            assert_eq!(
                ok, expect_pass,
                "stmt case '{id}' ({target:?}) mismatch: expected pass={expect_pass}, diags={diags:?}"
            );
        }
        return;
    }

    assert_eq!(
        stage, "cond",
        "mobile frontend expects stage=cond|stmt for modern case {id}, got '{stage}'"
    );
    let orig_line_count = content.split('\n').count();
    let res_android = preprocess(&content, Target::Android);
    let res_harmony = preprocess(&content, Target::Harmony);
    let ok = res_android.is_ok() && res_harmony.is_ok();
    assert_eq!(
        ok, expect_pass,
        "cond case '{id}' mismatch: expected pass={expect_pass}, android={res_android:?}, harmony={res_harmony:?}"
    );

    if expect_pass {
        let out_a = res_android.expect("android preprocess ok");
        let out_h = res_harmony.expect("harmony preprocess ok");
        assert_eq!(
            out_a.split('\n').count(),
            orig_line_count,
            "cond case '{id}' must preserve line count on Android"
        );
        assert_eq!(
            out_h.split('\n').count(),
            orig_line_count,
            "cond case '{id}' must preserve line count on Harmony"
        );
        for line in obj_str_array(c, "expected_active_android") {
            assert!(
                out_a.lines().any(|l| l.trim() == line),
                "cond case '{id}' missing active Android line: {line}"
            );
        }
        for line in obj_str_array(c, "expected_active_non_android") {
            assert!(
                out_h.lines().any(|l| l.trim() == line),
                "cond case '{id}' missing active Harmony line: {line}"
            );
        }
    }
}

#[test]
fn conformance_shared_and_mobile_declaration_and_parse_cases() {
    let (dir, manifest) = load_manifest();
    let spec = load_real_mobile_spec();
    let cases = cases_for_category(&manifest, "declarations");
    assert!(
        cases.len() >= 5,
        "expected >= 5 shared/mobile declaration/parse cases, got {}",
        cases.len()
    );

    for c in cases {
        run_decl_or_parse_case(&dir, c, &spec);
    }
}

#[test]
fn conformance_shared_and_mobile_modern_cond_cases() {
    let (dir, manifest) = load_manifest();
    let spec = load_real_mobile_spec();
    let cases = cases_for_category(&manifest, "modern");
    assert!(
        cases.len() >= 5,
        "expected >= 5 shared/mobile modern cases, got {}",
        cases.len()
    );

    for c in cases {
        run_modern_cond_or_stmt_case(&dir, c, &spec);
    }
}

#[test]
fn conformance_promotable_desktop_cases_pass_on_mobile_frontend() {
    let (dir, manifest) = load_manifest();
    let spec = load_real_mobile_spec();
    let all_cases = manifest
        .as_object()
        .and_then(|o| o.get("cases"))
        .and_then(JsonValue::as_array)
        .expect("manifest.cases");

    let promotable_ids = [
        "modern_desktop_cond_desktop_macros",
        "decl_desktop_globals",
        "decl_desktop_datatypes",
        "decl_desktop_assembly_and_class",
        "decl_desktop_unknown_type",
        "decl_desktop_duplicate_datatype",
        "decl_desktop_duplicate_member",
        "modern_desktop_try_catch_and_return_error",
        "modern_desktop_try_missing_catch",
        "modern_desktop_return_error_outside_fallible",
    ];

    for target_id in promotable_ids {
        let c = all_cases
            .iter()
            .find(|item| obj_str(item, "id") == target_id)
            .unwrap_or_else(|| panic!("missing promotable case '{target_id}' in manifest.json"));
        match obj_str(c, "category") {
            "declarations" => run_decl_or_parse_case(&dir, c, &spec),
            "modern" => run_modern_cond_or_stmt_case(&dir, c, &spec),
            other => panic!("unexpected category '{other}' on promotable case '{target_id}'"),
        }
    }
}

#[test]
fn conformance_shared_and_mobile_ui_dsl_cases() {
    let (dir, manifest) = load_manifest();
    let cases = cases_for_category(&manifest, "ui_dsl");
    assert!(
        cases.len() >= 7,
        "expected >= 7 shared/mobile ui_dsl cases, got {}",
        cases.len()
    );

    for c in cases {
        let id = obj_str(c, "id");
        let stage = obj_str(c, "stage");
        assert_eq!(
            stage, "ui_dsl",
            "unexpected stage '{stage}' in ui_dsl case {id}"
        );
        let expect_pass = obj_str(c, "expect") == "pass";
        let content = fs::read_to_string(dir.join(obj_str(c, "file")))
            .unwrap_or_else(|e| panic!("failed reading fixture for {id}: {e}"));

        for target in [Target::Android, Target::Harmony] {
            let res = parse_ui_ez_for_target(&content, target);
            assert_eq!(
                res.is_ok(),
                expect_pass,
                "ui_dsl case '{id}' ({target:?}) mismatch: expected pass={expect_pass}, got {res:?}"
            );
            if let Ok(doc) = res {
                assert!(
                    !doc.pages.is_empty(),
                    "passing ui_dsl case '{id}' must produce at least one PageDecl"
                );
            }
        }
    }
}

#[test]
fn conformance_tracks_intentional_desktop_exclusions_explicitly() {
    let (_dir, manifest) = load_manifest();
    let root_obj = manifest.as_object().expect("manifest root object");
    let exclusions = root_obj
        .get("intentional_exclusions")
        .and_then(JsonValue::as_array)
        .expect("intentional_exclusions array");
    assert!(
        exclusions.len() >= 3,
        "manifest must explicitly document intentional desktop/mobile subset exclusions"
    );

    let cases = root_obj
        .get("cases")
        .and_then(JsonValue::as_array)
        .expect("cases array");
    let shared_count = cases
        .iter()
        .filter(|c| obj_str(c, "capability") == "shared")
        .count();
    let desktop_count = cases
        .iter()
        .filter(|c| obj_str(c, "capability") == "desktop")
        .count();
    let mobile_count = cases
        .iter()
        .filter(|c| obj_str(c, "capability") == "mobile")
        .count();

    assert!(shared_count >= 28, "shared cases too small: {shared_count}");
    assert!(
        desktop_count >= 12,
        "desktop cases too small: {desktop_count}"
    );
    assert!(mobile_count >= 5, "mobile cases too small: {mobile_count}");
}
