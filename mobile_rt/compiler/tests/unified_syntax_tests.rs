//! End-to-end tests for unified Easy language syntax on `openeasy-mobilec`:
//! - Standard declaration tables (`.程序集`, `.类`, `.全局变量`, `.程序集变量`, `.常量`, `.数据类型`/`.成员`, 5-col `.局部变量`, 4-col `.参数`)
//! - General attributes (`.属性` & `@属性` unified for `状态`, `启用条件`, `异步`, `可错误`, `对齐长度`, `易包`, `JSON名`, `必填`, `忽略JSON`)
//! - Structured error handling (`@可错误`, `.尝试 ... .出错 (错误) ... .尝试结束`, `返回错误`)
//! - Compound assignments (`+=`, `-=`, `*=`, `/=`, `%=`, `++`, `--`) and struct field writes
//! - Dual-target Kotlin Compose & strict HarmonyOS NEXT ArkTS code generation

use std::path::Path;

use openeasy_mobilec::checker::{check_program, CoreSpec};
use openeasy_mobilec::span::Target;
use openeasy_mobilec::{compile_source, parse_for_target};

fn load_spec() -> CoreSpec {
    let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
    CoreSpec::load_from_file(&spec_path).expect("load mobile_core.json")
}

fn contains_word(haystack: &str, word: &str) -> bool {
    let bytes = haystack.as_bytes();
    let mut start = 0usize;
    while let Some(rel) = haystack[start..].find(word) {
        let idx = start + rel;
        let before_ok = idx == 0 || {
            let prev = bytes[idx - 1];
            !(prev.is_ascii_alphanumeric() || prev == b'_')
        };
        let after = idx + word.len();
        let after_ok = after >= bytes.len() || {
            let next = bytes[after];
            !(next.is_ascii_alphanumeric() || next == b'_')
        };
        if before_ok && after_ok {
            return true;
        }
        start = after;
    }
    false
}

#[test]
fn unified_declarations_attributes_error_handling_and_compound_ops_dual_codegen() {
    let spec = load_spec();
    let src = r#"
.版本 2
.程序集 订单模块, , 公开, 统一语法集成验证
    .属性 易包, 核心.订单

.常量 最大重试次数, 3, 公开, 最大允许重试
.常量 默认标题, “统一语法验证”, 公开

.数据类型 用户档案, 公开, 用户结构体
    .属性 对齐长度, 4
    .成员 姓名, 文本型
        .属性 JSON名, user_name
        .属性 必填, 真
    .成员 积分, 整数型
    .成员 标签组, 文本型, , "0"

.全局变量 平台配置, 文本型, 公开, , 安卓专用配置
    .属性 @启用条件, 安卓

.全局变量 平台配置, 文本型, 公开, , 鸿蒙专用配置
    .属性 启用条件, 鸿蒙

.程序集变量 总积分, 整数型, 公开
    .属性 状态, 真

@状态
.程序集变量 最近错误, 文本型

.全局变量 缓冲矩阵, 整数型, , "2,2", 固定二维数组

@可错误
.子程序 校验并加倍, 整数型, 公开, 校验输入并返回加倍值
    .参数 输入值, 整数型, 参考 可空, 待校验整数
    如果真 (输入值 <= 0)
        返回错误 (“输入值必须大于零”, 400)
    如果真结束
    返回 (输入值 * 2)

@异步
.子程序 异步计算得分, 整数型, 公开
    .参数 基础分, 整数型
    .局部变量 增量, 整数型, 10
    增量 += 基础分
    返回 (增量)

.子程序 执行完整流程, , 公开
    .属性 异步, 真
    .局部变量 静态调用次数, 整数型, 静态, , 跨调用持久化
    .局部变量 动态缓存, 文本型, , "0", 动态列表
    .局部变量 当前用户, 用户档案
    .局部变量 临时分, 整数型, 5

    静态调用次数++
    临时分 += 3
    临时分 -= 1
    临时分 *= 2
    当前用户.姓名 ＝ “易语言”
    当前用户.积分 ＝ 临时分
    当前用户.积分 += 10

    .尝试
        总积分 += 校验并加倍 (当前用户.积分)
        总积分 += 异步计算得分 (最大重试次数)
    .出错 (错误)
        最近错误 ＝ 错误.到文本 () + “|” + 错误.信息 + “|” + 到文本 (错误.代码)
    .尝试结束

.子程序 获取平台签名, 文本型
    .属性 启用条件, 安卓
    返回 (取MD5 (“hello”))

.子程序 获取平台签名, 文本型
    .属性 启用条件, 鸿蒙
    返回 (取SHA256 (“hello”))

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 12)
        毛玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
            文本 (内容 ＝ 默认标题, 样式 ＝ “标题”)
            文本 (内容 ＝ “总积分：” + 到文本 (总积分), 样式 ＝ “正文”)
            文本 (内容 ＝ 最近错误, 样式 ＝ “说明”)
            主操作按钮 (文字 ＝ “执行测试”, 点击 ＝ 执行完整流程)
        结束毛玻璃卡片
    结束滚动区域
