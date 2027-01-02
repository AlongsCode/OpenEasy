//! Integration tests for `.引用外部库` native thin-bindings, `:stdlib` widgets/overlays,
//! Android Context injection, and `mobile_stdlib.json` native EDK delegation rules.

mod common;

use std::fs;
use std::path::Path;

use openeasy_mobilec::checker::CoreSpec;
use openeasy_mobilec::ebind::{ExternalBinding, ExternalBindings};
use openeasy_mobilec::span::Target;
use openeasy_mobilec::{
    check_source, check_source_with_context, compile_source, compile_source_with_context,
};

use common::{contains_word, load_real_spec, temp_test_dir};

#[test]
fn external_binding_directive_verifies_platform_guard_and_emits_bindgen_wrappers() {
    let spec = load_real_spec();
    let tmp_root = temp_test_dir("ebind_directive");
    fs::create_dir_all(tmp_root.join("bindings")).expect("create bindings dir");

    let android_ebind = r#"{
      "schemaVersion": "1.0",
      "name": "camera_kit",
      "packageName": "com.vendor.camerakit",
      "platform": "android",
      "source": "libs/camera_kit.aar",
      "classes": [
        {
          "name": "CameraHelper",
          "qualifiedName": "com.vendor.camerakit.CameraHelper",
          "kind": "class",
          "methods": [
            {
              "name": "getSdkVersion",
              "isStatic": true,
              "isConstructor": false,
              "isAsync": false,
              "params": [],
              "returnType": "文本型",
              "canonicalReturnType": "string",
              "nativeReturnType": "Ljava/lang/String;"
            },
            {
              "name": "setExposure",
              "isStatic": true,
              "isConstructor": false,
              "isAsync": false,
              "params": [
                { "name": "ev", "type": "小数型", "canonicalType": "float", "nativeType": "F" }
              ],
              "returnType": "无",
              "canonicalReturnType": "void",
              "nativeReturnType": "V"
            }
          ]
        }
      ]
    }"#;
    fs::write(
        tmp_root.join("bindings/camera_kit.ebind.json"),
        android_ebind,
    )
    .expect("write android ebind");

    let harmony_ebind = r#"{
      "schemaVersion": "1.0",
      "name": "oh_sensor_kit",
      "packageName": "@vendor/oh-sensor-kit",
      "platform": "harmony",
      "source": "libs/oh_sensor_kit.har",
      "classes": [
        {
          "name": "OhSensor",
          "qualifiedName": "@vendor/oh-sensor-kit#OhSensor",
          "kind": "class",
          "methods": [
            {
              "name": "readVersion",
              "isStatic": true,
              "isConstructor": false,
              "isAsync": false,
              "params": [],
              "returnType": "文本型",
              "canonicalReturnType": "string",
              "nativeReturnType": "string"
            }
          ]
        }
      ]
    }"#;
    fs::write(
        tmp_root.join("bindings/oh_sensor_kit.ebind.json"),
        harmony_ebind,
    )
    .expect("write harmony ebind");

    let empty = ExternalBindings::new();

    // 1. Guarded with `#如果 平台 ＝ 安卓` / `#否则如果 平台 ＝ 鸿蒙` succeeds on BOTH targets
    let guarded_src = r#"
.版本 2
.移动程序 外设演示, com.openeasy.demo
.引用外部库 相机库, “bindings/camera_kit.ebind.json”
.引用外部库 鸿蒙传感, "bindings/oh_sensor_kit.ebind.json"

@状态 版本号, 文本型, “”

.子程序 初始化
#如果 平台 ＝ 安卓
    版本号 ＝ 相机库.CameraHelper.getSdkVersion ()
    相机库.setExposure (1.5)
#否则如果 平台 ＝ 鸿蒙
    版本号 ＝ 鸿蒙传感.OhSensor.readVersion ()
