//! Foundation hardening & edge-case test suite for `openeasy-mobilec`.
//!
//! Covers:
//! 1. Multi-page navigation stack (`进入页面`, `返回上页`, `返回首页`, `取当前页面`, `取页面层数`)
//! 2. Multi-file `*.eproj` module discovery (`sourceDir` scanning & merging)
//! 3. Complete control flow (`判断循环首/尾`, `跳出循环`, `到循环尾`, flat `否则如果`)
//! 4. Interactive form controls & dynamic list rendering (`输入框`, `开关`, `滑块`, `文本列表`, `整数列表`, `循环渲染`)
//! 5. `(实验性)` experimental target metadata in `inspect`
//! 6. Real workspace examples regression & negative/fuzz/malformed input resilience

use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

use openeasy_mobilec::checker::CoreSpec;
use openeasy_mobilec::json::{parse_json, parse_jsonc, JsonValue};
use openeasy_mobilec::lexer::tokenize;
use openeasy_mobilec::parser::parse;
use openeasy_mobilec::preprocess::preprocess;
use openeasy_mobilec::project::{E26MobileProject, ProjectTarget};
use openeasy_mobilec::span::Target;
use openeasy_mobilec::ui_ez::parse_ui_ez_for_target;
use openeasy_mobilec::{
    check_input, check_source, compile_input, compile_source, parse_for_target, ResolvedInput,
};

fn load_real_spec() -> CoreSpec {
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    CoreSpec::load_from_file(&spec_path).expect("mobile_core.json should load cleanly")
}

fn temp_test_dir(name: &str) -> PathBuf {
    let dir = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("target")
        .join(format!("foundation_{name}_tmp"));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).expect("create temp test dir");
    dir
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

fn assert_strict_arkts_hygiene(ets: &str) {
    assert!(
        !contains_word(ets, "any"),
        "Generated ArkTS must contain ZERO `any`:\n{ets}"
    );
    assert!(
        !contains_word(ets, "unknown"),
        "Generated ArkTS must contain ZERO `unknown`:\n{ets}"
    );
    assert!(
        !contains_word(ets, "var"),
        "Generated ArkTS must contain ZERO `var`:\n{ets}"
    );
    assert!(
        !ets.contains("for (") || !ets.contains(" in "),
        "Generated ArkTS must not emit `for..in`:\n{ets}"
    );
    assert!(
        !ets.contains("'#"),
        "Generated ArkTS must not contain hardcoded hex colors:\n{ets}"
    );
    assert_balanced_delimiters(ets);
}

fn assert_balanced_delimiters(code: &str) {
    let chars: Vec<char> = code.chars().collect();
    let mut stack: Vec<char> = Vec::new();
    let mut i = 0;
    let mut in_single = false;
    let mut in_double = false;
    let mut in_template = false;
    let mut template_brace_depths: Vec<usize> = Vec::new();

    while i < chars.len() {
        let ch = chars[i];
        let next = chars.get(i + 1).copied();

        if !in_single && !in_double && !in_template && ch == '/' && next == Some('/') {
            while i < chars.len() && chars[i] != '\n' {
                i += 1;
            }
            continue;
        }
        if in_single {
            if ch == '\\' {
                i += 2;
                continue;
            }
            if ch == '\'' {
                in_single = false;
            }
            i += 1;
            continue;
        }
        if in_double {
            if ch == '\\' {
                i += 2;
                continue;
            }
            if ch == '"' {
                in_double = false;
            }
            i += 1;
            continue;
        }
        if in_template {
            if ch == '\\' {
                i += 2;
                continue;
            }
            if ch == '`' {
                in_template = false;
                i += 1;
                continue;
            }
            if ch == '$' && next == Some('{') {
                template_brace_depths.push(stack.len());
                stack.push('{');
                in_template = false;
                i += 2;
                continue;
            }
            i += 1;
            continue;
        }

        match ch {
            '\'' => in_single = true,
            '"' => in_double = true,
            '`' => in_template = true,
            '{' | '(' | '[' => stack.push(ch),
            '}' => {
                assert_eq!(
                    stack.pop(),
                    Some('{'),
                    "Unbalanced '}}' in generated code:\n{code}"
                );
                if template_brace_depths.last().copied() == Some(stack.len()) {
                    template_brace_depths.pop();
                    in_template = true;
                }
            }
            ')' => {
                assert_eq!(
                    stack.pop(),
                    Some('('),
                    "Unbalanced ')' in generated code:\n{code}"
                );
            }
            ']' => {
                assert_eq!(
                    stack.pop(),
                    Some('['),
                    "Unbalanced ']' in generated code:\n{code}"
                );
            }
            _ => {}
        }
        i += 1;
    }

    assert!(!in_single, "Unclosed single-quoted string:\n{code}");
    assert!(!in_double, "Unclosed double-quoted string:\n{code}");
    assert!(!in_template, "Unclosed template literal:\n{code}");
    assert!(
        stack.is_empty(),
        "Unclosed delimiters {:?} in generated code:\n{code}",
        stack
    );
}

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
    assert!(
        errs[0]
            .hint
            .as_deref()
            .unwrap_or("")
            .contains("主页面")
    );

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
// 2. Multi-File `*.eproj` Module Discovery
// ============================================================================

