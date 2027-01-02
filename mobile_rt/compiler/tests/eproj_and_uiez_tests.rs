//! Integration tests for Easy `*.eproj` JSONC project manifests, `inspect` CLI,
//! and paired `*.win.ez` + `*.ui.ez` dual-target compilation.

mod common;

use std::fs;
use std::path::Path;
use std::process::Command;

use openeasy_mobilec::json::{parse_json, JsonValue};
use openeasy_mobilec::span::Target;
use openeasy_mobilec::{check_input, compile_input, ResolvedInput};

use common::{contains_word, load_real_spec, temp_test_dir};

#[test]
fn easy_eproj_jsonc_and_ez_dual_compilation_and_inspect_cli() {
    let bin = env!("CARGO_BIN_EXE_openeasy-mobilec");
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    let tmp_root = temp_test_dir("easy_eproj_cli");
    fs::create_dir_all(tmp_root.join("src")).expect("create src dir");
    fs::create_dir_all(tmp_root.join("bindings")).expect("create bindings dir");

    // 1. Real openeasy-bindgen style `.ebind.json` for Android AAR
    let ebind_json = r#"{
      "schemaVersion": "1.0",
      "name": "posture_sdk",
      "packageName": "com.vendor.posture",
      "version": "2.1.0",
      "platform": "android",
      "source": "libs/posture_sdk.aar",
      "classes": [
        {
          "name": "PoseEngine",
          "qualifiedName": "com.vendor.posture.PoseEngine",
          "kind": "class",
          "methods": [
            {
              "name": "evaluatePitch",
              "isStatic": true,
              "isConstructor": false,
              "isAsync": false,
              "params": [
                { "name": "angle", "type": "双精度小数型", "canonicalType": "double", "nativeType": "D" }
              ],
              "returnType": "整数型",
              "canonicalReturnType": "int",
              "nativeReturnType": "I"
            }
          ]
        }
      ]
    }"#;
    fs::write(tmp_root.join("bindings/posture_sdk.ebind.json"), ebind_json)
        .expect("write ebind.json");

    // 2. JSONC `.eproj` with `//` comments, `/* ... */` block comments, trailing commas,
    // and legacy `"standard": "e26"` to verify silent normalization to `"standard": "easy"`.
    let eproj_jsonc = r#"
    {
      // OpenEasy unified mobile project
      "standard": "e26",
      "name": "易镜体态实验室",
      "version": "1.0.0.0",
      "target": "MobileApp", /* Android + HarmonyOS */
      "packageName": "com.openeasy.mobile.posturelab",
      "sourceDir": "src",
      "entry": {
        "source": "src/主程序.ez",
      },
      "externalBindings": [
        {
          "alias": "体态算法",
          "manifest": "bindings/posture_sdk.ebind.json",
          "platform": "android",
        },
      ],
    }
    "#;
    let eproj_path = tmp_root.join("易镜体态实验室.eproj");
    fs::write(&eproj_path, eproj_jsonc).expect("write .eproj");

    // 3. `.ez` source omitting `.移动程序` so app_name / package_name default from `.eproj`
    let ez_source = r#"
.版本 2
.引用支持库 openeasy_mobile_core

@状态 评分, 整数型, 90
@状态 摘要, 文本型, “就绪”

.子程序 初始化
.条件判断开始 (安卓)
    评分 ＝ 体态算法.PoseEngine.evaluatePitch (2.5)
    摘要 ＝ “Android AAR 直调完成”
.条件判断 (鸿蒙)
    评分 ＝ 92
    摘要 ＝ “HarmonyOS ArkUI 就绪”
.条件判断结束

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ 摘要, 样式 ＝ “标题”)
    结束滚动区域