#结束如果
"#;
    let kt = compile_source_with_context(
        guarded_src,
        Target::Android,
        &spec,
        Some(&tmp_root),
        &empty,
        "demo.ez",
    )
    .expect("guarded Android compile should succeed");
    assert!(kt.contains("import com.openeasy.binding.camera_kit.*"));
    assert!(kt.contains("版本号 = CameraKitThinBinding.CameraHelper.getSdkVersion()"));
    assert!(kt.contains("CameraKitThinBinding.CameraHelper.setExposure(1.5f)"));
    assert!(!kt.contains("oh_sensor_kit"));

    let ets = compile_source_with_context(
        guarded_src,
        Target::Harmony,
        &spec,
        Some(&tmp_root),
        &empty,
        "demo.ez",
    )
    .expect("guarded Harmony compile should succeed");
    assert!(ets.contains("OhSensorBinding"));
    assert!(ets.contains("from './OhSensorKitThinBinding';"));
    assert!(ets.contains("this.版本号 = OhSensorBinding.readVersion();"));
    assert!(!contains_word(&ets, "any"));
    assert!(!contains_word(&ets, "unknown"));
    assert!(!contains_word(&ets, "var"));

    // 2. Unguarded Android `.aar` call on HarmonyOS MUST fail with clear guard hint
    let unguarded_android = r#"
.版本 2
.引用外部库 相机库, “bindings/camera_kit.ebind.json”
@状态 版本号, 文本型, “”
.子程序 初始化
    版本号 ＝ 相机库.CameraHelper.getSdkVersion ()
"#;
    assert!(check_source_with_context(
        unguarded_android,
        Target::Android,
        &spec,
        Some(&tmp_root),
        &empty
    )
    .is_ok());
    let errs_h = check_source_with_context(
        unguarded_android,
        Target::Harmony,
        &spec,
        Some(&tmp_root),
        &empty,
    )
    .unwrap_err();
    assert_eq!(errs_h.len(), 1);
    assert!(errs_h[0].message.contains("相机库"));
    assert!(errs_h[0].message.contains("Android"));
    assert!(errs_h[0]
        .hint
        .as_deref()
        .unwrap_or("")
        .contains("#如果 平台 ＝ 安卓"));

    // 3. Unguarded HarmonyOS `.har` call on Android MUST fail with clear guard hint
    let unguarded_harmony = r#"
.版本 2
.引用外部库 鸿蒙传感, "bindings/oh_sensor_kit.ebind.json"
@状态 版本号, 文本型, “”
.子程序 初始化
    版本号 ＝ 鸿蒙传感.readVersion ()
"#;
    let errs_a = check_source_with_context(
        unguarded_harmony,
        Target::Android,
        &spec,
        Some(&tmp_root),
        &empty,
    )
    .unwrap_err();
    assert_eq!(errs_a.len(), 1);
    assert!(errs_a[0].message.contains("鸿蒙传感"));
    assert!(errs_a[0]
        .hint
        .as_deref()
        .unwrap_or("")
        .contains("#如果 平台 ＝ 鸿蒙"));

    // 4. Unknown method on valid platform reports available method hints
    let bad_method = r#"
.版本 2
.引用外部库 相机库, “bindings/camera_kit.ebind.json”
.子程序 测试
    相机库.CameraHelper.nonExistentMethod ()
"#;
    let method_errs = check_source_with_context(
        bad_method,
        Target::Android,
        &spec,
        Some(&tmp_root),
        &empty,
    )
    .unwrap_err();
    assert_eq!(method_errs.len(), 1);
    assert!(method_errs[0].message.contains("nonExistentMethod"));
    assert!(method_errs[0]
        .hint
        .as_deref()
        .unwrap_or("")
        .contains("getSdkVersion"));

    // 5. Verify real openeasy-bindgen manifest if present in workspace
    let real_activity_ebind = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../target/verify_bindgen/aar/activity.ebind.json");
    if real_activity_ebind.is_file() {
        let loaded = ExternalBinding::load_from_file("活动库", &real_activity_ebind)
            .expect("parse real activity.ebind.json");
        let expected_pkg = loaded
            .binding_package
            .as_deref()
            .unwrap_or("com.openeasy.binding.activity");
        assert_eq!(loaded.kotlin_binding_package(), expected_pkg);
        assert_eq!(loaded.kotlin_binding_class(), "ActivityThinBinding");
        let resolved = loaded
            .resolve_method(Some("BackEventCompat"), "create")
            .expect("resolve BackEventCompat.create");
        assert_eq!(
            resolved.kotlin_callee(),
            "ActivityThinBinding.BackEventCompat.create"
        );
    }

    let _ = fs::remove_dir_all(&tmp_root);
}

#[test]
fn stdlib_widgets_overlay_hoisting_and_context_injection_work_on_both_targets() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
.移动程序 标准库展示, com.openeasy.mobile.stdlibdemo
.引用支持库 internet
.引用支持库 sqlite3
.引用支持库 eonnx