#[test]
fn multifile_eproj_discovers_and_merges_extra_ez_and_ui_ez_deterministically() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("multifile_ok");
    fs::create_dir_all(tmp.join("src/helpers")).expect("mkdir helpers");
    fs::create_dir_all(tmp.join("src/pages")).expect("mkdir pages");

    let eproj = r#"{
      "standard": "e26",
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
          "standard": "e26",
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

    // Deliberately malformed / duplicate files inside hidden dirs MUST be skipped!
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
          "standard": "e26",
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
          "standard": "e26",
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
          "standard": "e26",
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

    let proj = E26MobileProject::load_from_file(&eproj_path).expect("load eproj");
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

// ============================================================================
// 3. Complete Control Flow (`判断循环首/尾`, `跳出循环`, `到循环尾`, flat `否则如果`)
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

// ============================================================================
// 4. Interactive Form Controls, List Types & Dynamic List Rendering
// ============================================================================

#[test]
fn form_controls_input_switch_slider_emit_exact_kotlin_and_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
.移动程序 表单工作台, com.openeasy.mobile.forms

@状态 用户名, 文本型, “”
@状态 开启提醒, 逻辑型, 真
@状态 目标阈值, 小数型, 42.5

.子程序 更新用户名
    .参数 新文本, 文本型
    用户名 ＝ 新文本

.子程序 切换提醒
    .参数 已打开, 逻辑型
    开启提醒 ＝ 已打开

.子程序 更新阈值
    .参数 新数值, 小数型
    目标阈值 ＝ 新数值

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        输入框 (
            内容 ＝ 用户名,
            变更回调 ＝ 更新用户名,
            标签 ＝ “账户名称”,
            占位提示 ＝ “请输入用户名”,
            密码模式 ＝ 假
        )
        开关 (
            已开启 ＝ 开启提醒,
            切换回调 ＝ 切换提醒,
            标签 ＝ “每日体态提醒”,
            副标题 ＝ “每晚 20:00 推送拉伸计划”
        )
        滑块 (
            当前值 ＝ 目标阈值,
            变更回调 ＝ 更新阈值,
            最小值 ＝ 0.0,
            最大值 ＝ 100.0,
            标签 ＝ “告警阈值”,
            单位 ＝ “°”
        )
    结束滚动区域
@结束页面
"#;

    let kt = compile_source(src, Target::Android, &spec, "forms.ez").expect("kt forms");
    assert!(!kt.contains("Color(0x"));
    assert!(kt.contains("E输入框("));
    assert!(kt.contains("内容 = state.用户名,"));
    assert!(kt.contains("变更回调 = { v -> state.更新用户名(v) },"));
    assert!(kt.contains("标签 = \"账户名称\","));
    assert!(kt.contains("占位提示 = \"请输入用户名\","));
    assert!(kt.contains("密码模式 = false,"));
    assert!(kt.contains("E开关("));
    assert!(kt.contains("已开启 = state.开启提醒,"));
    assert!(kt.contains("切换回调 = { v -> state.切换提醒(v) },"));
    assert!(kt.contains("副标题 = \"每晚 20:00 推送拉伸计划\","));
    assert!(kt.contains("E滑块("));
    assert!(kt.contains("当前值 = (state.目标阈值).toFloat(),"));
    assert!(kt.contains("变更回调 = { v -> state.更新阈值(v) },"));
    assert!(kt.contains("最小值 = (0.0).toFloat(),"));
    assert!(kt.contains("最大值 = (100.0).toFloat(),"));
    assert!(kt.contains("单位 = \"°\","));

    let ets = compile_source(src, Target::Harmony, &spec, "forms.ez").expect("ets forms");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("  E输入框,"));
    assert!(ets.contains("  E开关,"));
    assert!(ets.contains("  E滑块,"));
    assert!(ets.contains("E输入框({"));
    assert!(ets.contains("变更回调: (v: string): void => { this.更新用户名(v); },"));
    assert!(ets.contains("E开关({"));
    assert!(ets.contains("切换回调: (v: boolean): void => { this.切换提醒(v); },"));
    assert!(ets.contains("E滑块({"));
    assert!(ets.contains("变更回调: (v: number): void => { this.更新阈值(v); },"));
}

