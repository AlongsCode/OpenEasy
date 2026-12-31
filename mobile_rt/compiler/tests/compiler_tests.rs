//! Comprehensive integration tests for `openeasy-mobilec`.

use std::fs;
use std::path::Path;
use std::process::Command;

use openeasy_mobilec::checker::CoreSpec;
use openeasy_mobilec::ebind::{ExternalBinding, ExternalBindings};
use openeasy_mobilec::json::{parse_json, JsonValue};
use openeasy_mobilec::preprocess::preprocess;
use openeasy_mobilec::span::Target;
use openeasy_mobilec::{
    check_input, check_source, check_source_with_context, compile_input, compile_source,
    compile_source_with_context, parse_for_target, ResolvedInput,
};

fn load_real_spec() -> CoreSpec {
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    CoreSpec::load_from_file(&spec_path).expect("mobile_core.json should load cleanly")
}

/// Complete, realistic dual-target `.e.txt` app covering ALL grammar constructs & ALL 16 widgets.
const FULL_POSTURE_APP: &str = r#"
.版本 2
.移动程序 体态打卡助手, com.openeasy.mobile.generated
.引用支持库 openeasy_mobile_core
.引用支持库 openeasy_mobile_ui

@状态 深色模式, 逻辑型, 假
@状态 当前页签, 整数型, 0
@状态 正在刷新, 逻辑型, 假
@状态 刷新次数, 整数型, 0
@状态 综合评分, 整数型, 92
@状态 正面评分, 整数型, 94
@状态 侧面评分, 整数型, 90
@状态 变化分值, 整数型, 4
@状态 体态等级, 文本型, “A 级 · 稳态”
@状态 头倾角, 小数型, 2.4
@状态 颅椎角, 双精度小数型, 51.8
@状态 上次打卡时间戳, 长整数型, 0
@状态 连续打卡天数, 整数型, 7
@状态 平台标签, 文本型, “未知”
@状态 打卡提示, 文本型, “长按下方表盘完成今日体态打卡”

.子程序 初始化
#如果 平台 ＝ 安卓
    平台标签 ＝ “Android Jetpack Compose · MiniERT”
#否则如果 平台 ＝ 鸿蒙
    平台标签 ＝ “HarmonyOS NEXT ArkUI · MiniERT”
#否则
    平台标签 ＝ “OpenEasy Mobile”
#结束如果
    重新评估体态 ()

.子程序 重新评估体态
    .局部变量 原始报告, 文本型
    .局部变量 解析对象, EJson
    .局部变量 累计, 整数型, 0
    .局部变量 步进, 整数型
    原始报告 ＝ 原生体态评分 (头倾角, 1.2, 颅椎角, 31.0, 8.5)
    解析对象 ＝ EJson.解析 (原始报告)
    综合评分 ＝ 到整数 (解析对象.取小数 (“overall”, 92.0))
    正面评分 ＝ 到整数 (解析对象.取小数 (“front”, 94.0))
    侧面评分 ＝ 到整数 (解析对象.取小数 (“side”, 90.0))
    体态等级 ＝ 解析对象.取文本 (“grade”, “A”) + “ 级 · ” + 平台标签
    计次循环首 (3, 步进)
        累计 ＝ 累计 + 步进
    计次循环尾 ()
    如果真 (累计 ＝ 6 且 综合评分 ≥ 85)
        变化分值 ＝ 4
    如果真结束
    刷新次数 ＝ 刷新次数 + 1

.子程序 切换主题
    深色模式 ＝ 取反 (深色模式)

.子程序 切换页签
    .参数 新索引, 整数型
    当前页签 ＝ 新索引

.子程序 触发刷新
    正在刷新 ＝ 真
    重新评估体态 ()
    震动反馈 (24)
    轻提示 (“体态指标已同步 $100%”)
    正在刷新 ＝ 假

.子程序 执行打卡
    上次打卡时间戳 ＝ 取现行毫秒时间戳 ()
    连续打卡天数 ＝ 连续打卡天数 + 1
    如果 (连续打卡天数 ≥ 7)
        打卡提示 ＝ “已连续打卡 ” + 到文本 (连续打卡天数) + “ 天 · 脊柱状态极佳”
    否则
        打卡提示 ＝ “今日打卡完成”
    如果结束
    轻提示 (打卡提示)