@状态 深色模式, 逻辑型, 假
@状态 当前页签, 整数型, 0
@状态 显示弹窗, 逻辑型, 假
@状态 显示抽屉, 逻辑型, 假
@状态 显示轻提示, 逻辑型, 假
@状态 轻提示文案, 文本型, “同步完成”
@状态 正在加载, 逻辑型, 假
@状态 完成进度, 小数型, 0.75
@状态 相机已授权, 逻辑型, 假
@状态 权限摘要, 文本型, “”
@状态 支持蓝牙, 逻辑型, 假
@状态 蓝牙已开, 逻辑型, 假
@状态 信号等级, 文本型, “”
@状态 采样倍率, 整数型, 1

.子程序 初始化
    相机已授权 ＝ E权限.是否已授权 (E权限类型.相机)
    权限摘要 ＝ E权限.取权限状态摘要 (“android.permission.CAMERA”)
    支持蓝牙 ＝ E蓝牙.是否支持BLE ()
    蓝牙已开 ＝ E蓝牙.是否已开启 ()
    信号等级 ＝ E蓝牙.取信号等级文本 (-58)
    采样倍率 ＝ E图片工具.计算缩放采样率 (4000, 3000, 1280)

.子程序 切换页签
    .参数 索引, 整数型
    当前页签 ＝ 索引

.子程序 确认操作
    显示弹窗 ＝ 假
    显示轻提示 ＝ 真

.子程序 取消操作
    显示弹窗 ＝ 假

.子程序 关闭抽屉
    显示抽屉 ＝ 假

.子程序 关闭轻提示
    显示轻提示 ＝ 假

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        毛玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
            进度条 (
                进度 ＝ 完成进度,
                标签 ＝ “今日体态训练进度”,
                右侧文字 ＝ “75%”
            )
            文本 (内容 ＝ 权限摘要, 样式 ＝ “说明”)
        结束毛玻璃卡片
    结束滚动区域

    底部悬浮玻璃导航栏 (
        当前索引 ＝ 当前页签,
        切换回调 ＝ 切换页签,
        项目 ＝ “首页|硬件|设置”
    )

    确认弹窗 (
        显示 ＝ 显示弹窗,
        标题 ＝ “确认清理缓存”,
        正文 ＝ “将清理临时分析图片，不影响历史打卡数据。”,
        确认文字 ＝ “立即清理”,
        取消文字 ＝ “暂不清理”,
        确认回调 ＝ 确认操作,
        取消回调 ＝ 取消操作
    )

    底部玻璃弹窗 (
        显示 ＝ 显示抽屉,
        标题 ＝ “蓝牙传感器设置”,
        关闭回调 ＝ 关闭抽屉
    )
        文本 (内容 ＝ 信号等级, 样式 ＝ “正文”)
    结束底部玻璃弹窗

    顶部轻提示 (
        显示 ＝ 显示轻提示,
        内容 ＝ 轻提示文案,
        类型 ＝ “success”,
        关闭回调 ＝ 关闭轻提示
    )

    加载等待遮罩 (
        显示 ＝ 正在加载,
        提示文字 ＝ “正在同步云端模型...”
    )
