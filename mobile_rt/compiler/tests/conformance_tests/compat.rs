//! Easy standard compatibility, widget alias normalization, and project template conformance tests.

use std::fs;
use std::path::Path;

use openeasy_mobilec::json::{parse_json, JsonValue};
use openeasy_mobilec::project::{EasyMobileProject, LanguageEdition, CANONICAL_STANDARD};
use openeasy_mobilec::span::Target;
use openeasy_mobilec::ui_ez::parse_ui_ez_for_target;
use openeasy_mobilec::{compile_input, compile_source, parse_for_target, ResolvedInput};

use crate::{load_real_mobile_spec, obj_str};

#[test]
fn conformance_manifest_standard_easy_and_legacy_e26_compat() {
    let easy_json = r#"
    {
      "standard": "easy",
      "name": "统一标准工程",
      "target": "MobileApp",
      "entry": { "source": "src/主程序.ez" }
    }
    "#;
    let p_easy = EasyMobileProject::parse_jsonc(easy_json, Path::new("app/App.eproj"))
        .expect("parse standard=easy");
    assert_eq!(p_easy.standard, CANONICAL_STANDARD);
    assert_eq!(p_easy.edition, LanguageEdition::Easy26);

    let e27_json = r#"
    {
      "standard": "easy",
      "edition": "e27",
      "name": "未来标准工程",
      "target": "HarmonyApp",
      "entry": { "source": "src/主程序.ez" }
    }
    "#;
    let p_e27 = EasyMobileProject::parse_jsonc(e27_json, Path::new("app/App27.eproj"))
        .expect("parse edition=e27");
    assert_eq!(p_e27.standard, "easy");
    assert_eq!(p_e27.edition, LanguageEdition::Easy27);
    let written = p_e27.to_eproj_json();
    assert!(written.contains("\"standard\": \"easy\""));
    assert!(written.contains("\"edition\": \"e27\""));

    let legacy_json = r#"
    {
      "standard": "e26",
      "name": "历史工程",
      "target": "AndroidApp",
      "entry": { "source": "src/主程序.ez" }
    }
    "#;
    let p_legacy = EasyMobileProject::parse_jsonc(legacy_json, Path::new("app/Legacy.eproj"))
        .expect("silently accept legacy standard=e26");
    assert_eq!(p_legacy.standard, "easy");
    assert_eq!(p_legacy.edition, LanguageEdition::Easy26);
    let inspect = parse_json(&p_legacy.to_inspect_json()).expect("valid inspect json");
    let obj = inspect.as_object().expect("inspect obj");
    assert_eq!(obj.get("standard").and_then(JsonValue::as_str), Some("easy"));
    assert_eq!(obj.get("edition").and_then(JsonValue::as_str), Some("e26"));

    assert!(EasyMobileProject::parse_jsonc(
        r#"{ "standard": "e99", "entry": { "source": "a.ez" } }"#,
        Path::new("bad.eproj")
    )
    .is_err());
    assert!(EasyMobileProject::parse_jsonc(
        r#"{ "standard": "easy", "edition": "e99", "entry": { "source": "a.ez" } }"#,
        Path::new("bad.eproj")
    )
    .is_err());
}

#[test]
fn conformance_frosted_card_plain_name_and_legacy_liquid_glass_compat() {
    let spec = load_real_mobile_spec();

    // 1. Plain canonical `毛玻璃卡片` and plain alias `半透明卡片` vs legacy card alias in inline @页面
    let legacy_card_full = ["液", "态", "玻", "璃", "卡", "片"].concat();
    let legacy_card_short = ["液", "态", "玻", "璃"].concat();
    let legacy_emit_sym = format!("E{legacy_card_full}");
    let plain_inline = r#"
.版本 2
.移动程序 卡片测试, com.openeasy.test.card
@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        毛玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
            文本 (内容 ＝ “毛玻璃内容”, 样式 ＝ “正文”)
        结束毛玻璃卡片
        半透明卡片 (圆角 ＝ 20, 内边距 ＝ 12)
            文本 (内容 ＝ “半透明内容”, 样式 ＝ “说明”)
        结束半透明卡片
    结束滚动区域
@结束页面
"#;
    let legacy_inline = plain_inline
        .replace("毛玻璃卡片", &legacy_card_full)
        .replace("半透明卡片", &legacy_card_short);

    let prog_plain = parse_for_target(plain_inline, Target::Android).expect("parse plain inline");
    let prog_legacy =
        parse_for_target(&legacy_inline, Target::Android).expect("parse legacy inline");
    assert_eq!(prog_plain.format_ast(), prog_legacy.format_ast());
    assert!(prog_plain.format_ast().contains("毛玻璃卡片"));
    assert!(!prog_plain.format_ast().contains(&legacy_card_full));

    for target in [Target::Android, Target::Harmony] {
        let out_plain =
            compile_source(plain_inline, target, &spec, "card.ez").expect("compile plain");
        let out_legacy =
            compile_source(&legacy_inline, target, &spec, "card.ez").expect("compile legacy");
        assert_eq!(
            out_plain, out_legacy,
            "plain and legacy card widgets must produce identical {target:?} code"
        );
        assert!(
            out_plain.contains("E毛玻璃卡片"),
            "default {target:?} emission must use E毛玻璃卡片:\n{out_plain}"
        );
        assert!(
            !out_plain.contains(&legacy_emit_sym),
            "default {target:?} emission must not emit legacy {legacy_emit_sym}:\n{out_plain}"
        );
    }

    // 2. Canonical *.ui.ez with plain names & legacy aliases
    let ui_plain = r#"
@后端: mobile
@使用: openeasy_mobile_ui

页面 主页面 {
    滚动区域 主容器 {
        内边距: 16
        毛玻璃卡片 卡片一 {
            圆角: 24
            内边距: 16
            文本 内容一 { 内容: "A", 样式: "正文" }
        }
        半透明卡片 卡片二 {
            圆角: 20
            内边距: 12
            文本 内容二 { 内容: "B", 样式: "说明" }
        }
    }
    底部悬浮导航栏 导航栏 {
        当前索引: 0
        项目: "首页|设置"
    }
    底部毛玻璃弹窗 抽屉 {
        显示: 假
        标题: "更多"
        文本 项 { 内容: "项", 样式: "正文" }
    }
}
"#;
    let ui_legacy = ui_plain
        .replace("毛玻璃卡片", &legacy_card_full)
        .replace("半透明卡片", &legacy_card_short)
        .replace("底部悬浮导航栏", "底部悬浮玻璃导航栏")
        .replace("底部毛玻璃弹窗", "底部玻璃弹窗");

    for target in [Target::Android, Target::Harmony] {
        let doc_p = parse_ui_ez_for_target(ui_plain, target).expect("parse plain ui.ez");
        let doc_l = parse_ui_ez_for_target(ui_legacy.as_str(), target).expect("parse legacy ui.ez");
        assert_eq!(doc_p.pages[0].children.len(), doc_l.pages[0].children.len());
        let root_children_p = &doc_p.pages[0].children[0].children;
        let root_children_l = &doc_l.pages[0].children[0].children;
        assert_eq!(root_children_p[0].widget, "毛玻璃卡片");
        assert_eq!(root_children_p[1].widget, "毛玻璃卡片");
        assert_eq!(root_children_l[0].widget, "毛玻璃卡片");
        assert_eq!(root_children_l[1].widget, "毛玻璃卡片");
    }
}