.子程序 计算加权分, 整数型
    .参数 基础分, 整数型
    .参数 奖励分, 整数型
    返回 (基础分 + 奖励分)

@页面 主页面
    弹性下拉刷新 (
        正在刷新 ＝ 正在刷新,
        刷新回调 ＝ 触发刷新,
        下拉提示 ＝ “下拉刷新体态评分”,
        松手提示 ＝ “松手同步 MiniERT”,
        刷新中提示 ＝ “正在评估体态...”
    )
        滚动区域 (内边距 ＝ 16, 间距 ＝ 14)
            横向布局 (间距 ＝ 10, 两端对齐 ＝ 真)
                纵向布局 (间距 ＝ 4, 内边距 ＝ 0)
                    文本 (内容 ＝ “体态打卡助手”, 样式 ＝ “标题”)
                    文本 (内容 ＝ 平台标签, 样式 ＝ “说明”)
                结束纵向布局
                胶囊标签 (文字 ＝ “切换明暗”, 高亮 ＝ 深色模式, 点击 ＝ 切换主题)
            结束横向布局

            条件渲染 (条件 ＝ 当前页签 ＝ 0)
                呼吸光晕评分 (
                    总分 ＝ 综合评分,
                    标签 ＝ “POSTURE INDEX”,
                    等级 ＝ 体态等级,
                    左指标名 ＝ “正面平衡”,
                    左指标值 ＝ 正面评分,
                    左副标题 ＝ “头倾 ” + 到文本 (头倾角) + “°”,
                    右指标名 ＝ “侧面力线”,
                    右指标值 ＝ 侧面评分,
                    右副标题 ＝ “CVA ” + 到文本 (颅椎角) + “°”,
                    刷新键 ＝ 刷新次数,
                    单位 ＝ “分”,
                    变化值 ＝ 变化分值
                )

                香槟洞察卡 (
                    标题 ＝ “今日生物力学洞察”,
                    正文 ＝ 打卡提示,
                    操作文字 ＝ “立即刷新”,
                    点击 ＝ 触发刷新
                )

                液态玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
                    文本 (内容 ＝ “头颈前探与水平仪监测”, 样式 ＝ “副标题”)
                    临床三色条 (
                        当前值 ＝ 头倾角,
                        最小值 ＝ 0,
                        最大值 ＝ 10,
                        正常阈值 ＝ 2.5,
                        严重阈值 ＝ 5.5,
                        越高越好 ＝ 假,
                        左标签 ＝ “0° 标准”,
                        中标签 ＝ “2.5° 临界”,
                        右标签 ＝ “10° 告警”
                    )
                    间距 (高度 ＝ 8, 宽度 ＝ 0)
                    横向布局 (间距 ＝ 12, 居中 ＝ 真)
                        评分环 (
                            分数 ＝ 正面评分,
                            标签 ＝ “正面平衡”,
                            单位 ＝ “分”,
                            副标题 ＝ “肩部对称”,
                            刷新键 ＝ 刷新次数
                        )
                        长按确认表盘 (
                            标签 ＝ “长按打卡”,
                            已确认标签 ＝ “已打卡”,
                            确认回调 ＝ 执行打卡
                        )
                    结束横向布局
                    文本 (内容 ＝ 到文本 (连续打卡天数) + “ 天”, 样式 ＝ “数字”)
                    文本 (内容 ＝ “MiniERT 实时算力驱动”, 样式 ＝ “强调”)
                    文本 (内容 ＝ “数据仅存储于本地沙盒”, 样式 ＝ “正文”)
                结束液态玻璃卡片

                主操作按钮 (
                    文字 ＝ “重新评估体态”,
                    副标题 ＝ “调用 Rust MiniERT 原生体态算法”,
                    眉标 ＝ “OPENEASY BIOMECHANICS”,
                    点击 ＝ 触发刷新
                )
            结束条件渲染
        结束滚动区域
    结束弹性下拉刷新

    底部悬浮玻璃导航栏 (
        当前索引 ＝ 当前页签,
        切换回调 ＝ 切换页签,
        项目 ＝ “总览|评估|内核”
    )
@结束页面
"#;

