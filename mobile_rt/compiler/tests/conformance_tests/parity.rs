//! Cross-platform lexer literal and conditional compilation parity tests.

use std::fs;

use openeasy_mobilec::compile_source;
use openeasy_mobilec::lexer::{tokenize, TokenKind};
use openeasy_mobilec::preprocess::preprocess;
use openeasy_mobilec::span::Target;

use crate::{load_real_mobile_spec, locate_conformance_dir};

#[test]
fn conformance_mobile_extended_numeric_literals_parity() {
    let spec = load_real_mobile_spec();
    let src = r#"
.版本 2
.移动程序 词法一致测试, com.openeasy.test.lexer

@状态 掩码, 整数型, 0xFF_00
@状态 标志位, 整数型, 0b1010_0101
@状态 人口, 长整数型, 1_000_000
@状态 精度, 双精度小数型, 1e-5
@状态 增益, 小数型, 2.5E+3

.子程序 计算
    .局部变量 临时, 整数型, 0X10_20
    .局部变量 位值, 整数型, 0B1111_0000
    .局部变量 系数, 双精度小数型, 3.14_15e+0
    掩码 ＝ 临时 + 位值
    精度 ＝ 系数 + 1_000e-2
"#;

    let tokens = tokenize(src).expect("extended numeric literals must tokenize");
    assert!(tokens
        .iter()
        .any(|t| matches!(t.kind, TokenKind::Int(0xFF00))));
    assert!(tokens
        .iter()
        .any(|t| matches!(t.kind, TokenKind::Int(0b1010_0101))));
    assert!(tokens
        .iter()
        .any(|t| matches!(t.kind, TokenKind::Int(1_000_000))));
    assert!(tokens
        .iter()
        .any(|t| matches!(t.kind, TokenKind::Int(0x1020))));
    assert!(tokens
        .iter()
        .any(|t| matches!(t.kind, TokenKind::Int(0b1111_0000))));
    assert!(tokens
        .iter()
        .any(|t| matches!(&t.kind, TokenKind::Float(_, s) if s == "1e-5")));
    assert!(tokens
        .iter()
        .any(|t| matches!(&t.kind, TokenKind::Float(_, s) if s == "2.5E+3")));
    assert!(tokens
        .iter()
        .any(|t| matches!(&t.kind, TokenKind::Float(_, s) if s == "3.1415e+0")));
    assert!(tokens
        .iter()
        .any(|t| matches!(&t.kind, TokenKind::Float(_, s) if s == "1000e-2")));

    let kt = compile_source(src, Target::Android, &spec, "lexer_parity.ez")
        .expect("compile extended numeric literals for Android");
    assert!(kt.contains("mutableIntStateOf(65280)"));
    assert!(kt.contains("mutableIntStateOf(165)"));
    assert!(kt.contains("mutableLongStateOf(1000000L)"));
    assert!(kt.contains("1e-5"));
    assert!(kt.contains("2.5E+3f"));

    let ets = compile_source(src, Target::Harmony, &spec, "lexer_parity.ez")
        .expect("compile extended numeric literals for Harmony");
    assert!(ets.contains("@State 掩码: number = 65280;"));
    assert!(ets.contains("@State 标志位: number = 165;"));
    assert!(ets.contains("@State 人口: number = 1000000;"));
    assert!(ets.contains("@State 精度: number = 1e-5;"));
    assert!(ets.contains("@State 增益: number = 2.5E+3;"));

    for bad in [
        "a ＝ 100_",
        "a ＝ 1__000",
        "a ＝ 0x",
        "a ＝ 0X",
        "a ＝ 0x_FF",
        "a ＝ 0xFF_",
        "a ＝ 0xGG",
        "a ＝ 0b",
        "a ＝ 0B",
        "a ＝ 0b_10",
        "a ＝ 0b10_",
        "a ＝ 0b102",
        "a ＝ 1_.5",
        "a ＝ 1._5",
        "a ＝ 1.5_",
        "a ＝ 1e",
        "a ＝ 1e+",
        "a ＝ 1e-",
        "a ＝ 1_e5",
        "a ＝ 1e_5",
        "a ＝ 1e5_",
    ] {
        assert!(
            tokenize(bad).is_err(),
            "malformed numeric literal `{bad}` must fail lexing"
        );
    }

    // Verify desktop numeric negative fixtures in the shared corpus are also rejected on mobile.
    let dir = locate_conformance_dir();
    for rel in [
        "cases/lexer/desktop_bad_underscore_number.ez",
        "cases/lexer/desktop_bad_hex_literal.ez",
        "cases/lexer/desktop_bad_binary_literal.ez",
    ] {
        let p = dir.join(rel);
        if p.is_file() {
            let content = fs::read_to_string(&p).expect("read fixture");
            assert!(
                tokenize(&content).is_err(),
                "mobile lexer must now reject shared/desktop numeric negative fixture {rel}"
            );
        }
    }
}

#[test]
fn conformance_unified_conditional_compilation_and_desktop_macro_parity() {
    let src = "\
.版本 2
.条件判断开始 (WINDOWS 且 X64)
    分支 ＝ “桌面”
.条件判断 (ANDROID=真 且 鸿蒙=假 且 非 WINDOWS 且 !LINUX)
    分支 ＝ “安卓统一表达式”
.条件判断 (鸿蒙=真 且 安卓=假 且 非常量=假 且 !非常量)
    分支 ＝ “鸿蒙统一表达式”
.条件默认
    分支 ＝ “默认”
.条件判断结束
#如果 平台 ＝ 安卓
    兼容 ＝ “A”
#否则如果 平台 ＝ 鸿蒙
    兼容 ＝ “H”
#否则
    兼容 ＝ “O”
#结束如果";

    let orig_lines = src.split('\n').count();
    let out_a = preprocess(src, Target::Android).expect("android preprocess");
    let out_h = preprocess(src, Target::Harmony).expect("harmony preprocess");
    assert_eq!(out_a.split('\n').count(), orig_lines);
    assert_eq!(out_h.split('\n').count(), orig_lines);

    assert!(out_a.contains("分支 ＝ “安卓统一表达式”"));
    assert!(!out_a.contains("分支 ＝ “鸿蒙统一表达式”"));
    assert!(out_a.contains("兼容 ＝ “A”"));

    assert!(out_h.contains("分支 ＝ “鸿蒙统一表达式”"));
    assert!(!out_h.contains("分支 ＝ “安卓统一表达式”"));
    assert!(out_h.contains("兼容 ＝ “H”"));

    // Verify desktop macro fixture from the shared corpus also works identically on mobile.
    let desktop_cond = locate_conformance_dir().join("cases/modern/desktop_cond_desktop_macros.ez");
    if desktop_cond.is_file() {
        let content = fs::read_to_string(&desktop_cond).expect("read desktop_cond fixture");
        let a = preprocess(&content, Target::Android).expect("android desktop_cond");
        let h = preprocess(&content, Target::Harmony).expect("harmony desktop_cond");
        assert!(a.lines().any(|l| l.trim() == "a ＝ 2"));
        assert!(h.lines().any(|l| l.trim() == "a ＝ 3"));
    }
}