#[test]
fn form_controls_work_inside_canonical_e26_ui_ez() {
    let spec = load_real_spec();
    let tmp = temp_test_dir("uiez_forms");
    fs::create_dir_all(tmp.join("src")).expect("mkdir src");

    let eproj_path = tmp.join("FormsUiEz.eproj");
    fs::write(
        &eproj_path,
        r#"{
          "standard": "e26",
          "name": "UI表单工程",
          "target": "MobileApp",
          "sourceDir": "src",
          "entry": { "source": "src/主页面.win.ez", "ui": "src/主页面.ui.ez" }
        }"#,
    )
    .expect("write eproj");

    fs::write(
        tmp.join("src/主页面.win.ez"),
        r#"
.版本 2
@状态 密码, 文本型, “”
@状态 自动同步, 逻辑型, 假
@状态 灵敏度, 整数型, 50
.子程序 改密码
    .参数 值, 文本型
    密码 ＝ 值
.子程序 改同步
    .参数 开, 逻辑型
    自动同步 ＝ 开
.子程序 改灵敏度
    .参数 值, 整数型
    灵敏度 ＝ 值
"#,
    )
    .expect("write win.ez");

    fs::write(
        tmp.join("src/主页面.ui.ez"),
        r#"
@后端: mobile
页面 主页面 {
    滚动区域 容器 {
        输入框 密码框 {
            内容: 密码
            变更回调: 改密码
            标签: "登录密码"
            占位提示: "请输入密码"
            密码模式: 真
        }
        开关 同步开关 {
            已开启: 自动同步
            切换回调: 改同步
            标签: "自动云同步"
        }
        滑块 灵敏度条 {
            当前值: 灵敏度
            变更回调: 改灵敏度
            最小值: 0
            最大值: 100
            标签: "传感器灵敏度"
            单位: "%"
        }
    }
}
"#,
    )
    .expect("write ui.ez");

    let resolved = ResolvedInput::load(&eproj_path).expect("load");
    let kt = compile_input(&resolved, Target::Android, &spec).expect("kt");
    assert!(kt.contains("密码模式 = true,"));
    // Slider callback taking `整数型` gets safe `.toInt()` coercion!
    assert!(kt.contains("变更回调 = { v -> state.改灵敏度(v.toInt()) },"));

    let ets = compile_input(&resolved, Target::Harmony, &spec).expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("密码模式: true,"));
    assert!(ets.contains("变更回调: (v: number): void => { this.改灵敏度(v); },"));

    let _ = fs::remove_dir_all(&tmp);
}

#[test]
fn string_list_and_int_list_states_locals_literals_and_reassignment() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 待办列表, 文本列表, ["靠墙站立", "收下巴激活"]
@状态 历史分值, 整数列表, [88, 92, 95]
@状态 空标签, 文本列表, 空列表

.子程序 重置列表
    .局部变量 临时文本, 文本列表, ["甲", "乙"]
    .局部变量 临时整数, 整数列表
    待办列表 ＝ ["核心稳定"]
    空标签 ＝ 空列表
    历史分值 ＝ [90, 96]
"#;

    let kt = compile_source(src, Target::Android, &spec, "lists.ez").expect("kt lists");
    assert!(kt.contains("import androidx.compose.runtime.mutableStateListOf"));
    assert!(kt.contains("val 待办列表 = mutableStateListOf<String>(\"靠墙站立\", \"收下巴激活\")"));
    assert!(kt.contains("val 历史分值 = mutableStateListOf<Int>(88, 92, 95)"));
    assert!(kt.contains("val 空标签 = mutableStateListOf<String>()"));
    assert!(kt.contains("var 临时文本: MutableList<String> = mutableListOf(\"甲\", \"乙\")"));
    assert!(kt.contains("var 临时整数: MutableList<Int> = mutableListOf<Int>()"));
    assert!(kt.contains("待办列表.clear()"));
    assert!(kt.contains("待办列表.addAll(listOf(\"核心稳定\"))"));
    assert!(kt.contains("空标签.clear()"));
    assert!(kt.contains("历史分值.addAll(listOf(90, 96))"));

    let ets = compile_source(src, Target::Harmony, &spec, "lists.ez").expect("ets lists");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 待办列表: string[] = ['靠墙站立', '收下巴激活'];"));
    assert!(ets.contains("@State 历史分值: number[] = [88, 92, 95];"));
    assert!(ets.contains("@State 空标签: string[] = [];"));
    assert!(ets.contains("let 临时文本: string[] = ['甲', '乙'];"));
    assert!(ets.contains("let 临时整数: number[] = [];"));
    assert!(ets.contains("this.待办列表 = ['核心稳定'];"));
    assert!(ets.contains("this.空标签 = [];"));
}