#[test]
fn preprocessor_handles_nested_branches_and_preserves_line_numbers() {
    let src = "\
.版本 2
#如果 平台 ＝ 安卓
@状态 标签, 文本型, “A”
  #如果 平台 == android
  @状态 子项, 整数型, 1
  #否则
  @状态 子项, 整数型, 2
  #如果结束
#否则如果 平台 = Harmony
@状态 标签, 文本型, “H”
@状态 子项, 整数型, 3
#否则
@状态 标签, 文本型, “OTHER”
#结束如果
@状态 尾行, 整数型, 15";

    let out_a = preprocess(src, Target::Android).expect("preprocess android");
    let lines_a: Vec<&str> = out_a.lines().collect();
    assert_eq!(lines_a.len(), 15);
    assert_eq!(lines_a[2], "@状态 标签, 文本型, “A”");
    assert_eq!(lines_a[4].trim(), "@状态 子项, 整数型, 1");
    assert_eq!(lines_a[6], "");
    assert_eq!(lines_a[9], "");
    assert_eq!(lines_a[14], "@状态 尾行, 整数型, 15");

    let out_h = preprocess(src, Target::Harmony).expect("preprocess harmony");
    let lines_h: Vec<&str> = out_h.lines().collect();
    assert_eq!(lines_h.len(), 15);
    assert_eq!(lines_h[2], "");
    assert_eq!(lines_h[9], "@状态 标签, 文本型, “H”");
    assert_eq!(lines_h[10], "@状态 子项, 整数型, 3");
    assert_eq!(lines_h[14], "@状态 尾行, 整数型, 15");
}

#[test]
fn parses_and_checks_full_posture_app_for_both_targets() {
    let spec = load_real_spec();

    let prog_a = check_source(FULL_POSTURE_APP, Target::Android, &spec)
        .expect("full posture app should pass Android check");
    assert_eq!(prog_a.app_name, "体态打卡助手");
    assert_eq!(prog_a.states.len(), 15);
    assert_eq!(prog_a.subroutines.len(), 7);
    assert_eq!(prog_a.pages.len(), 1);

    let prog_h = check_source(FULL_POSTURE_APP, Target::Harmony, &spec)
        .expect("full posture app should pass Harmony check");
    assert_eq!(prog_h.states.len(), 15);
    assert_eq!(prog_h.pages[0].name, "主页面");

    let ast_dump = prog_a.format_ast();
    assert!(ast_dump.contains("Program(version=Some(2)"));
    assert!(ast_dump.contains("呼吸光晕评分"));
    assert!(ast_dump.contains("底部悬浮玻璃导航栏"));
}

#[test]
fn checker_rejects_platform_exclusive_commands_without_guard_and_allows_when_guarded() {
    let spec = load_real_spec();

    // Unconditional Android-only `取MD5` fails on HarmonyOS
    let unguarded = r#"
.版本 2
.移动程序 哈希验证, com.openeasy.test
@状态 结果, 文本型, “”
.子程序 运行
    结果 ＝ 取MD5 (“hello”)
"#;
    assert!(check_source(unguarded, Target::Android, &spec).is_ok());
    let errs_h = check_source(unguarded, Target::Harmony, &spec).unwrap_err();
    assert_eq!(errs_h.len(), 1);
    assert!(errs_h[0].message.contains("取MD5"));
    assert!(errs_h[0].hint.as_deref().unwrap_or("").contains("#如果 平台 ＝ 安卓"));

    // Unconditional Harmony-only `E本地配置.打开` fails on Android
    let harmony_only = r#"
.版本 2
@状态 配置名, 文本型, “app”
.子程序 打开配置
    E本地配置.打开 (上下文, 配置名)
"#;
    assert!(check_source(harmony_only, Target::Harmony, &spec).is_ok());
    let errs_a = check_source(harmony_only, Target::Android, &spec).unwrap_err();
    assert_eq!(errs_a.len(), 1);
    assert!(errs_a[0].message.contains("E本地配置.打开"));

    // Guarded with `#如果 平台 ＝ 安卓 / #否则如果 平台 ＝ 鸿蒙` passes BOTH targets!
    let guarded = r#"
.版本 2
@状态 摘要, 文本型, “”
.子程序 计算
#如果 平台 ＝ 安卓
    摘要 ＝ EBytes.取MD5 (“hello”)
#否则如果 平台 ＝ 鸿蒙
    摘要 ＝ Hex编码 (取SHA256字节集 (“hello”))
#结束如果
"#;
    assert!(check_source(guarded, Target::Android, &spec).is_ok());
    assert!(check_source(guarded, Target::Harmony, &spec).is_ok());
}

