//! Unit tests for *.eproj manifest parsing and canonical JSON serialization.

use super::*;
use crate::json::parse_json;

#[test]
fn parses_jsonc_eproj_with_comments_trailing_commas_ui_and_inspect_json() {
    let jsonc = r#"
    {
      // legacy standard alias mobile project manifest
      "standard": "e26",
      "name": "易镜体态实验室",
      "version": "1.0.0.0",
      "target": "MobileApp", /* Android + Harmony */
      "packageName": "com.openeasy.mobile.posturelab",
      "sourceDir": "src",
      "entry": {
        "source": "src/主页面.win.ez",
        "ui": "src/主页面.ui.ez",
      },
      "externalBindings": [
        {
          "alias": "外部库",
          "manifest": "bindings/lib.ebind.json",
          "platform": "android",
        },
      ],
    }
    "#;

    let proj = EasyMobileProject::parse_jsonc(jsonc, Path::new("demo/App.eproj"))
        .expect("parse eproj");
    // Legacy `"standard": "e26"` is silently accepted and normalized to `"easy"`.
    assert_eq!(proj.standard, "easy");
    assert_eq!(proj.edition, LanguageEdition::Easy26);
    assert_eq!(proj.name, "易镜体态实验室");
    assert_eq!(proj.target, ProjectTarget::MobileApp);
    assert_eq!(proj.package_name, "com.openeasy.mobile.posturelab");
    assert_eq!(proj.entry_source_raw, "src/主页面.win.ez");
    assert_eq!(proj.entry_ui_raw.as_deref(), Some("src/主页面.ui.ez"));
    assert_eq!(proj.external_bindings.len(), 1);
    assert_eq!(proj.external_bindings[0].alias, "外部库");
    assert_eq!(proj.external_bindings[0].platform, Some(Target::Android));

    let inspect = proj.to_inspect_json();
    let parsed = parse_json(&inspect).expect("inspect JSON must be strict RFC 8259");
    let obj = parsed.as_object().expect("object");
    assert_eq!(obj.get("standard").and_then(JsonValue::as_str), Some("easy"));
    assert_eq!(obj.get("edition").and_then(JsonValue::as_str), Some("e26"));
    assert_eq!(
        obj.get("name").and_then(JsonValue::as_str),
        Some("易镜体态实验室")
    );
    assert_eq!(
        obj.get("displayTarget").and_then(JsonValue::as_str),
        Some("安卓 / 鸿蒙原生程序 (实验性)")
    );
    assert_eq!(
        obj.get("experimental").and_then(JsonValue::as_bool),
        Some(true)
    );
    assert_eq!(
        obj.get("entryUi").and_then(JsonValue::as_str),
        Some("src/主页面.ui.ez")
    );
    assert_eq!(
        obj.get("externalBindingsCount").and_then(JsonValue::as_i64),
        Some(1)
    );

    let written = proj.to_eproj_json();
    let written_val = parse_json(&written).expect("written eproj JSON must be valid");
    assert_eq!(
        written_val
            .as_object()
            .and_then(|o| o.get("standard"))
            .and_then(JsonValue::as_str),
        Some("easy")
    );
}

#[test]
fn parses_canonical_easy_standard_and_optional_language_edition() {
    let jsonc = r#"{
      "standard": "easy",
      "edition": "e27",
      "name": "新一代移动工程",
      "target": "AndroidApp",
      "entry": { "source": "src/主程序.ez" }
    }"#;
    let proj = EasyMobileProject::parse_jsonc(jsonc, Path::new("app/New.eproj"))
        .expect("parse easy/e27");
    assert_eq!(proj.standard, "easy");
    assert_eq!(proj.edition, LanguageEdition::Easy27);
    assert_eq!(proj.edition.as_str(), "e27");

    let inspect = parse_json(&proj.to_inspect_json()).expect("valid inspect json");
    let obj = inspect.as_object().expect("obj");
    assert_eq!(obj.get("standard").and_then(JsonValue::as_str), Some("easy"));
    assert_eq!(obj.get("edition").and_then(JsonValue::as_str), Some("e27"));

    let written = parse_json(&proj.to_eproj_json()).expect("valid eproj json");
    let wobj = written.as_object().expect("wobj");
    assert_eq!(wobj.get("standard").and_then(JsonValue::as_str), Some("easy"));
    assert_eq!(wobj.get("edition").and_then(JsonValue::as_str), Some("e27"));

    // Omitted standard defaults to "easy" and omitted edition defaults to Easy26.
    let minimal = r#"{ "name": "极简工程", "entry": { "source": "src/main.ez" } }"#;
    let min_proj = EasyMobileProject::parse_jsonc(minimal, Path::new("min/App.eproj"))
        .expect("parse minimal");
    assert_eq!(min_proj.standard, "easy");
    assert_eq!(min_proj.edition, LanguageEdition::Easy26);

    // Case-insensitive legacy "E26" and "EASY" are accepted; unknown standard/edition rejected.
    assert_eq!(normalize_project_standard("EASY").unwrap(), "easy");
    assert_eq!(normalize_project_standard("E26").unwrap(), "easy");
    assert!(normalize_project_standard("e99").is_err());
    assert_eq!(LanguageEdition::parse("easy26").unwrap(), LanguageEdition::Easy26);
    assert_eq!(LanguageEdition::parse("EASY27").unwrap(), LanguageEdition::Easy27);
    assert!(LanguageEdition::parse("e99").is_err());
}
