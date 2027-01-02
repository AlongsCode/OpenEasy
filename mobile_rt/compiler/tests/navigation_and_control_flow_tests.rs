//! Integration tests for multi-page navigation stacks and loop/branch control flow.

mod common;

use openeasy_mobilec::span::Target;
use openeasy_mobilec::{check_source, compile_source, parse_for_target};

use common::{assert_strict_arkts_hygiene, load_real_spec};

// ============================================================================
// 1. Multi-Page Navigation Stack
// ============================================================================

#[test]
fn multi_page_navigation_stack_kotlin_and_arkts_emits_backhandler_and_dispatch() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
.移动程序 多页演示, com.openeasy.mobile.multipage

@状态 当前页签, 整数型, 0
@状态 调试信息, 文本型, “”
@状态 栈深度, 整数型, 1

.子程序 打开详情
    进入页面 (“详情页”)
    调试信息 ＝ 取当前页面 ()
    栈深度 ＝ 取页面层数 ()

.子程序 打开设置
    进入页面 (“设置页”)
    栈深度 ＝ 取页面层数 ()

.子程序 返回上一页
    .局部变量 已返回, 逻辑型
    已返回 ＝ 返回上页 ()
    如果真 (已返回)
        栈深度 ＝ 取页面层数 ()
    如果真结束

.子程序 回到首页
    返回首页 ()
    栈深度 ＝ 取页面层数 ()

.子程序 切换页签
    .参数 索引, 整数型
    当前页签 ＝ 索引

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ “首页 · 层数: ” + 到文本 (取页面层数 ()), 样式 ＝ “标题”)
        主操作按钮 (文字 ＝ “进入详情页”, 点击 ＝ 打开详情)
    结束滚动区域
    底部悬浮玻璃导航栏 (当前索引 ＝ 当前页签, 切换回调 ＝ 切换页签, 项目 ＝ “首页|发现”)
@结束页面

@页面 详情页
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ “当前页: ” + 取当前页面 (), 样式 ＝ “标题”)
        主操作按钮 (文字 ＝ “前往设置”, 点击 ＝ 打开设置)
        胶囊标签 (文字 ＝ “返回上页”, 点击 ＝ 返回上页)
    结束滚动区域
@结束页面

@页面 设置页
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ “应用设置”, 样式 ＝ “标题”)
        胶囊标签 (文字 ＝ “返回上页”, 点击 ＝ 返回上一页)
        胶囊标签 (文字 ＝ “返回首页”, 点击 ＝ 返回首页)
    结束滚动区域
@结束页面
"#;

    let kt = compile_source(src, Target::Android, &spec, "multipage.ez").expect("compile kotlin");
    assert!(kt.contains("import androidx.activity.compose.BackHandler"));
    assert!(kt.contains("import androidx.compose.runtime.mutableStateListOf"));
    // Mixed dock (主页面) and non-dock (详情页/设置页) pages must import BOTH Scaffold and statusBarsPadding
    assert!(kt.contains("import androidx.compose.material3.Scaffold"));
    assert!(kt.contains("import androidx.compose.foundation.layout.statusBarsPadding"));
    assert!(kt.contains("val 页面栈 = mutableStateListOf(\"主页面\")"));
    assert!(kt.contains("fun 进入页面(页名: String)"));
    assert!(kt.contains("fun 返回上页(): Boolean"));
    assert!(kt.contains("fun 返回首页()"));
    assert!(kt.contains("fun 取当前页面(): String"));
    assert!(kt.contains("fun 取页面层数(): Int"));
    assert!(kt.contains("BackHandler(enabled = state.页面栈.size > 1) {"));
    assert!(kt.contains("state.返回上页()"));
    assert!(kt.contains("when (state.取当前页面()) {"));
    assert!(kt.contains("\"主页面\" -> {"));
    assert!(kt.contains("\"详情页\" -> {"));
    assert!(kt.contains("\"设置页\" -> {"));
    assert!(kt.contains("onClick = { state.返回上页() }"));
    assert!(kt.contains("onClick = { state.返回首页() }"));
    assert!(kt.contains("(state.取页面层数()).toString()"));
    assert!(!kt.contains("Color(0x"));

    let ets = compile_source(src, Target::Harmony, &spec, "multipage.ez").expect("compile arkts");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 页面栈: string[] = ['主页面'];"));
    assert!(ets.contains("private 进入页面(页名: string): void"));
    assert!(ets.contains("this.页面栈 = [...this.页面栈, 页名];"));
    assert!(ets.contains("private 返回上页(): boolean"));
    assert!(ets.contains("this.页面栈 = this.页面栈.slice(0, -1);"));
    assert!(ets.contains("private 返回首页(): void"));
    assert!(ets.contains("private 取当前页面(): string"));
    assert!(ets.contains("private 取页面层数(): number"));
    assert!(ets.contains("onBackPress(): boolean"));
    assert!(ets.contains("if (this.取当前页面() === '主页面') {"));
    assert!(ets.contains("} else if (this.取当前页面() === '详情页') {"));
    assert!(ets.contains("} else if (this.取当前页面() === '设置页') {"));
    assert!(ets.contains("this.进入页面('详情页');"));
    assert!(ets.contains("this.返回上页();"));
    assert!(ets.contains("this.返回首页();"));
}