#[test]
fn for_each_rendering_binds_local_item_in_kotlin_and_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 待办列表, 文本列表, ["肩胛复位", "胸肌拉伸"]
@状态 得分记录, 整数列表, [85, 92]
@状态 选中项, 文本型, “”

.子程序 选择条目
    .参数 名称, 文本型
    选中项 ＝ 名称

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 10)
        循环渲染 (列表 ＝ 待办列表, 项名 ＝ “条目”)
            液态玻璃卡片 (圆角 ＝ 18, 内边距 ＝ 12)
                文本 (内容 ＝ 条目, 样式 ＝ “副标题”)
                胶囊标签 (文字 ＝ 条目, 高亮 ＝ 条目 ＝ 选中项, 点击 ＝ 选择条目 (条目))
            结束液态玻璃卡片
        结束循环渲染
        循环渲染 (列表 ＝ 得分记录, 项名 ＝ “分值”)
            文本 (内容 ＝ 分值, 样式 ＝ “数字”)
        结束循环渲染
    结束滚动区域
@结束页面
"#;

    let kt = compile_source(src, Target::Android, &spec, "foreach.ez").expect("kt foreach");
    assert!(kt.contains("for (条目 in state.待办列表) {"));
    assert!(kt.contains("Text(text = 条目,"));
    assert!(!kt.contains("state.条目"));
    assert!(kt.contains("onClick = { state.选择条目(条目) }"));
    assert!(kt.contains("for (分值 in state.得分记录) {"));
    assert!(kt.contains("Text(text = (分值).toString(),"));

    let ets = compile_source(src, Target::Harmony, &spec, "foreach.ez").expect("ets foreach");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("ForEach(this.待办列表, (条目: string, _oeIdx: number) => {"));
    assert!(ets.contains("Text(条目)"));
    assert!(!ets.contains("this.条目"));
    assert!(ets.contains("点击回调: (): void => { this.选择条目(条目); }"));
    assert!(ets.contains("}, (条目: string, _oeIdx: number): string => `${_oeIdx}_${条目}`)"));
    assert!(ets.contains("ForEach(this.得分记录, (分值: number, _oeIdx: number) => {"));
    assert!(ets.contains("Text(String(分值))"));
}

#[test]
fn nested_for_each_rendering_avoids_index_shadowing_in_arkts() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 分类列表, 文本列表, ["上午", "下午"]
@状态 动作列表, 文本列表, ["收下巴", "靠墙天使"]

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        循环渲染 (列表 ＝ 分类列表, 项名 ＝ “分类”)
            纵向布局 (间距 ＝ 6)
                文本 (内容 ＝ 分类, 样式 ＝ “副标题”)
                循环渲染 (列表 ＝ 动作列表, 项名 ＝ “动作”)
                    文本 (内容 ＝ 分类 + “ - ” + 动作, 样式 ＝ “正文”)
                结束循环渲染
            结束纵向布局
        结束循环渲染
    结束滚动区域
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "nested_for.ez").expect("kt");
    assert!(kt.contains("for (分类 in state.分类列表) {"));
    assert!(kt.contains("for (动作 in state.动作列表) {"));
    assert!(kt.contains("分类 + \" - \" + 动作"));

    let ets = compile_source(src, Target::Harmony, &spec, "nested_for.ez").expect("ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("(分类: string, _oeIdx: number) => {"));
    assert!(ets.contains("(动作: string, _oeIdx1: number) => {"));
    assert!(ets.contains("`${_oeIdx1}_${动作}`"));
    assert!(ets.contains("`${_oeIdx}_${分类}`"));
}

#[test]
fn list_only_state_app_omits_unused_kotlin_state_delegates() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 标签列表, 文本列表, 空列表
@页面 主页面
    循环渲染 (列表 ＝ 标签列表, 项名 ＝ “项”)
        文本 (内容 ＝ 项)
    结束循环渲染
@结束页面
"#;
    let kt = compile_source(src, Target::Android, &spec, "list_only.ez").expect("kt");
    assert!(kt.contains("import androidx.compose.runtime.mutableStateListOf"));
    assert!(!kt.contains("import androidx.compose.runtime.getValue"));
    assert!(!kt.contains("import androidx.compose.runtime.setValue"));
}

