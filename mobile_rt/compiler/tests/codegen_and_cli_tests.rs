//! Integration tests covering preprocessing, semantic checks, dual-target codegen
//! (Kotlin Compose + strict ArkTS), and CLI `check` / `compile` / `ast` subcommands.

mod common;

use std::fs;
use std::path::Path;
use std::process::Command;

use openeasy_mobilec::preprocess::preprocess;
use openeasy_mobilec::span::Target;
use openeasy_mobilec::{
    check_source, compile_input, compile_source, parse_for_target, ResolvedInput,
};

use common::{contains_word, load_real_spec, temp_test_dir};

/// Complete dual-target Easy mobile app covering grammar constructs and built-in UI widgets.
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

                毛玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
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
                结束毛玻璃卡片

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
    assert!(errs_h[0]
        .hint
        .as_deref()
        .unwrap_or("")
        .contains("#如果 平台 ＝ 安卓"));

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

    // Guarded with `#如果 平台 ＝ 安卓 / #否则如果 平台 ＝ 鸿蒙` passes BOTH targets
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
    let kt = compile_source(FULL_POSTURE_APP, Target::Android, &spec, "主程序.ez")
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
    assert!(kt.contains("E毛玻璃卡片("));
    assert!(!kt.contains(&format!(
        "E{}(",
        ["液", "态", "玻", "璃", "卡", "片"].concat()
    )));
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
    // 6. Only used dock icons imported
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
    let ets = compile_source(FULL_POSTURE_APP, Target::Harmony, &spec, "主程序.ez")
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
    assert!(ets.contains("E毛玻璃卡片"));
    assert!(!ets.contains(&format!(
        "E{}",
        ["液", "态", "玻", "璃", "卡", "片"].concat()
    )));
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
    let tmp_root = temp_test_dir("cli_integration");

    let input_path = tmp_root.join("sample.ez");
    fs::write(&input_path, FULL_POSTURE_APP).expect("write sample.ez");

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
    assert!(
        ets_file.is_file(),
        "GeneratedMobileApp.ets should be created"
    );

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
    let kt = compile_source(src, Target::Android, &spec, "async.ez").expect("kt");
    assert!(kt.contains("rememberCoroutineScope()"));
    assert!(kt.contains("scope.launch {"));
    assert!(kt.contains("EAsync.延时(400L)"));

    let ets = compile_source(src, Target::Harmony, &spec, "async.ez").expect("ets");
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
    let kt = compile_source(src, Target::Android, &spec, "num.ez").expect("kt");
    assert!(kt.contains("(倾角).toDouble() == 2.5"));
    assert!(kt.contains("(100).toString() + \"分\""));
}

#[test]
fn compiles_real_posture_example_with_clean_row_column_layout_and_zero_hygiene_violations() {
    let example_path = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../examples/体态打卡助手/体态打卡助手.eproj");
    assert!(example_path.is_file(), "体态打卡助手.eproj must exist");
    let resolved = ResolvedInput::load(&example_path).expect("load example eproj");
    let spec = load_real_spec();

    let kt = compile_input(&resolved, Target::Android, &spec)
        .unwrap_or_else(|r| panic!("compile real example for Android:\n{}", r.render_all()));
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

    let ets = compile_input(&resolved, Target::Harmony, &spec)
        .unwrap_or_else(|r| panic!("compile real example for Harmony:\n{}", r.render_all()));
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