@结束页面
"#;

    // 1. Kotlin Compose emission checks
    let kt = compile_source(src, Target::Android, &spec, "unified.ez")
        .unwrap_or_else(|errs| panic!("Android compile failed:\n{errs:?}"));
    assert!(kt.contains("private class E错误信息("));
    assert!(kt.contains("private class 用户档案("));
    assert!(kt.contains("var 姓名: String = \"\""));
    assert!(kt.contains("var 标签组: MutableList<String> = mutableListOf<String>()"));
    assert!(kt.contains("val 最大重试次数: Int = 3"));
    assert!(kt.contains("var 总积分 by mutableIntStateOf(0)"));
    assert!(kt.contains("var 最近错误 by mutableStateOf(\"\")"));
    assert!(kt.contains("var 缓冲矩阵: MutableList<MutableList<Int>> = MutableList(2) { MutableList(2) { 0 } }"));
    assert!(kt.contains("private var _oe_static_执行完整流程_静态调用次数: Int = 0"));
    assert!(kt.contains("_oe_static_执行完整流程_静态调用次数 += 1"));
    assert!(kt.contains("临时分 += 3"));
    assert!(kt.contains("临时分 -= 1"));
    assert!(kt.contains("临时分 *= 2"));
    assert!(kt.contains("当前用户.积分 += 10"));
    assert!(kt.contains("suspend fun 异步计算得分(基础分: Int): Int"));
    assert!(kt.contains("throw E错误信息(代码 = 400, 信息 = \"输入值必须大于零\", 来源 = \"校验并加倍\")"));
    assert!(kt.contains("try {"));
    assert!(kt.contains("} catch (_oeRawErr: Throwable) {"));
    assert!(kt.contains("val 错误: E错误信息 = E错误信息.从异常(_oeRawErr)"));
    assert!(kt.contains("EBytes.取MD5(\"hello\")"));
    assert!(!kt.contains("EBytes.取SHA256(\"hello\")"));

    // 2. HarmonyOS NEXT Strict ArkTS emission checks
    let ets = compile_source(src, Target::Harmony, &spec, "unified.ez")
        .unwrap_or_else(|errs| panic!("Harmony compile failed:\n{errs:?}"));
    assert!(!contains_word(&ets, "any"), "ArkTS must forbid any:\n{ets}");
    assert!(!contains_word(&ets, "unknown"), "ArkTS must forbid unknown:\n{ets}");
    assert!(!contains_word(&ets, "var"), "ArkTS must forbid var:\n{ets}");
    assert!(!ets.contains("'#"), "ArkTS must forbid hex colors:\n{ets}");
    assert!(ets.contains("class E错误信息 extends Error {"));
    assert!(ets.contains("class 用户档案 {"));
    assert!(ets.contains("private readonly 最大重试次数: number = 3;"));
    assert!(ets.contains("@State 总积分: number = 0;"));
    assert!(ets.contains("@State 最近错误: string = '';"));
    assert!(ets.contains("private 缓冲矩阵: number[][] = [[0, 0], [0, 0]];"));
    assert!(ets.contains("private _oe_static_执行完整流程_静态调用次数: number = 0;"));
    assert!(ets.contains("this._oe_static_执行完整流程_静态调用次数 += 1;"));
    assert!(ets.contains("临时分 += 3;"));
    assert!(ets.contains("临时分 -= 1;"));
    assert!(ets.contains("临时分 *= 2;"));
    assert!(ets.contains("当前用户.积分 += 10;"));
    assert!(ets.contains("private async 异步计算得分(基础分: number): Promise<number>"));
    assert!(ets.contains("await this.异步计算得分(this.最大重试次数);"));
    assert!(ets.contains("throw new E错误信息(400, '输入值必须大于零', '校验并加倍');"));
    assert!(ets.contains("try {"));
    assert!(ets.contains("} catch (_oeRawErr) {"));
    assert!(ets.contains("const 错误: E错误信息 = E错误信息.从异常(_oeRawErr as Error);"));
    assert!(ets.contains("EBytes.取SHA256('hello')"));
    assert!(!ets.contains("EBytes.取MD5"));
}