#[test]
fn conformance_project_templates_json_uses_easy_standard_and_compiles() {
    let spec = load_real_mobile_spec();
    let tpl_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/project_templates.json");
    let raw = fs::read_to_string(&tpl_path).expect("read project_templates.json");
    let root = parse_json(&raw).expect("parse project_templates.json");
    let root_obj = root.as_object().expect("templates root object");

    assert_eq!(
        root_obj.get("standard").and_then(JsonValue::as_str),
        Some("easy")
    );
    assert_eq!(
        root_obj.get("edition").and_then(JsonValue::as_str),
        Some("e26")
    );

    let templates = root_obj
        .get("templates")
        .and_then(JsonValue::as_array)
        .expect("templates array");
    assert_eq!(templates.len(), 3, "expected 3 mobile project templates");

    let tmp_base = Path::new(env!("CARGO_MANIFEST_DIR")).join("target/templates_conformance_tmp");
    let _ = fs::remove_dir_all(&tmp_base);

    for tpl in templates {
        let id = obj_str(tpl, "id");
        let target = obj_str(tpl, "target");
        let skel = tpl
            .as_object()
            .and_then(|o| o.get("eprojSkeleton"))
            .and_then(JsonValue::as_object)
            .expect("eprojSkeleton object");
        assert_eq!(
            skel.get("standard").and_then(JsonValue::as_str),
            Some("easy"),
            "template {id} eprojSkeleton must use standard=easy"
        );

        let proj_dir = tmp_base.join(id);
        fs::create_dir_all(&proj_dir).expect("create template dir");

        let files = tpl
            .as_object()
            .and_then(|o| o.get("files"))
            .and_then(JsonValue::as_array)
            .expect("template files array");
        let mut eproj_file = None;
        for f in files {
            let rel_path = obj_str(f, "path")
                .replace("{{projectName}}", "模板示例")
                .replace("{{packageName}}", "com.openeasy.template.demo");
            let content = obj_str(f, "content")
                .replace("{{projectName}}", "模板示例")
                .replace("{{packageName}}", "com.openeasy.template.demo");
            let full_path = proj_dir.join(&rel_path);
            if let Some(parent) = full_path.parent() {
                fs::create_dir_all(parent).expect("create template parent dir");
            }
            fs::write(&full_path, &content).expect("write template file");
            if rel_path.ends_with(".eproj") {
                eproj_file = Some(full_path);
            }
        }

        let eproj_path = eproj_file.expect("template must contain an .eproj file");
        let parsed =
            EasyMobileProject::load_from_file(&eproj_path).expect("template .eproj must load");
        assert_eq!(parsed.standard, "easy");

        let resolved = ResolvedInput::load(&eproj_path).expect("resolve template project");
        let targets: Vec<Target> = match target {
            "AndroidApp" => vec![Target::Android],
            "HarmonyApp" => vec![Target::Harmony],
            "MobileApp" => vec![Target::Android, Target::Harmony],
            other => panic!("unexpected template target '{other}'"),
        };
        for t in targets {
            let code = compile_input(&resolved, t, &spec)
                .unwrap_or_else(|errs| panic!("template {id} failed compile for {t:?}: {errs:?}"));
            match t {
                Target::Android => {
                    assert!(code.contains("package com.openeasy.template.demo"));
                    assert!(!code.contains("Color(0x"));
                }
                Target::Harmony => {
                    assert!(code.contains("@openeasy/mobile-rt"));
                    assert!(!code.contains("'#"));
                }
            }
        }
    }

    let _ = fs::remove_dir_all(&tmp_base);
}