#[test]
fn single_page_without_nav_omits_navigation_stack_and_backhandler() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 计数, 整数型, 0
.子程序 加一
    计数 ＝ 计数 + 1
@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ 到文本 (计数), 样式 ＝ “标题”)
        主操作按钮 (文字 ＝ “+1”, 点击 ＝ 加一)
    结束滚动区域
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "single.ez").expect("kt");
    assert!(!kt.contains("BackHandler"));
    assert!(!kt.contains("mutableStateListOf"));
    assert!(!kt.contains("页面栈"));
    assert!(!kt.contains("when (state.取当前页面())"));

    let ets = compile_source(src, Target::Harmony, &spec, "single.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(!ets.contains("页面栈"));
    assert!(!ets.contains("onBackPress"));
    assert!(!ets.contains("this.取当前页面()"));
}

#[test]
fn single_page_using_nav_builtin_still_emits_stack() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 页名, 文本型, “”
.子程序 初始化
    页名 ＝ 取当前页面 ()
@页面 首页
    文本 (内容 ＝ 页名 + 到文本 (取页面层数 ()), 样式 ＝ “正文”)
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "single_nav.ez").expect("kt");
    assert!(kt.contains("val 页面栈 = mutableStateListOf(\"首页\")"));
    assert!(kt.contains("BackHandler(enabled = state.页面栈.size > 1)"));
    assert!(!kt.contains("when (state.取当前页面())"));

    let ets = compile_source(src, Target::Harmony, &spec, "single_nav.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 页面栈: string[] = ['首页'];"));
    assert!(ets.contains("this.页名 = this.取当前页面();"));
    assert!(!ets.contains("else if (this.取当前页面()"));
}

#[test]
fn multi_page_with_zero_states_and_zero_subroutines_still_emits_state_holder() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@页面 首页
    主操作按钮 (文字 ＝ “去第二页”, 点击 ＝ 进入页面 (“第二页”))
@结束页面
@页面 第二页
    主操作按钮 (文字 ＝ “返回”, 点击 ＝ 返回上页)
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "stateless_nav.ez").expect("kt");
    assert!(kt.contains("private class GeneratedMobileAppState"));
    assert!(kt.contains("val state = remember { GeneratedMobileAppState() }"));
    assert!(kt.contains("BackHandler(enabled = state.页面栈.size > 1)"));
    assert!(kt.contains("onClick = { state.进入页面(\"第二页\") }"));
    assert!(kt.contains("onClick = { state.返回上页() }"));

    let ets = compile_source(src, Target::Harmony, &spec, "stateless_nav.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("点击回调: (): void => { this.进入页面('第二页'); }"));
    assert!(ets.contains("点击回调: (): void => { this.返回上页(); }"));
}

#[test]
fn checker_rejects_missing_navigation_target_page_and_bad_arity() {
    let spec = load_real_spec();

    let missing_page = r#"
.版本 2
.子程序 跳转
    进入页面 (“不存在的详情页”)
@页面 主页面
    文本 (内容 ＝ “首页”, 样式 ＝ “标题”)
@结束页面
"#;
    let errs = check_source(missing_page, Target::Android, &spec).unwrap_err();
    assert_eq!(errs.len(), 1);
    assert!(errs[0].message.contains("不存在的详情页"));
    assert!(errs[0]
        .hint
        .as_deref()
        .unwrap_or("")
        .contains("主页面"));

    let bad_arity = r#"
.版本 2
.子程序 测试
    进入页面 ()
    返回上页 (1)
@页面 主页面
    文本 (内容 ＝ “首页”, 样式 ＝ “标题”)
@结束页面
"#;
    let arity_errs = check_source(bad_arity, Target::Harmony, &spec).unwrap_err();
    assert_eq!(arity_errs.len(), 2);
    assert!(arity_errs[0].message.contains("进入页面"));
    assert!(arity_errs[1].message.contains("返回上页"));

    // Dynamic page name variable is permitted statically
    let dynamic_nav = r#"
.版本 2
@状态 目标页, 文本型, “主页面”
.子程序 跳转
    进入页面 (目标页)
@页面 主页面
    文本 (内容 ＝ “首页”, 样式 ＝ “标题”)
@结束页面
"#;
    assert!(check_source(dynamic_nav, Target::Android, &spec).is_ok());
    assert!(check_source(dynamic_nav, Target::Harmony, &spec).is_ok());
}

// ============================================================================
// 2. Complete Control Flow (`判断循环首/尾`, `跳出循环`, `到循环尾`, flat `否则如果`)
// ============================================================================