#[test]
fn semantic_checker_enforces_error_handling_readonly_and_datatype_rules() {
    let spec = load_spec();

    // 1. Calling a @可错误 subroutine outside .尝试 or @可错误 caller must fail.
    let unguarded_call = r#"
.版本 2
@可错误
.子程序 易错函数, 整数型
    返回错误 (“出错”, 500)

.子程序 普通调用者
    .局部变量 x, 整数型
    x ＝ 易错函数 ()
"#;
    let prog = parse_for_target(unguarded_call, Target::Android).expect("parse");
    let errs = check_program(&prog, Target::Android, &spec);
    assert_eq!(errs.len(), 1, "expected 1 error, got {errs:?}");
    assert!(errs[0].message.contains("可错误子程序"));

    // 2. Writing to .常量 or .出错 catch variable must fail.
    let readonly_write = r#"
.版本 2
.常量 固定上限, 100
.子程序 修改只读
    .尝试
        返回错误 (“演示”, 1)
    .出错 (错误)
        错误.信息 ＝ “篡改”
        固定上限 += 1
    .尝试结束
"#;
    let prog2 = parse_for_target(readonly_write, Target::Harmony).expect("parse");
    let errs2 = check_program(&prog2, Target::Harmony, &spec);
    assert_eq!(errs2.len(), 2, "expected 2 readonly errors, got {errs2:?}");

    // 3. Accessing unknown field on .数据类型 or 错误信息 must fail.
    let bad_field = r#"
.版本 2
.数据类型 订单项
    .成员 金额, 整数型

.子程序 检查字段
    .局部变量 项, 订单项
    项.不存在字段 ＝ 1
    .尝试
        返回错误 (“e”, 2)
    .出错 (错误)
        .局部变量 s, 文本型
        s ＝ 错误.不存在成员
    .尝试结束
"#;
    let prog3 = parse_for_target(bad_field, Target::Android).expect("parse");
    let errs3 = check_program(&prog3, Target::Android, &spec);
    assert_eq!(errs3.len(), 2, "expected 2 field errors, got {errs3:?}");

    // 4. Malformed @启用条件 attribute expression must fail with E1018.
    let bad_cfg = r#"
.版本 2
@启用条件 (安卓 且 )
.全局变量 测试项, 整数型
"#;
    let prog4 = parse_for_target(bad_cfg, Target::Android).expect("parse");
    let errs4 = check_program(&prog4, Target::Android, &spec);
    assert!(
        errs4.iter().any(|e| e.code.as_deref() == Some("E1018")),
        "expected E1018 on malformed @启用条件, got {errs4:?}"
    );
}

#[test]
fn attribute_syntaxes_dot_attr_and_at_prefix_produce_identical_ast_and_codegen() {
    let spec = load_spec();

    let style_a = r#"
.版本 2
.程序集 样例
.全局变量 计数, 整数型
    .属性 状态, 真
.子程序 安全加一, 整数型
    .属性 可错误, 真
    .属性 启用条件, 安卓 或 鸿蒙
    计数 += 1
    返回 (计数)
"#;
    let style_b = r#"
.版本 2
.程序集 样例
@状态
.全局变量 计数, 整数型
@可错误
@启用条件 (安卓 或 鸿蒙)
.子程序 安全加一, 整数型
    计数 += 1
    返回 (计数)
"#;

    for target in [Target::Android, Target::Harmony] {
        let out_a = compile_source(style_a, target, &spec, "same.ez").expect("compile style_a");
        let out_b = compile_source(style_b, target, &spec, "same.ez").expect("compile style_b");
        assert_eq!(
            out_a, out_b,
            ".属性 and @属性 forms must generate identical {target:?} code"
        );
    }
}