#[test]
fn checker_validates_form_callbacks_and_loop_render_missing_list() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 文字, 文本型, “”
@状态 开, 逻辑型, 假
@状态 值, 小数型, 10.0

@页面 主页面
    输入框 (内容 ＝ 文字, 变更回调 ＝ 缺失输入回调)
    开关 (已开启 ＝ 开, 切换回调 ＝ 缺失开关回调)
    滑块 (当前值 ＝ 值, 变更回调 ＝ 缺失滑块回调)
    循环渲染 (项名 ＝ “项”)
        文本 (内容 ＝ 项)
    结束循环渲染
@结束页面
"#;
    let errs = check_source(src, Target::Android, &spec).unwrap_err();
    assert_eq!(errs.len(), 4);
    assert!(errs[0].message.contains("缺失输入回调"));
    assert!(errs[1].message.contains("缺失开关回调"));
    assert!(errs[2].message.contains("缺失滑块回调"));
    assert!(errs[3].message.contains("循环渲染"));
}

// ============================================================================
// 5. `(实验性)` Experimental Target Metadata in `inspect`
// ============================================================================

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
              "standard": "e26",
              "name": "实验目标演示",
              "target": "{raw_target}",
              "entry": {{ "source": "src/主程序.ez" }}
            }}"#
        );
        let proj = E26MobileProject::parse_jsonc(&jsonc, Path::new("demo/App.eproj"))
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
          "standard": "e26",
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

// ============================================================================
// 6. Real Workspace Examples 100% Backward Compatibility
// ============================================================================

#[test]
fn all_three_real_workspace_examples_compile_cleanly_for_both_targets() {
    let spec = load_real_spec();
    let examples_root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../examples");
    let candidates = [
        examples_root.join("体态打卡助手/主程序.e.txt"),
        examples_root.join("易镜体态实验室/易镜体态实验室.eproj"),
        examples_root.join("外部库直调演示/外部库直调演示.eproj"),
    ];

    for path in candidates {
        if !path.is_file() {
            continue;
        }
        let resolved = ResolvedInput::load(&path)
            .unwrap_or_else(|e| panic!("failed to load example {}: {e}", path.display()));

        let kt = compile_input(&resolved, Target::Android, &spec).unwrap_or_else(|r| {
            panic!(
                "Android compile failed for {}:\n{}",
                path.display(),
                r.render_all()
            )
        });
        assert!(!kt.contains("Color(0x"));
        assert!(!kt.contains("BackHandler")); // all 3 existing examples are single-page!
        assert!(
            !kt.contains("} else {\n            if ("),
            "Flat else-if expected in {}:\n{kt}",
            path.display()
        );

        let ets = compile_input(&resolved, Target::Harmony, &spec).unwrap_or_else(|r| {
            panic!(
                "Harmony compile failed for {}:\n{}",
                path.display(),
                r.render_all()
            )
        });
        assert_strict_arkts_hygiene(&ets);
        assert!(!ets.contains("onBackPress"));
    }
}

// ============================================================================
// 7. Negative, Malformed & Fuzz Resilience Tests
// ============================================================================