#[test]
fn kotlin_emitter_meets_all_hygiene_and_type_safety_invariants() {
    let spec = load_real_spec();
    let kt = compile_source(FULL_POSTURE_APP, Target::Android, &spec, "主程序.e.txt")
        .expect("emit kotlin");

    // 1. ZERO hardcoded Color(0x...)
    assert!(
        !kt.contains("Color(0x"),
        "Generated Kotlin must not contain hardcoded colors:\n{kt}"
    );
    // 2. Valid package & OpenEasy runtime imports
    assert!(kt.contains("package com.openeasy.mobile.generated"));
    assert!(kt.contains("import com.openeasy.mobile.core.*"));
    assert!(kt.contains("import com.openeasy.mobile.ui.*"));
    // 3. Reactive theme + lifecycle hook + hoisted Scaffold dock
    assert!(kt.contains("E易镜主题(深色模式 = state.深色模式)"));
    assert!(kt.contains("LaunchedEffect(Unit)"));
    assert!(kt.contains("state.初始化()"));
    assert!(kt.contains("Scaffold("));
    assert!(kt.contains("containerColor = E当前主题.BgCanvas"));
    assert!(kt.contains("E底部悬浮玻璃导航栏("));
    assert!(kt.contains("state.切换页签(idx)"));
    // 4. Proper Kotlin numeric coercions & Android context injection
    assert!(kt.contains("mutableFloatStateOf(2.4f)"));
    assert!(kt.contains("当前值 = state.头倾角"));
    assert!(kt.contains("正常阈值 = 2.5f"));
    assert!(kt.contains("严重阈值 = 5.5f"));
    assert!(kt.contains("ESystem.轻提示(context, "));
    assert!(kt.contains("ESystem.震动反馈(context, 24L)"));
    assert!(kt.contains("MiniErtNative.原生体态评分("));
    // 5. Escaped `$` in Kotlin string literal
    assert!(kt.contains("\\$100%"));
    // 6. Only used dock icons imported (3 items -> Dashboard, AccessibilityNew, Memory; no Settings/Favorite)
    assert!(kt.contains("Icons.Rounded.Dashboard"));
    assert!(kt.contains("Icons.Rounded.AccessibilityNew"));
    assert!(kt.contains("Icons.Rounded.Memory"));
    assert!(!kt.contains("import androidx.compose.material.icons.rounded.Settings"));
    assert!(!kt.contains("import androidx.compose.material.icons.rounded.Favorite"));
    // 7. Android conditional branch kept, Harmony branch excluded
    assert!(kt.contains("Android Jetpack Compose"));
    assert!(!kt.contains("HarmonyOS NEXT ArkUI"));
}

#[test]
fn arkts_emitter_meets_strict_arkts_zero_any_unknown_var_hygiene() {
    let spec = load_real_spec();
    let ets = compile_source(FULL_POSTURE_APP, Target::Harmony, &spec, "主程序.e.txt")
        .expect("emit arkts");

    // 1. Strict ArkTS: ZERO `any`, ZERO `unknown`, ZERO `var` identifiers
    assert!(
        !contains_word(&ets, "any"),
        "Generated ArkTS must contain ZERO `any`:\n{ets}"
    );
    assert!(
        !contains_word(&ets, "unknown"),
        "Generated ArkTS must contain ZERO `unknown`:\n{ets}"
    );
    assert!(
        !contains_word(&ets, "var"),
        "Generated ArkTS must contain ZERO `var`:\n{ets}"
    );
    // 2. ZERO hardcoded hex color strings
    assert!(
        !ets.contains("'#"),
        "Generated ArkTS must not contain hardcoded hex colors:\n{ets}"
    );
    // 3. Valid `@openeasy/mobile-rt` imports
    assert!(ets.contains("} from '@openeasy/mobile-rt';"));
    assert!(ets.contains("E主题色板"));
    assert!(ets.contains("E浅瓷白主题"));
    assert!(ets.contains("E暖炭黑主题"));
    assert!(ets.contains("E弹性下拉刷新"));
    assert!(ets.contains("E呼吸光晕评分"));
    assert!(ets.contains("E临床三色条"));
    assert!(ets.contains("E香槟洞察卡"));
    assert!(ets.contains("E主操作按钮"));
    assert!(ets.contains("E胶囊标签"));
    assert!(ets.contains("E长按确认表盘"));
    assert!(ets.contains("E评分环"));
    assert!(ets.contains("E底部悬浮玻璃导航栏"));
    assert!(ets.contains("MiniErtNapi"));
    assert!(ets.contains("ESystem"));
    // 4. Reactive state, theme selector, lifecycle hook, strict equality
    assert!(ets.contains("@State 深色模式: boolean = false;"));
    assert!(ets.contains("private 当前主题(): E主题色板"));
    assert!(ets.contains("aboutToAppear(): void"));
    assert!(ets.contains("this.初始化();"));
    assert!(ets.contains("==="));
    assert!(ets.contains("(idx: number): void => { this.切换页签(idx); }"));
    // 5. Harmony conditional branch kept, Android branch excluded
    assert!(ets.contains("HarmonyOS NEXT ArkUI"));
    assert!(!ets.contains("Android Jetpack Compose"));
}

