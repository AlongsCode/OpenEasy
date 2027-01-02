//! Integration tests for workspace example compilation regressions, negative/malformed
//! input resilience, fuzz safety, and full-feature strict ArkTS hygiene audits.

mod common;

use std::fs;
use std::path::Path;

use openeasy_mobilec::json::parse_jsonc;
use openeasy_mobilec::lexer::tokenize;
use openeasy_mobilec::parser::parse;
use openeasy_mobilec::preprocess::preprocess;
use openeasy_mobilec::project::EasyMobileProject;
use openeasy_mobilec::span::Target;
use openeasy_mobilec::ui_ez::parse_ui_ez_for_target;
use openeasy_mobilec::{
    check_source, compile_input, compile_source, parse_for_target, ResolvedInput,
};

use common::{assert_balanced_delimiters, assert_strict_arkts_hygiene, load_real_spec};

// ============================================================================
// 1. Real Workspace Examples Regression
// ============================================================================

#[test]
fn all_real_workspace_examples_are_standard_eproj_and_compile_for_both_targets() {
    let spec = load_real_spec();
    let examples_root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../examples");
    let mut candidates = Vec::new();
    for entry in fs::read_dir(&examples_root).expect("read examples dir") {
        let dir = entry.expect("dir entry").path();
        if !dir.is_dir() {
            continue;
        }
        let name = dir
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or_default()
            .to_string();
        for f in fs::read_dir(&dir).expect("read example dir") {
            let p = f.expect("entry").path();
            assert!(
                !p.to_string_lossy().ends_with(".e.txt"),
                "non-standard .e.txt found in example {name}: {}",
                p.display()
            );
        }
        let eproj = dir.join(format!("{name}.eproj"));
        assert!(
            eproj.is_file(),
            "example {name} must be a standard *.eproj project"
        );
        let raw = fs::read_to_string(&eproj).expect("read eproj");
        assert!(
            raw.contains("\"standard\": \"easy\""),
            "{name}.eproj must declare standard=easy"
        );
        candidates.push(eproj);
    }
    candidates.sort();
    assert!(candidates.len() >= 5, "expected >= 5 standard mobile examples");

    for path in candidates {
        let is_multi_page = path.to_string_lossy().contains("移动运行时综合测试");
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
        if !is_multi_page {
            assert!(!kt.contains("BackHandler"));
        }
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
        if !is_multi_page {
            assert!(!ets.contains("onBackPress"));
        }
    }
}

// ============================================================================
// 2. Negative, Malformed & Fuzz Resilience Tests
// ============================================================================

#[test]
fn rejects_unclosed_braces_in_ui_ez_without_panicking() {
    let src = r#"
@后端: mobile
页面 主页面 {
    滚动区域 主滚动区 {
        毛玻璃卡片 卡片 {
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
    assert!(EasyMobileProject::parse_jsonc(bad_json, Path::new("bad.eproj")).is_err());

    let wrong_root = "[\"not\", \"an\", \"object\"]";
    let err = EasyMobileProject::parse_jsonc(wrong_root, Path::new("bad.eproj")).unwrap_err();
    assert!(err.contains("JSON 对象"));

    let bad_target = r#"{ "standard": "easy", "target": "Win32Exe", "entry": { "source": "a.ez" } }"#;
    let err2 = EasyMobileProject::parse_jsonc(bad_target, Path::new("bad.eproj")).unwrap_err();
    assert!(err2.contains("Win32Exe"));

    let bad_standard = r#"{ "standard": "e99", "entry": { "source": "a.ez" } }"#;
    let err3 = EasyMobileProject::parse_jsonc(bad_standard, Path::new("bad.eproj")).unwrap_err();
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
    assert!(errs
        .iter()
        .any(|d| d.message.contains("重复定义的状态变量 '名称'")));
    assert!(errs
        .iter()
        .any(|d| d.message.contains("与已声明的 @状态 重名")));
    assert!(errs
        .iter()
        .any(|d| d.message.contains("重复定义的子程序 '动作'")));
    assert!(errs
        .iter()
        .any(|d| d.message.contains("重复定义的页面 '首页'")));
}

#[test]
fn handles_deeply_nested_conditionals_and_expressions_safely() {
    let spec = load_real_spec();
    let mut src = String::from(
        ".版本 2\n@状态 分数, 整数型, 50\n@状态 标签, 文本型, “”\n.子程序 评定\n",
    );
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
        "@页面\n    滚动区域 (内边距 ＝\n        结束毛玻璃卡片\n",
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
        let _ = EasyMobileProject::parse_jsonc(input, Path::new("fuzz.eproj"));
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
            毛玻璃卡片 (圆角 ＝ 20, 内边距 ＝ 14)
                文本 (内容 ＝ 动作, 样式 ＝ “副标题”)
            结束毛玻璃卡片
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