@结束页面
"#;

    // 1. Android Kotlin Compose verification
    let kt = compile_source(src, Target::Android, &spec, "stdlib_demo.ez")
        .expect("compile stdlib demo for Android");
    assert!(!kt.contains("Color(0x"));
    assert!(kt.contains("import com.openeasy.mobile.stdlib.*"));
    assert!(kt.contains("import android.content.Context"));
    assert!(kt.contains("import androidx.compose.ui.platform.LocalContext"));
    assert!(kt.contains("相机已授权 = E权限.是否已授权(context, E权限类型.相机)"));
    assert!(kt.contains("权限摘要 = E权限.取权限状态摘要(context, \"android.permission.CAMERA\")"));
    assert!(kt.contains("支持蓝牙 = E蓝牙.是否支持BLE(context)"));
    assert!(kt.contains("蓝牙已开 = E蓝牙.是否已开启(context)"));
    assert!(kt.contains("信号等级 = E蓝牙.取信号等级文本(-58)"));
    assert!(kt.contains("采样倍率 = E图片工具.计算缩放采样率(4000, 3000, 1280)"));
    assert!(kt.contains("E进度条("));
    assert!(kt.contains("进度 = (state.完成进度).toFloat(),"));
    assert!(kt.contains("标签 = \"今日体态训练进度\","));
    assert!(kt.contains("右侧文字 = \"75%\","));
    assert!(kt.contains("E确认弹窗("));
    assert!(kt.contains("确认回调 = { state.确认操作() },"));
    assert!(kt.contains("取消回调 = { state.取消操作() },"));
    assert!(kt.contains("E底部玻璃弹窗("));
    assert!(kt.contains("关闭回调 = { state.关闭抽屉() },"));
    assert!(kt.contains("E顶部轻提示("));
    assert!(kt.contains("关闭回调 = { state.关闭轻提示() },"));
    assert!(kt.contains("E加载等待遮罩("));
    assert!(kt.contains("提示文字 = \"正在同步云端模型...\","));
    // Overlay hoisting above Scaffold inside root Box(modifier = Modifier.fillMaxSize())
    let root_box_pos = kt
        .find("Box(modifier = Modifier.fillMaxSize()) {")
        .expect("root overlay Box");
    let scaffold_pos = kt.find("Scaffold(").expect("Scaffold");
    let dialog_pos = kt.find("E确认弹窗(").expect("E确认弹窗");
    let sheet_pos = kt.find("E底部玻璃弹窗(").expect("E底部玻璃弹窗");
    let toast_pos = kt.find("E顶部轻提示(").expect("E顶部轻提示");
    let loading_pos = kt.find("E加载等待遮罩(").expect("E加载等待遮罩");
    assert!(root_box_pos < scaffold_pos);
    assert!(scaffold_pos < dialog_pos);
    assert!(dialog_pos < sheet_pos);
    assert!(sheet_pos < toast_pos);
    assert!(toast_pos < loading_pos);

    // 2. HarmonyOS strict ArkTS verification
    let ets = compile_source(src, Target::Harmony, &spec, "stdlib_demo.ez")
        .expect("compile stdlib demo for HarmonyOS");
    assert!(!contains_word(&ets, "any"));
    assert!(!contains_word(&ets, "unknown"));
    assert!(!contains_word(&ets, "var"));
    assert!(!ets.contains("'#"));
    // Only true OS-native stdlib classes & overlay widgets auto-imported from `@openeasy/mobile-rt`
    for sym in [
        "E权限",
        "E权限类型",
        "E图片工具",
        "E蓝牙",
        "E确认弹窗",
        "E底部玻璃弹窗",
        "E顶部轻提示",
        "E进度条",
        "E加载等待遮罩",
    ] {
        assert!(
            ets.contains(&format!("  {sym},")),
            "Missing HarmonyOS @openeasy/mobile-rt import `{sym}`:\n{ets}"
        );
    }
    // Platform-neutral calls WITHOUT `context` on HarmonyOS
    assert!(ets.contains("this.相机已授权 = E权限.是否已授权(E权限类型.相机);"));
    assert!(ets.contains("this.权限摘要 = E权限.取权限状态摘要('android.permission.CAMERA');"));
    assert!(ets.contains("this.支持蓝牙 = E蓝牙.是否支持BLE();"));
    assert!(ets.contains("this.蓝牙已开 = E蓝牙.是否已开启();"));
    // Overlay hoisting inside root Stack() after Column()
    let stack_pos = ets.find("Stack() {").expect("root Stack");
    let col_pos = ets.find("Column() {").expect("root Column");
    let dock_pos = ets.find("E底部悬浮玻璃导航栏({").expect("dock");
    let ets_dialog_pos = ets.find("E确认弹窗({").expect("E确认弹窗");
    let ets_sheet_pos = ets.find("E底部玻璃弹窗({").expect("E底部玻璃弹窗");
    let ets_toast_pos = ets.find("E顶部轻提示({").expect("E顶部轻提示");
    let ets_loading_pos = ets.find("E加载等待遮罩({").expect("E加载等待遮罩");
    assert!(stack_pos < col_pos);
    assert!(col_pos < dock_pos);
    assert!(dock_pos < ets_dialog_pos);
    assert!(ets_dialog_pos < ets_sheet_pos);
    assert!(ets_sheet_pos < ets_toast_pos);
    assert!(ets_toast_pos < ets_loading_pos);

    // 3. `顶部轻提示` omits `关闭回调` when not set
    let no_close_src = r#"