#[test]
fn rejects_unclosed_braces_in_ui_ez_without_panicking() {
    let src = r#"
@后端: mobile
页面 主页面 {
    滚动区域 主滚动区 {
        液态玻璃卡片 卡片 {
            文本 标题 { 内容: "未闭合"
"#;
    let errs = parse_ui_ez_for_target(src, Target::Android).unwrap_err();
    assert!(!errs.is_empty());
    assert!(errs.iter().any(|d| d.message.contains("未闭合")));
}

#[test]
fn rejects_unclosed_strings_chinese_and_ascii_and_list_brackets() {
    let unclosed_cn = ".版本 2\n@状态 文本, 文本型, “未闭合中文引号\n";
    let errs1 = parse_for_target(unclosed_cn, Target::Android).unwrap_err();
    assert!(errs1.iter().any(|d| d.message.contains("未闭合")));

    let unclosed_ascii = ".版本 2\n@状态 文本, 文本型, \"unterminated ascii\n";
    let errs2 = parse_for_target(unclosed_ascii, Target::Android).unwrap_err();
    assert!(errs2.iter().any(|d| d.message.contains("未闭合")));

    let unclosed_list = ".版本 2\n@状态 列表, 文本列表, [\"a\", \"b\"\n";
    let errs3 = parse_for_target(unclosed_list, Target::Android).unwrap_err();
    assert!(errs3.iter().any(|d| d.message.contains("右方括号")));
}

#[test]
fn rejects_malformed_eproj_json_and_invalid_targets_cleanly() {
    let bad_json = "{ \"name\": \"broken\", ";
    assert!(E26MobileProject::parse_jsonc(bad_json, Path::new("bad.eproj")).is_err());

    let wrong_root = "[\"not\", \"an\", \"object\"]";
    let err = E26MobileProject::parse_jsonc(wrong_root, Path::new("bad.eproj")).unwrap_err();
    assert!(err.contains("JSON 对象"));

    let bad_target = r#"{ "standard": "e26", "target": "Win32Exe", "entry": { "source": "a.ez" } }"#;
    let err2 = E26MobileProject::parse_jsonc(bad_target, Path::new("bad.eproj")).unwrap_err();
    assert!(err2.contains("Win32Exe"));

    let bad_standard = r#"{ "standard": "e99", "entry": { "source": "a.ez" } }"#;
    let err3 = E26MobileProject::parse_jsonc(bad_standard, Path::new("bad.eproj")).unwrap_err();
    assert!(err3.contains("e99"));
}

#[test]
fn rejects_non_mobile_ui_ez_backends_win32_and_algui() {
    for backend in ["win32", "algui", "Win32", "web"] {
        let src = format!("@后端: {backend}\n页面 主页面 {{\n    文本 t {{ 内容: \"hi\" }}\n}}\n");
        let errs = parse_ui_ez_for_target(&src, Target::Android).unwrap_err();
        assert!(
            errs.iter().any(|d| d.message.contains(backend)),
            "Expected backend rejection for {backend}: {:?}",
            errs
        );
    }
}

#[test]
fn rejects_duplicate_page_state_subroutine_and_state_sub_collision() {
    let spec = load_real_spec();
    let src = r#"
.版本 2
@状态 名称, 文本型, “a”
@状态 名称, 文本型, “b”

.子程序 名称
    返回 ()

.子程序 动作
    返回 ()

.子程序 动作
    返回 ()

@页面 首页
    文本 (内容 ＝ “1”)
@结束页面

@页面 首页
    文本 (内容 ＝ “2”)
@结束页面
"#;
    let errs = check_source(src, Target::Android, &spec).unwrap_err();
    assert!(errs.iter().any(|d| d.message.contains("重复定义的状态变量 '名称'")));
    assert!(errs.iter().any(|d| d.message.contains("与已声明的 @状态 重名")));
    assert!(errs.iter().any(|d| d.message.contains("重复定义的子程序 '动作'")));
    assert!(errs.iter().any(|d| d.message.contains("重复定义的页面 '首页'")));
}

#[test]
fn handles_deeply_nested_conditionals_and_expressions_safely() {
    let spec = load_real_spec();
    let mut src = String::from(".版本 2\n@状态 分数, 整数型, 50\n@状态 标签, 文本型, “”\n.子程序 评定\n");
    src.push_str("    如果 (分数 >= 100)\n        标签 ＝ “S”\n");
    for level in (5..100).step_by(5).rev() {
        src.push_str(&format!(
            "    否则如果 (分数 >= {level})\n        标签 ＝ “L{level}”\n"
        ));
    }
    src.push_str("    否则\n        标签 ＝ “LOW”\n    如果结束\n");

    // Add 10-deep nested `#如果` preprocessor block
    for _ in 0..10 {
        src.push_str("#如果 平台 ＝ 安卓\n");
    }
    src.push_str("    分数 ＝ (((((1 + 2) * 3) - 4) + (5 * 6)))\n");
    for _ in 0..10 {
        src.push_str("#结束如果\n");
    }

    let kt = compile_source(&src, Target::Android, &spec, "deep.ez").expect("deep kt");
    assert_eq!(kt.matches("} else if (").count(), 19);
    assert!(!kt.contains("} else {\n            if ("));

    let ets = compile_source(&src, Target::Harmony, &spec, "deep.ez").expect("deep ets");
    assert_strict_arkts_hygiene(&ets);
    assert_eq!(ets.matches("} else if (").count(), 19);
}

#[test]
fn handles_weird_unicode_identifiers_fullwidth_punctuation_and_bom() {
    let spec = load_real_spec();
    let src = "\u{FEFF}.版本 2\r\n\
@状态 龍_αβγ_123，文本列表，［“你好”， “世界”］\r\n\
@状态 开关_Ω，逻辑型，真\r\n\
.子程序 更新_αβγ\r\n\
    .参数 新值，逻辑型\r\n\
    开关_Ω ＝ 新值\r\n\
@页面 頁面_主頁\r\n\
    滚动区域 （内边距 ＝ 16， 间距 ＝ 12）\r\n\
        开关 （已开启 ＝ 开关_Ω， 切换回调 ＝ 更新_αβγ， 标签 ＝ “全角符号测试”）\r\n\
        循环渲染 （列表 ＝ 龍_αβγ_123， 项名 ＝ “條目_α”）\r\n\
            文本 （内容 ＝ 條目_α）\r\n\
        结束循环渲染\r\n\
    结束滚动区域\r\n\
@结束页面\r\n";

    let kt = compile_source(src, Target::Android, &spec, "unicode.ez").expect("unicode kt");
    assert!(kt.contains("val 龍_αβγ_123 = mutableStateListOf<String>(\"你好\", \"世界\")"));
    assert!(kt.contains("for (條目_α in state.龍_αβγ_123) {"));
    assert!(kt.contains("fun 頁面_主頁()"));

    let ets = compile_source(src, Target::Harmony, &spec, "unicode.ez").expect("unicode ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 龍_αβγ_123: string[] = ['你好', '世界'];"));
    assert!(ets.contains("ForEach(this.龍_αβγ_123, (條目_α: string, _oeIdx: number) => {"));
}

#[test]
fn rejects_leaf_widget_with_children_in_ui_ez_for_new_form_widgets() {
    for widget in ["输入框", "开关", "滑块"] {
        let src = format!(
            "@后端: mobile\n页面 主页面 {{\n    {widget} 控件1 {{\n        文本 内嵌 {{ 内容: \"非法\" }}\n    }}\n}}\n"
        );
        let errs = parse_ui_ez_for_target(&src, Target::Android).unwrap_err();
        assert!(
            errs.iter().any(|d| d.message.contains("叶子组件")),
            "Expected leaf-widget child rejection for {widget}: {:?}",
            errs
        );
    }
}

#[test]
fn fuzz_malformed_inputs_never_panic_across_preprocess_lex_parse_ui_and_jsonc() {
    let adversarial_inputs = [
        "",
        "   \r\n\t\u{3000}",
        "\u{FEFF}",
        ".",
        "@",
        "#",
        "{",
        "}",
        "[",
        "]",
        "(",
        ")",
        "\"unterminated",
        "“未闭合",
        "/* unclosed comment",
        ".版本 abc\n.未知指令 123\n@未知注解 xxx\n",
        "#如果\n#否则\n#否则\n#结束如果\n#结束如果\n",
        ".条件判断开始 ()\n.条件默认\n.条件判断 (安卓)\n",
        ".子程序\n.参数\n.局部变量\n",
        ".子程序 坏\n    如果 (\n    否则如果 (\n    判断循环首 (\n    计次循环首 (\n",
        ".子程序 坏列表\n    x ＝ [1, , , ]\n    y ＝ [[[[[\n",
        "@页面\n    滚动区域 (内边距 ＝\n        结束液态玻璃卡片\n",
        "@页面 坏页\n    结束组件\n    未知 (a ＝ + * /)\n",
        "页面 { { { }}} :::: ====",
        "@后端: mobile\n页面 P { 文本 { 内容: } 滑块 { 最小值: [1, } }",
        "a ＝ 1 + + * / == != <= >= && || ! () [] {}",
        "跳出循环 (1, 2, 3)\n到循环尾 (\"bad\")\n",
        "{\"a\": [1, 2, 3,,,], \"b\": \"\\uZZZZ\"}",
        "{\"standard\": 123, \"target\": null, \"entry\": 42, \"externalBindings\": [\"bad\"]}",
        "\\u0000\x00\x07\x1b",
    ];

    for input in adversarial_inputs {
        let _ = preprocess(input, Target::Android);
        let _ = preprocess(input, Target::Harmony);
        if let Ok(tokens) = tokenize(input) {
            let _ = parse(&tokens);
        }
        let _ = parse_for_target(input, Target::Android);
        let _ = parse_ui_ez_for_target(input, Target::Harmony);
        let _ = parse_jsonc(input);
        let _ = E26MobileProject::parse_jsonc(input, Path::new("fuzz.eproj"));
    }
}

#[test]
fn strict_arkts_delimiter_and_hygiene_audit_across_all_new_features() {
    let spec = load_real_spec();
    let combined = r#"
.版本 2
.移动程序 全特性压力测试, com.openeasy.mobile.stress

@状态 深色模式, 逻辑型, 假
@状态 搜索词, 文本型, “”
@状态 启用过滤, 逻辑型, 真
@状态 最低分, 小数型, 70.0
@状态 训练项, 文本列表, ["靠墙收下巴", "胸椎伸展", "臀桥激活"]
@状态 历史分, 整数列表, [78, 86, 94]
@状态 统计文本, 文本型, “”

.子程序 初始化
    .局部变量 索引, 整数型, 0
    .局部变量 合格数, 整数型, 0
    判断循环首 (索引 < 10)
        索引 ＝ 索引 + 1
        如果真 (索引 ＝ 3)
            到循环尾 ()
        如果真结束
        如果 (索引 >= 8)
            跳出循环 ()
        否则如果 (索引 >= 5)
            合格数 ＝ 合格数 + 2
        否则
            合格数 ＝ 合格数 + 1
        如果结束
    判断循环尾 ()
    统计文本 ＝ “完成 ” + 到文本 (合格数) + “ 项 · 层数 ” + 到文本 (取页面层数 ())

.子程序 改搜索词
    .参数 值, 文本型
    搜索词 ＝ 值

.子程序 改过滤
    .参数 开, 逻辑型
    启用过滤 ＝ 开

.子程序 改最低分
    .参数 分, 小数型
    最低分 ＝ 分

.子程序 去筛选页
    进入页面 (“筛选页”)

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ 统计文本, 样式 ＝ “标题”)
        输入框 (内容 ＝ 搜索词, 变更回调 ＝ 改搜索词, 标签 ＝ “检索训练”, 占位提示 ＝ “输入关键字”, 密码模式 ＝ 假)
        主操作按钮 (文字 ＝ “高级筛选”, 点击 ＝ 去筛选页)
        循环渲染 (列表 ＝ 训练项, 项名 ＝ “动作”)
            液态玻璃卡片 (圆角 ＝ 20, 内边距 ＝ 14)
                文本 (内容 ＝ 动作, 样式 ＝ “副标题”)
            结束液态玻璃卡片
        结束循环渲染
    结束滚动区域
@结束页面

@页面 筛选页
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        文本 (内容 ＝ “当前页: ” + 取当前页面 (), 样式 ＝ “标题”)
        开关 (已开启 ＝ 启用过滤, 切换回调 ＝ 改过滤, 标签 ＝ “仅显示高分项目”, 副标题 ＝ “按阈值过滤历史记录”)
        滑块 (当前值 ＝ 最低分, 变更回调 ＝ 改最低分, 最小值 ＝ 0.0, 最大值 ＝ 100.0, 标签 ＝ “最低分阈值”, 单位 ＝ “分”)
        循环渲染 (列表 ＝ 历史分, 项名 ＝ “分数”)
            文本 (内容 ＝ 分数, 样式 ＝ “数字”)
        结束循环渲染
        横向布局 (间距 ＝ 10)
            胶囊标签 (文字 ＝ “返回上页”, 点击 ＝ 返回上页)
            胶囊标签 (文字 ＝ “返回首页”, 点击 ＝ 返回首页)
        结束横向布局
    结束滚动区域
@结束页面
"#;

    let kt = compile_source(combined, Target::Android, &spec, "stress.ez").expect("stress kt");
    assert!(!kt.contains("Color(0x"));
    assert_balanced_delimiters(&kt);
    assert!(kt.contains("BackHandler(enabled = state.页面栈.size > 1)"));
    assert!(kt.contains("when (state.取当前页面()) {"));
    assert!(kt.contains("while (索引 < 10) {"));
    assert!(kt.contains("} else if (索引 >= 5) {"));
    assert!(kt.contains("E输入框("));
    assert!(kt.contains("E开关("));
    assert!(kt.contains("E滑块("));
    assert!(kt.contains("for (动作 in state.训练项) {"));
    assert!(kt.contains("for (分数 in state.历史分) {"));

    let ets = compile_source(combined, Target::Harmony, &spec, "stress.ez").expect("stress ets");
    assert_strict_arkts_hygiene(&ets);
    assert!(ets.contains("@State 页面栈: string[] = ['主页面'];"));
    assert!(ets.contains("if (this.取当前页面() === '主页面') {"));
    assert!(ets.contains("} else if (this.取当前页面() === '筛选页') {"));
    assert!(ets.contains("while (索引 < 10) {"));
    assert!(ets.contains("} else if (索引 >= 5) {"));
    assert!(ets.contains("E输入框({"));
    assert!(ets.contains("E开关({"));
    assert!(ets.contains("E滑块({"));
    assert!(ets.contains("ForEach(this.训练项, (动作: string, _oeIdx: number) => {"));
    assert!(ets.contains("ForEach(this.历史分, (分数: number, _oeIdx: number) => {"));
}
