//! Integration tests for multi-file `*.eproj` `sourceDir` discovery, cross-file
//! duplicate diagnostics, external binding merging, and experimental target metadata.

mod common;

use std::fs;
use std::path::Path;
use std::process::Command;

use openeasy_mobilec::json::{parse_json, JsonValue};
use openeasy_mobilec::project::{EasyMobileProject, ProjectTarget};
use openeasy_mobilec::span::Target;
use openeasy_mobilec::{check_input, compile_input, ResolvedInput};

use common::{assert_strict_arkts_hygiene, load_real_spec, temp_test_dir};

#[test]
fn multifile_eproj_discovers_and_merges_extra_ez_and_ui_ez_deterministically() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("multifile_ok");
    fs::create_dir_all(tmp.join("src/helpers")).expect("mkdir helpers");
    fs::create_dir_all(tmp.join("src/pages")).expect("mkdir pages");

    let eproj = r#"{
      "standard": "easy",
      "name": "多模块多页应用",
      "version": "1.0.0.0",
      "target": "MobileApp",
      "packageName": "com.openeasy.mobile.multifile",
      "sourceDir": "src",
      "entry": {
        "source": "src/主页面.win.ez",
        "ui": "src/主页面.ui.ez"
      }
    }"#;
    let eproj_path = tmp.join("多模块多页应用.eproj");
    fs::write(&eproj_path, eproj).expect("write eproj");

    fs::write(
        tmp.join("src/主页面.win.ez"),
        r#"
.版本 2
@状态 标题文案, 文本型, “首页”
.子程序 前往详情
    刷新详情文案 ()
    进入页面 (“详情页”)
"#,
    )
    .expect("write entry source");

    fs::write(
        tmp.join("src/主页面.ui.ez"),
        r#"
@后端: mobile
页面 主页面 {
    滚动区域 内容区 {
        文本 首页标题 { 内容: 标题文案, 样式: "标题" }
        主操作按钮 跳转按钮 { 文字: "查看详情", 点击: 前往详情 }
    }
}
"#,
    )
    .expect("write entry ui");

    fs::write(
        tmp.join("src/helpers/业务辅助.ez"),
        r#"
.版本 2
.程序集 辅助模块
.引用支持库 openeasy_mobile_core
@状态 详情文案, 文本型, “初始详情”
.子程序 刷新详情文案
    详情文案 ＝ “来自辅助模块的详情”
"#,
    )
    .expect("write helper ez");

    fs::write(
        tmp.join("src/pages/详情页.ui.ez"),
        r#"
@后端: mobile
页面 详情页 {
    滚动区域 详情滚动区 {
        文本 详情内容 { 内容: 详情文案, 样式: "正文" }
        胶囊标签 返回按钮 { 文字: "返回", 点击: 返回上页 }
    }
}
"#,
    )
    .expect("write detail ui");

    let resolved = ResolvedInput::load(&eproj_path).expect("load multifile eproj");
    assert_eq!(resolved.extra_sources.len(), 1);
    assert_eq!(resolved.extra_uis.len(), 1);

    let kt = compile_input(&resolved, Target::Android, &spec).expect("compile multifile kt");
    assert!(kt.contains("var 标题文案 by mutableStateOf(\"首页\")"));
    assert!(kt.contains("var 详情文案 by mutableStateOf(\"初始详情\")"));
    assert!(kt.contains("fun 刷新详情文案()"));
    assert!(kt.contains("val 页面栈 = mutableStateListOf(\"主页面\")"));
    assert!(kt.contains("\"主页面\" -> {"));
    assert!(kt.contains("\"详情页\" -> {"));

    let ets = compile_input(&resolved, Target::Harmony, &spec).expect("compile multifile ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 详情文案: string = '初始详情';"));
    assert!(ets.contains("private 刷新详情文案(): void"));
    assert!(ets.contains("if (this.取当前页面() === '主页面') {"));
    assert!(ets.contains("} else if (this.取当前页面() === '详情页') {"));

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn multifile_eproj_skips_hidden_directories_easy_git_and_openeasy_backup() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("multifile_hidden");
    fs::create_dir_all(tmp.join("src/.easy")).expect("mkdir .easy");
    fs::create_dir_all(tmp.join("src/.git")).expect("mkdir .git");
    fs::create_dir_all(tmp.join("src/.openeasy_backup")).expect("mkdir .openeasy_backup");

    let eproj_path = tmp.join("HiddenSkip.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "easy",
          "name": "忽略隐藏目录",
          "target": "MobileApp",
          "sourceDir": "src",
          "entry": { "source": "src/主程序.ez" }
        }"#,
    )
    .expect("write eproj");

    fs::write(
        tmp.join("src/主程序.ez"),
        ".版本 2\n@状态 计数, 整数型, 1\n@页面 主页面\n文本 (内容 ＝ 到文本 (计数))\n@结束页面\n",
    )
    .expect("write main");

    // Deliberately malformed / duplicate files inside hidden dirs MUST be skipped
    fs::write(tmp.join("src/.easy/broken.ez"), "@@@ SYNTAX GARBAGE @@@").expect("write .easy");
    fs::write(tmp.join("src/.git/conflict.ui.ez"), "@后端: win32\n窗口 X {").expect("write .git");
    fs::write(
        tmp.join("src/.openeasy_backup/主程序.ez"),
        ".版本 2\n@状态 计数, 整数型, 999\n",
    )
    .expect("write backup");

    let resolved = ResolvedInput::load(&eproj_path).expect("load skipping hidden");
    assert!(resolved.extra_sources.is_empty());
    assert!(resolved.extra_uis.is_empty());
    assert!(check_input(&resolved, Target::Android, &spec).is_ok());
    assert!(check_input(&resolved, Target::Harmony, &spec).is_ok());

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn multifile_eproj_reports_cross_file_duplicate_state_subroutine_and_page() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("multifile_dups");
    fs::create_dir_all(tmp.join("src")).expect("mkdir src");

    let eproj_path = tmp.join("DupCheck.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "easy",
          "name": "重名检测",
          "target": "MobileApp",
          "sourceDir": "src",
          "entry": {
            "source": "src/主页面.win.ez",
            "ui": "src/主页面.ui.ez"
          }
        }"#,
    )
    .expect("write eproj");

    fs::write(
        tmp.join("src/主页面.win.ez"),
        ".版本 2\n@状态 计数, 整数型, 0\n.子程序 刷新\n    计数 ＝ 1\n",
    )
    .expect("write entry");
    fs::write(
        tmp.join("src/主页面.ui.ez"),
        "@后端: mobile\n页面 主页面 {\n    文本 标 { 内容: \"A\" }\n}\n",
    )
    .expect("write entry ui");

    fs::write(
        tmp.join("src/冲突模块.ez"),
        ".版本 2\n@状态 计数, 整数型, 2\n.子程序 刷新\n    计数 ＝ 3\n",
    )
    .expect("write dup module");
    fs::write(
        tmp.join("src/冲突页面.ui.ez"),
        "@后端: mobile\n页面 主页面 {\n    文本 标 { 内容: \"B\" }\n}\n",
    )
    .expect("write dup ui");

    let resolved = ResolvedInput::load(&eproj_path).expect("load dup eproj");
    let report = check_input(&resolved, Target::Android, &spec).unwrap_err();
    assert_eq!(report.diagnostics.len(), 3);
    let rendered = report.render_all();
    assert!(rendered.contains("重复定义的状态变量 '计数'"));
    assert!(rendered.contains("重复定义的子程序 '刷新'"));
    assert!(rendered.contains("重复定义的页面 '主页面'"));
    assert!(rendered.contains("冲突模块.ez"));
    assert!(rendered.contains("冲突页面.ui.ez"));

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn multifile_eproj_merges_external_binding_declared_in_extra_module() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("multifile_ebind");
    fs::create_dir_all(tmp.join("src/net")).expect("mkdir src/net");
    fs::create_dir_all(tmp.join("bindings")).expect("mkdir bindings");

    fs::write(
        tmp.join("bindings/math_ext.ebind.json"),
        r#"{
          "schemaVersion": "1.0",
          "name": "math_ext",
          "packageName": "com.vendor.mathext",
          "platform": "android",
          "classes": [{
            "name": "Calc",
            "qualifiedName": "com.vendor.mathext.Calc",
            "kind": "class",
            "methods": [{
              "name": "doubleIt",
              "isStatic": true,
              "isConstructor": false,
              "isAsync": false,
              "params": [{ "name": "x", "type": "整数型", "canonicalType": "int" }],
              "returnType": "整数型",
              "canonicalReturnType": "int"
            }]
          }]
        }"#,
    )
    .expect("write ebind");

    let eproj_path = tmp.join("ExtraBind.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "easy",
          "name": "扩展绑定测试",
          "target": "MobileApp",
          "sourceDir": "src",
          "entry": { "source": "src/主程序.ez" }
        }"#,
    )
    .expect("write eproj");

    fs::write(
        tmp.join("src/主程序.ez"),
        ".版本 2\n@状态 结果, 整数型, 0\n.子程序 初始化\n    结果 ＝ 算双倍 (21)\n@页面 主页面\n    文本 (内容 ＝ 到文本 (结果))\n@结束页面\n",
    )
    .expect("write main");

    fs::write(
        tmp.join("src/net/计算扩展.ez"),
        r#"
.版本 2
.引用外部库 扩展数学, "../../bindings/math_ext.ebind.json"
.子程序 算双倍, 整数型
    .参数 值, 整数型
#如果 平台 ＝ 安卓
    返回 (扩展数学.Calc.doubleIt (值))
#否则
    返回 (值 * 2)
#结束如果
"#,
    )
    .expect("write extra");

    let resolved = ResolvedInput::load(&eproj_path).expect("load extra bind");
    let kt = compile_input(&resolved, Target::Android, &spec).expect("compile kt");
    assert!(kt.contains("MathExtThinBinding.Calc.doubleIt(值)"));
    let ets = compile_input(&resolved, Target::Harmony, &spec).expect("compile ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("return 值 * 2;"));

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn multifile_eproj_discovery_order_is_deterministic_across_nested_dirs() {
    let tmp = temp_test_dir("multifile_order");
    fs::create_dir_all(tmp.join("src/b")).expect("mkdir b");
    fs::create_dir_all(tmp.join("src/a")).expect("mkdir a");

    let eproj_path = tmp.join("Order.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "easy",
          "name": "排序测试",
          "target": "MobileApp",
          "sourceDir": "src",
          "entry": { "source": "src/main.ez" }
        }"#,
    )
    .expect("write eproj");

    fs::write(tmp.join("src/main.ez"), ".版本 2\n").expect("write main");
    fs::write(tmp.join("src/b/z.ez"), ".版本 2\n").expect("write z");
    fs::write(tmp.join("src/a/first.ez"), ".版本 2\n").expect("write first");
    fs::write(tmp.join("src/a/second.win.ez"), ".版本 2\n").expect("write second");
    fs::write(tmp.join("src/b/page2.ui.ez"), "@后端: mobile\n").expect("write p2");
    fs::write(tmp.join("src/a/page1.ui.ez"), "@后端: mobile\n").expect("write p1");

    let proj = EasyMobileProject::load_from_file(&eproj_path).expect("load eproj");
    let disc = proj.discover_additional_files().expect("discover");
    let src_names: Vec<String> = disc
        .extra_sources
        .iter()
        .map(|p| p.file_name().unwrap().to_string_lossy().into_owned())
        .collect();
    let ui_names: Vec<String> = disc
        .extra_uis
        .iter()
        .map(|p| p.file_name().unwrap().to_string_lossy().into_owned())
        .collect();
    assert_eq!(src_names, vec!["first.ez", "second.win.ez", "z.ez"]);
    assert_eq!(ui_names, vec!["page1.ui.ez", "page2.ui.ez"]);

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn inspect_json_includes_experimental_flag_and_display_target_for_all_three_targets() {
    let cases = [
        ("AndroidApp", ProjectTarget::AndroidApp, "安卓原生程序 (实验性)"),
        ("HarmonyApp", ProjectTarget::HarmonyApp, "鸿蒙原生程序 (实验性)"),
        (
            "MobileApp",
            ProjectTarget::MobileApp,
            "安卓 / 鸿蒙原生程序 (实验性)",
        ),
    ];

    for (raw_target, expected_enum, expected_display) in cases {
        let jsonc = format!(
            r#"{{
              "standard": "easy",
              "name": "实验目标演示",
              "target": "{raw_target}",
              "entry": {{ "source": "src/主程序.ez" }}
            }}"#
        );
        let proj = EasyMobileProject::parse_jsonc(&jsonc, Path::new("demo/App.eproj"))
            .expect("parse eproj");
        assert_eq!(proj.target, expected_enum);
        assert_eq!(proj.target.display_target(), expected_display);

        let inspect = proj.to_inspect_json();
        let parsed = parse_json(&inspect).expect("inspect JSON must be strict RFC 8259");
        let obj = parsed.as_object().expect("root object");
        assert_eq!(
            obj.get("experimental").and_then(JsonValue::as_bool),
            Some(true)
        );
        assert_eq!(
            obj.get("displayTarget").and_then(JsonValue::as_str),
            Some(expected_display)
        );
    }

    // Verify end-to-end via CLI binary
    let bin = env!("CARGO_BIN_EXE_openeasy-mobilec");
    let tmp = temp_test_dir("inspect_cli");
    let eproj_path = tmp.join("HarmonyOnly.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "easy",
          "name": "鸿蒙独立应用",
          "target": "HarmonyApp",
          "entry": { "source": "src/主程序.ez" }
        }"#,
    )
    .expect("write eproj");

    let output = Command::new(bin)
        .args(["inspect", eproj_path.to_str().unwrap()])
        .output()
        .expect("run inspect");
    assert!(output.status.success());
    let stdout = String::from_utf8_lossy(&output.stdout);
    let val = parse_json(&stdout).expect("cli inspect JSON");
    let obj = val.as_object().expect("obj");
    assert_eq!(
        obj.get("experimental").and_then(JsonValue::as_bool),
        Some(true)
    );
    assert_eq!(
        obj.get("displayTarget").and_then(JsonValue::as_str),
        Some("鸿蒙原生程序 (实验性)")
    );

    let _ = fs::remove_dir_all(&tmp);
}