.版本 2
@状态 显示提示, 逻辑型, 真
@页面 主页面
    顶部轻提示 (显示 ＝ 显示提示, 内容 ＝ “仅提示文本”)
@结束页面
"#;
    let kt_no_close = compile_source(no_close_src, Target::Android, &spec, "toast.ez")
        .expect("compile toast without close cb");
    assert!(kt_no_close.contains("E顶部轻提示("));
    assert!(!kt_no_close.contains("关闭回调 ="));
    let ets_no_close = compile_source(no_close_src, Target::Harmony, &spec, "toast.ez")
        .expect("compile harmony toast without close cb");
    assert!(ets_no_close.contains("E顶部轻提示({"));
    assert!(!ets_no_close.contains("关闭回调:"));

    // 4. Undefined `取消回调` / `关闭回调` caught by checker
    let bad_cb_src = r#"
.版本 2
@状态 开, 逻辑型, 假
@页面 主页面
    确认弹窗 (显示 ＝ 开, 标题 ＝ “t”, 正文 ＝ “b”, 取消回调 ＝ 缺失的取消函数)
    顶部轻提示 (显示 ＝ 开, 内容 ＝ “c”, 关闭回调 ＝ 缺失的关闭函数)
@结束页面
"#;
    let cb_errs = check_source(bad_cb_src, Target::Android, &spec).unwrap_err();
    assert_eq!(cb_errs.len(), 2);
    assert!(cb_errs[0].message.contains("缺失的取消函数"));
    assert!(cb_errs[1].message.contains("缺失的关闭函数"));
}

#[test]
fn checker_loads_sibling_mobile_stdlib_json_and_recognizes_native_edk_delegated_libs() {
    let spec = load_real_spec();

    // 1. All 8 canonical cross-platform native EDK libraries routed via MiniERT are recognized
    for lib in [
        "internet", "esql", "sqlite3", "eonnx", "eproto", "es3", "emq", "eobs",
    ] {
        assert!(
            spec.is_native_edk_delegated(lib),
            "expected `{lib}` in nativeEdkDelegated"
        );
    }

    let edk_src = r#"
.版本 2
.移动程序 原生支持库测试, com.openeasy.test
.引用支持库 internet
.引用支持库 esql
.引用支持库 sqlite3
.引用支持库 eonnx
.引用支持库 eproto
.引用支持库 es3
.引用支持库 emq
.引用支持库 eobs

@状态 状态字, 文本型, “ok”
"#;
    assert!(check_source(edk_src, Target::Android, &spec).is_ok());
    assert!(check_source(edk_src, Target::Harmony, &spec).is_ok());

    // 2. Sibling `mobile_stdlib.json` platform rules are enforced automatically
    let android_only_perm = r#"
.版本 2
.子程序 读取权限
    E权限.取安卓权限名 (E权限类型.相机)
"#;
    assert!(check_source(android_only_perm, Target::Android, &spec).is_ok());
    let errs_h = check_source(android_only_perm, Target::Harmony, &spec).unwrap_err();
    assert!(errs_h
        .iter()
        .any(|d| d.message.contains("E权限.取安卓权限名")));

    let harmony_only_perm = r#"
.版本 2
.子程序 读取权限
    E权限.取鸿蒙权限名 (E权限类型.相机)
"#;
    assert!(check_source(harmony_only_perm, Target::Harmony, &spec).is_ok());
    let errs_a = check_source(harmony_only_perm, Target::Android, &spec).unwrap_err();
    assert!(errs_a
        .iter()
        .any(|d| d.message.contains("E权限.取鸿蒙权限名")));

    // 3. `merge_stdlib_json` also parses `nativeEdkDelegated` platform restrictions from JSON
    let mut custom_spec = CoreSpec::builtin_fallback();
    custom_spec
        .merge_stdlib_json(
            r#"{
              "modules": [],
              "nativeEdkDelegated": [
                { "id": "win_only_demo", "platforms": ["android"] }
              ]
            }"#,
        )
        .expect("merge stdlib");
    assert!(custom_spec.is_native_edk_delegated("win_only_demo"));
    let restricted_src = ".版本 2\n.引用支持库 win_only_demo\n";
    assert!(check_source(restricted_src, Target::Android, &custom_spec).is_ok());
    let restricted_err = check_source(restricted_src, Target::Harmony, &custom_spec).unwrap_err();
    assert!(restricted_err[0].message.contains("win_only_demo"));
}