#[test]
fn cli_check_compile_and_ast_subcommands_work_end_to_end() {
    let bin = env!("CARGO_BIN_EXE_openeasy-mobilec");
    let tmp_root = Path::new(env!("CARGO_MANIFEST_DIR")).join("target/cli_integration_tmp");
    let _ = fs::remove_dir_all(&tmp_root);
    fs::create_dir_all(&tmp_root).expect("create tmp dir");

    let input_path = tmp_root.join("sample.e.txt");
    fs::write(&input_path, FULL_POSTURE_APP).expect("write sample.e.txt");

    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    let out_android = tmp_root.join("android_out");
    let out_harmony = tmp_root.join("harmony_out");

    // 1. `check` subcommand
    let check_out = Command::new(bin)
        .args([
            "check",
            input_path.to_str().unwrap(),
            "--spec",
            spec_path.to_str().unwrap(),
            "--target",
            "both",
        ])
        .output()
        .expect("run check");
    assert!(
        check_out.status.success(),
        "check failed: {}",
        String::from_utf8_lossy(&check_out.stderr)
    );

    // 2. `compile` subcommand
    let compile_out = Command::new(bin)
        .args([
            "compile",
            input_path.to_str().unwrap(),
            "--spec",
            spec_path.to_str().unwrap(),
            "--target",
            "both",
            "--out-android",
            out_android.to_str().unwrap(),
            "--out-harmony",
            out_harmony.to_str().unwrap(),
        ])
        .output()
        .expect("run compile");
    assert!(
        compile_out.status.success(),
        "compile failed: {}",
        String::from_utf8_lossy(&compile_out.stderr)
    );

    let kt_file = out_android.join("GeneratedMobileApp.kt");
    let ets_file = out_harmony.join("GeneratedMobileApp.ets");
    assert!(kt_file.is_file(), "GeneratedMobileApp.kt should be created");
    assert!(ets_file.is_file(), "GeneratedMobileApp.ets should be created");

    // 3. `ast` subcommand
    let ast_out = Command::new(bin)
        .args(["ast", input_path.to_str().unwrap(), "--target", "harmony"])
        .output()
        .expect("run ast");
    assert!(
        ast_out.status.success(),
        "ast failed: {}",
        String::from_utf8_lossy(&ast_out.stderr)
    );
    let ast_stdout = String::from_utf8_lossy(&ast_out.stdout);
    assert!(ast_stdout.contains("Target: HarmonyOS"));
    assert!(ast_stdout.contains("Program("));

    let _ = fs::remove_dir_all(&tmp_root);
}

#[test]
fn parses_delay_subroutines_into_async_coroutines_and_promises() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 正在刷新, 逻辑型, 假
.子程序 异步刷新
    正在刷新 ＝ 真
    延时 (400)
    正在刷新 ＝ 假