@结束页面
"#;
    fs::write(tmp_root.join("src/主程序.ez"), ez_source).expect("write .ez");

    // Test `inspect` CLI subcommand
    let inspect_out = Command::new(bin)
        .args(["inspect", eproj_path.to_str().unwrap()])
        .output()
        .expect("run inspect");
    assert!(
        inspect_out.status.success(),
        "inspect failed: {}",
        String::from_utf8_lossy(&inspect_out.stderr)
    );
    let inspect_stdout = String::from_utf8_lossy(&inspect_out.stdout);
    let inspect_val = parse_json(&inspect_stdout).expect("inspect stdout must be valid JSON");
    let inspect_obj = inspect_val.as_object().expect("inspect root object");
    assert_eq!(
        inspect_obj.get("standard").and_then(JsonValue::as_str),
        Some("easy")
    );
    assert_eq!(
        inspect_obj.get("edition").and_then(JsonValue::as_str),
        Some("e26")
    );
    assert_eq!(
        inspect_obj.get("name").and_then(JsonValue::as_str),
        Some("易镜体态实验室")
    );
    assert_eq!(
        inspect_obj.get("target").and_then(JsonValue::as_str),
        Some("MobileApp")
    );
    assert_eq!(
        inspect_obj.get("packageName").and_then(JsonValue::as_str),
        Some("com.openeasy.mobile.posturelab")
    );
    assert_eq!(
        inspect_obj.get("entrySource").and_then(JsonValue::as_str),
        Some("src/主程序.ez")
    );
    assert_eq!(
        inspect_obj
            .get("externalBindingsCount")
            .and_then(JsonValue::as_i64),
        Some(1)
    );

    // Test `check` CLI on `.eproj` (default target from `MobileApp` -> both)
    let check_out = Command::new(bin)
        .args([
            "check",
            eproj_path.to_str().unwrap(),
            "--spec",
            spec_path.to_str().unwrap(),
        ])
        .output()
        .expect("run check on eproj");
    assert!(
        check_out.status.success(),
        "check eproj failed: {}",
        String::from_utf8_lossy(&check_out.stderr)
    );

    // Test `compile` CLI on `.eproj`
    let out_android = tmp_root.join("out_android");
    let out_harmony = tmp_root.join("out_harmony");
    let compile_out = Command::new(bin)
        .args([
            "compile",
            eproj_path.to_str().unwrap(),
            "--spec",
            spec_path.to_str().unwrap(),
            "--out-android",
            out_android.to_str().unwrap(),
            "--out-harmony",
            out_harmony.to_str().unwrap(),
        ])
        .output()
        .expect("run compile on eproj");
    assert!(
        compile_out.status.success(),
        "compile eproj failed: {}",
        String::from_utf8_lossy(&compile_out.stderr)
    );

    let kt = fs::read_to_string(out_android.join("GeneratedMobileApp.kt")).expect("read kt");
    assert!(kt.contains("package com.openeasy.mobile.posturelab"));
    assert!(kt.contains("// App: 易镜体态实验室"));
    assert!(kt.contains("import com.openeasy.binding.posture_sdk.*"));
    assert!(kt.contains("评分 = PostureSdkThinBinding.PoseEngine.evaluatePitch(2.5)"));

    let ets = fs::read_to_string(out_harmony.join("GeneratedMobileApp.ets")).expect("read ets");
    assert!(ets.contains("// App: 易镜体态实验室"));
    assert!(!contains_word(&ets, "any"));
    assert!(!contains_word(&ets, "unknown"));
    assert!(!contains_word(&ets, "var"));
    assert!(!ets.contains("PostureSdkThinBinding"));

    // Test `ast` CLI on `.eproj`
    let ast_out = Command::new(bin)
        .args(["ast", eproj_path.to_str().unwrap()])
        .output()
        .expect("run ast on eproj");
    assert!(ast_out.status.success());
    let ast_text = String::from_utf8_lossy(&ast_out.stdout);
    assert!(ast_text.contains("易镜体态实验室"));
    assert!(ast_text.contains("com.openeasy.mobile.posturelab"));

    let _ = fs::remove_dir_all(&tmp_root);
}