#[test]
fn while_loop_break_and_continue_emit_clean_kotlin_and_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 总和, 整数型, 0
.子程序 求奇数和
    .局部变量 索引, 整数型, 0
    判断循环首 (索引 < 20)
        索引 ＝ 索引 + 1
        如果真 (索引 % 2 ＝ 0)
            到循环尾 ()
        如果真结束
        如果真 (索引 > 11)
            跳出循环
        如果真结束
        总和 ＝ 总和 + 索引
    判断循环尾 ()

.子程序 无括号循环测试
    .局部变量 步数, 整数型, 0
    判断循环首 步数 < 5
        步数 ＝ 步数 + 1
        如果真 (步数 ＝ 2)
            到循环尾
        如果真结束
        如果真 (步数 ＝ 4)
            跳出循环 ()
        如果真结束
    判断循环尾
"#;
    let kt = compile_source(src, Target::Android, &spec, "while.ez").expect("kt");
    assert!(kt.contains("while (索引 < 20) {"));
    assert!(kt.contains("continue"));
    assert!(kt.contains("break"));
    assert!(kt.contains("while (步数 < 5) {"));

    let ets = compile_source(src, Target::Harmony, &spec, "while.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("while (索引 < 20) {"));
    assert!(ets.contains("continue;"));
    assert!(ets.contains("break;"));
    assert!(ets.contains("while (步数 < 5) {"));

    let prog = parse_for_target(src, Target::Android).expect("ast");
    let dump = prog.format_ast();
    assert!(dump.contains("While ("));
    assert!(dump.contains("Continue"));
    assert!(dump.contains("Break"));
}

#[test]
fn flat_else_if_chain_emits_no_nested_else_if_blocks() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 评级, 文本型, “”
.子程序 分级
    .参数 分数, 整数型
    如果 (分数 >= 95)
        评级 ＝ “A+”
    否则如果 (分数 >= 85)
        评级 ＝ “A”
    否则如果 (分数 >= 75)
        评级 ＝ “B+”
    否则
        评级 ＝ “C”
    如果结束

.子程序 无默认分支
    .参数 分数, 整数型
    如果 (分数 >= 90)
        评级 ＝ “优”
    否则如果 (分数 >= 60)
        评级 ＝ “良”
    如果结束
"#;
    let kt = compile_source(src, Target::Android, &spec, "elseif.ez").expect("kt");
    assert!(kt.contains("} else if (分数 >= 85) {"));
    assert!(kt.contains("} else if (分数 >= 75) {"));
    assert!(kt.contains("} else if (分数 >= 60) {"));
    assert!(
        !kt.contains("} else {\n            if ("),
        "Kotlin must emit flat else-if, not nested else {{ if }}:\n{kt}"
    );

    let ets = compile_source(src, Target::Harmony, &spec, "elseif.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("} else if (分数 >= 85) {"));
    assert!(ets.contains("} else if (分数 >= 75) {"));
    assert!(ets.contains("} else if (分数 >= 60) {"));
    assert!(
        !ets.contains("} else {\n      if ("),
        "ArkTS must emit flat else-if, not nested else {{ if }}:\n{ets}"
    );
}

#[test]
fn nested_while_and_count_loops_with_delay_emit_async_correctly() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 进度, 整数型, 0
.子程序 轮询更新
    .局部变量 轮次, 整数型, 0
    判断循环首 (轮次 < 3)
        轮次 ＝ 轮次 + 1
        延时 (100)
        进度 ＝ 轮次 * 30
    判断循环尾 ()
"#;
    let kt = compile_source(src, Target::Android, &spec, "async_while.ez").expect("kt");
    assert!(kt.contains("scope.launch {"));
    assert!(kt.contains("while (轮次 < 3) {"));
    assert!(kt.contains("EAsync.延时(100L)"));

    let ets = compile_source(src, Target::Harmony, &spec, "async_while.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("private async 轮询更新(): Promise<void>"));
    assert!(ets.contains("await EAsync.延时(100);"));
}

#[test]
fn checker_rejects_break_and_continue_outside_loops() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
.子程序 非法控制流
    如果真 (真)
        跳出循环 ()
        到循环尾
    如果真结束
"#;
    let errs = check_source(src, Target::Android, &spec).unwrap_err();
    assert_eq!(errs.len(), 2);
    assert!(errs[0].message.contains("跳出循环"));
    assert!(errs[1].message.contains("到循环尾"));
}

#[test]
fn parser_rejects_unclosed_while_and_stray_while_end() {
    let unclosed = ".版本 2\n.子程序 死循环\n    判断循环首 (真)\n        返回 ()\n";
    let errs = parse_for_target(unclosed, Target::Android).unwrap_err();
    assert!(errs.iter().any(|d| d.message.contains("判断循环尾")));

    let stray = ".版本 2\n.子程序 孤立尾\n    判断循环尾 ()\n";
    let errs2 = parse_for_target(stray, Target::Android).unwrap_err();
    assert!(errs2.iter().any(|d| d.message.contains("判断循环尾")));
}