@页面 主页面
    弹性下拉刷新 (正在刷新 ＝ 正在刷新, 刷新回调 ＝ 异步刷新)
        滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
            文本 (内容 ＝ “测试”, 样式 ＝ “正文”)
        结束滚动区域
    结束弹性下拉刷新
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "async.e.txt").expect("kt");
    assert!(kt.contains("rememberCoroutineScope()"));
    assert!(kt.contains("scope.launch {"));
    assert!(kt.contains("EAsync.延时(400L)"));

    let ets = compile_source(src, Target::Harmony, &spec, "async.e.txt").expect("ets");
    assert!(ets.contains("private async 异步刷新(): Promise<void>"));
    assert!(ets.contains("await EAsync.延时(400);"));
    assert!(ets.contains("void this.异步刷新();"));
}

#[test]
fn rejects_missing_callback_subroutine() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@页面 主页面
    主操作按钮 (文字 ＝ “点击”, 点击 ＝ 不存在的子程序)
@结束页面
"#;
    let errs = check_source(src, Target::Android, &spec).unwrap_err();
    assert_eq!(errs.len(), 1);
    assert!(errs[0].message.contains("未定义的子程序 '不存在的子程序'"));
}

#[test]
fn parses_mixed_numeric_comparison_and_string_concat_safely_in_kotlin() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 倾角, 小数型, 2.5
@状态 提示, 文本型, “”
.子程序 检查
    如果真 (倾角 ＝ 2.5)
        提示 ＝ 100 + “分”
    如果真结束
"#;
    let _ = parse_for_target(src, Target::Android).expect("parse");
    let kt = compile_source(src, Target::Android, &spec, "num.e.txt").expect("kt");
    assert!(kt.contains("(倾角).toDouble() == 2.5"));
    assert!(kt.contains("(100).toString() + \"分\""));
}

#[test]
fn compiles_real_posture_example_with_clean_row_column_layout_and_zero_hygiene_violations() {
    let example_path =
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../examples/体态打卡助手/主程序.e.txt");
    if !example_path.is_file() {
        return;
    }
    let src = fs::read_to_string(&example_path).expect("read example");
    let spec = load_real_spec();

    let kt = compile_source(&src, Target::Android, &spec, "主程序.e.txt")
        .expect("compile real example for Android");
    assert!(!kt.contains("Color(0x"));
    assert!(!kt.contains("if (false)"));
    assert!(!kt.contains("if (true)"));
    // Vertical column inside horizontal row must use weight(1f), not fillMaxWidth()
    assert!(kt.contains("E纵向布局(modifier = Modifier.weight(1f), 间距 = 4.dp)"));
    // Centered horizontal row must preserve item spacing
    assert!(kt.contains("Arrangement.spacedBy(16.dp, Alignment.CenterHorizontally)"));
    // Clean inferred return types with no redundant .toInt() / .toString()
    assert!(kt.contains("综合总分 = EMath.取整(EMath.四舍五入(总分小数, 0))"));
    assert!(kt.contains(
        "指纹摘要 = EText.取文本左边(MiniErtNative.原生SHA256(\"OpenEasy-Posture-CheckIn\"), 16)"
    ));

    let ets = compile_source(&src, Target::Harmony, &spec, "主程序.e.txt")
        .expect("compile real example for Harmony");
    assert!(!contains_word(&ets, "any"));
    assert!(!contains_word(&ets, "unknown"));
    assert!(!contains_word(&ets, "var"));
    assert!(!ets.contains("'#"));
    assert!(!ets.contains("(false) ?"));
    assert!(!ets.contains("(true) ?"));
    assert!(ets.contains(".layoutWeight(1)"));
    assert!(ets.contains(".alignItems(HorizontalAlign.Start)"));
    assert!(!ets.contains("EDockItem"));
}