#[test]
fn easy_eproj_with_paired_win_ez_and_ui_ez_compiles_for_both_targets() {
    let spec = load_real_spec();
    let tmp_root = temp_test_dir("easy_paired_uiez");
    fs::create_dir_all(tmp_root.join("src")).expect("create src dir");

    let eproj = r#"
    {
      "standard": "easy",
      "name": "统一DSL体态实验室",
      "version": "1.0.0.0",
      "target": "MobileApp",
      "packageName": "com.openeasy.mobile.unified",
      "entry": {
        "source": "src/主页面.win.ez",
        "ui": "src/主页面.ui.ez",
      },
    }
    "#;
    let eproj_path = tmp_root.join("UnifiedApp.eproj");
    fs::write(&eproj_path, eproj).expect("write eproj");

    let win_ez = r#"
.版本 2
.程序集 窗口程序集_主页面
.引用支持库 openeasy_mobile_core

@状态 深色模式, 逻辑型, 假
@状态 当前页签, 整数型, 0
@状态 正在刷新, 逻辑型, 假
@状态 综合总分, 整数型, 93
@状态 体态评级, 文本型, “A · 稳态平衡”
@状态 显示确认框, 逻辑型, 假

.子程序 触发下拉刷新
    正在刷新 ＝ 真
    综合总分 ＝ 95
    正在刷新 ＝ 假

.子程序 切换页签
    .参数 新索引, 整数型
    当前页签 ＝ 新索引

.子程序 确认重置
    综合总分 ＝ 90
    显示确认框 ＝ 假

.子程序 取消重置
    显示确认框 ＝ 假
"#;
    let win_ez_path = tmp_root.join("src/主页面.win.ez");
    fs::write(&win_ez_path, win_ez).expect("write win.ez");

    let ui_ez = r#"
@后端: mobile
@程序集: 窗口程序集_主页面
@使用: openeasy_mobile_ui

页面 主页面 {
    弹性下拉刷新 刷新容器 {
        正在刷新: 正在刷新
        刷新回调: 触发下拉刷新
        滚动区域 内容区 {
            内边距: 16
            间距: 14
            呼吸光晕评分 评分头图 {
                总分: 综合总分
                标签: "POSTURE INDEX"
                等级: 体态评级
            }
            间距 { 高度: 12, 宽度: 0 }
            .条件判断开始 (安卓)
            文本 平台标签 {
                内容: "Android Compose"
                样式: "说明"
            }
            .条件判断 (鸿蒙)
            文本 平台标签 {
                内容: "HarmonyOS ArkUI"
                样式: "说明"
            }
            .条件判断结束
        }
    }
    底部悬浮玻璃导航栏 导航栏 {
        当前索引: 当前页签
        切换回调: 切换页签
        项目: "总览|评估|训练|记录"
    }
    确认弹窗 重置确认 {
        显示: 显示确认框
        标题: "重置评分"
        正文: "确认将今日评分恢复默认值吗？"
        确认文字: "确认"
        取消文字: "取消"
        确认回调: 确认重置
        取消回调: 取消重置
    }
}
"#;
    fs::write(tmp_root.join("src/主页面.ui.ez"), ui_ez).expect("write ui.ez");

    // 1. Compile via `.eproj`
    let resolved_proj = ResolvedInput::load(&eproj_path).expect("load eproj with ui.ez");
    assert!(resolved_proj.ui_path.is_some());

    let kt = compile_input(&resolved_proj, Target::Android, &spec).expect("compile android");
    assert!(kt.contains("package com.openeasy.mobile.unified"));
    assert!(kt.contains("import com.openeasy.mobile.stdlib.*"));
    assert!(kt.contains("Box(modifier = Modifier.fillMaxSize()) {"));
    assert!(kt.contains("Scaffold("));
    assert!(kt.contains("E呼吸光晕评分("));
    assert!(kt.contains("E底部悬浮玻璃导航栏("));
    assert!(kt.contains("E确认弹窗("));
    assert!(kt.contains("Android Compose"));
    assert!(!kt.contains("HarmonyOS ArkUI"));
    // Overlay must be hoisted AFTER Scaffold
    assert!(kt.find("E确认弹窗(").unwrap() > kt.find("Scaffold(").unwrap());

    let ets = compile_input(&resolved_proj, Target::Harmony, &spec).expect("compile harmony");
    assert!(!contains_word(&ets, "any"));
    assert!(!contains_word(&ets, "unknown"));
    assert!(!contains_word(&ets, "var"));
    assert!(!ets.contains("'#"));
    assert!(ets.contains("Stack() {"));
    assert!(ets.contains("E确认弹窗({"));
    assert!(ets.contains("E呼吸光晕评分({"));
    assert!(ets.contains("HarmonyOS ArkUI"));
    assert!(!ets.contains("Android Compose"));
    assert!(ets.find("E确认弹窗({").unwrap() > ets.find("E底部悬浮玻璃导航栏({").unwrap());

    // 2. Auto-discover `<stem>.ui.ez` when compiling `主页面.win.ez` directly without `.eproj`
    let resolved_direct = ResolvedInput::load(&win_ez_path).expect("load win.ez directly");
    assert!(resolved_direct.ui_path.is_some());
    let (prog, _) = check_input(&resolved_direct, Target::Android, &spec).expect("check win.ez");
    assert_eq!(prog.pages.len(), 1);
    assert_eq!(prog.pages[0].name, "主页面");

    let _ = fs::remove_dir_all(&tmp_root);
}