#[test]
fn e26_eproj_jsonc_and_ez_dual_compilation_and_inspect_cli() {
    let bin = env!("CARGO_BIN_EXE_openeasy-mobilec");
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    let tmp_root = Path::new(env!("CARGO_MANIFEST_DIR")).join("target/e26_eproj_tmp");
    let _ = fs::remove_dir_all(&tmp_root);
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

    // 2. JSONC `.eproj` with `//` comments, `/* ... */` block comments, and trailing commas
    let eproj_jsonc = r#"
    {
      // OpenEasy e26 unified mobile project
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

    // Test `check` CLI on `.eproj` (default target from `MobileApp` -> both!)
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
fn e26_eproj_with_paired_win_ez_and_ui_ez_compiles_for_both_targets() {
    let spec = load_real_spec();
    let tmp_root = Path::new(env!("CARGO_MANIFEST_DIR")).join("target/e26_uiez_tmp");
    let _ = fs::remove_dir_all(&tmp_root);
    fs::create_dir_all(tmp_root.join("src")).expect("create src dir");

    let eproj = r#"
    {
      "standard": "e26",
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

    // 2. Auto-discover `<stem>.ui.ez` when compiling `主页面.win.ez` directly without `.eproj`!
    let resolved_direct = ResolvedInput::load(&win_ez_path).expect("load win.ez directly");
    assert!(resolved_direct.ui_path.is_some());
    let (prog, _) = check_input(&resolved_direct, Target::Android, &spec).expect("check win.ez");
    assert_eq!(prog.pages.len(), 1);
    assert_eq!(prog.pages[0].name, "主页面");

    let _ = fs::remove_dir_all(&tmp_root);
}

#[test]
fn external_binding_directive_verifies_platform_guard_and_emits_bindgen_wrappers() {
    let spec = load_real_spec();
    let tmp_root = Path::new(env!("CARGO_MANIFEST_DIR")).join("target/ebind_directive_tmp");
    let _ = fs::remove_dir_all(&tmp_root);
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
    fs::write(tmp_root.join("bindings/camera_kit.ebind.json"), android_ebind)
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

    // 1. Guarded with `#如果 平台 ＝ 安卓` / `#否则如果 平台 ＝ 鸿蒙` succeeds on BOTH targets!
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

    // 2. Unguarded Android `.aar` call on HarmonyOS MUST fail with clear guard hint!
    let unguarded_android = r#"
.版本 2
.引用外部库 相机库, “bindings/camera_kit.ebind.json”
@状态 版本号, 文本型, “”
.子程序 初始化
    版本号 ＝ 相机库.CameraHelper.getSdkVersion ()
"#;
    assert!(
        check_source_with_context(
            unguarded_android,
            Target::Android,
            &spec,
            Some(&tmp_root),
            &empty
        )
        .is_ok()
    );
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
    assert!(
        errs_h[0]
            .hint
            .as_deref()
            .unwrap_or("")
            .contains("#如果 平台 ＝ 安卓")
    );

    // 3. Unguarded HarmonyOS `.har` call on Android MUST fail with clear guard hint!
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
    assert!(
        errs_a[0]
            .hint
            .as_deref()
            .unwrap_or("")
            .contains("#如果 平台 ＝ 鸿蒙")
    );

    // 4. Unknown method on valid platform reports crisp available method hints!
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
    assert!(
        method_errs[0]
            .hint
            .as_deref()
            .unwrap_or("")
            .contains("getSdkVersion")
    );

    // 5. Also verify real openeasy-bindgen manifest if present in workspace
    let real_activity_ebind =
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/verify_bindgen/aar/activity.ebind.json");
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
        液态玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
            进度条 (
                进度 ＝ 完成进度,
                标签 ＝ “今日体态训练进度”,
                右侧文字 ＝ “75%”
            )
            文本 (内容 ＝ 权限摘要, 样式 ＝ “说明”)
        结束液态玻璃卡片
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
    // Only true OS-native stdlib classes & Pulsr overlay widgets auto-imported from `@openeasy/mobile-rt`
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

    // 1. All 8 canonical cross-platform native EDK libraries routed via MiniERT are recognized.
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

    // 2. Sibling `mobile_stdlib.json` platform rules are enforced automatically!
    let android_only_perm = r#"
.版本 2
.子程序 读取权限
    E权限.取安卓权限名 (E权限类型.相机)
"#;
    assert!(check_source(android_only_perm, Target::Android, &spec).is_ok());
    let errs_h = check_source(android_only_perm, Target::Harmony, &spec).unwrap_err();
    assert!(errs_h.iter().any(|d| d.message.contains("E权限.取安卓权限名")));

    let harmony_only_perm = r#"
.版本 2
.子程序 读取权限
    E权限.取鸿蒙权限名 (E权限类型.相机)
"#;
    assert!(check_source(harmony_only_perm, Target::Harmony, &spec).is_ok());
    let errs_a = check_source(harmony_only_perm, Target::Android, &spec).unwrap_err();
    assert!(errs_a.iter().any(|d| d.message.contains("E权限.取鸿蒙权限名")));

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

fn contains_word(haystack: &str, word: &str) -> bool {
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
