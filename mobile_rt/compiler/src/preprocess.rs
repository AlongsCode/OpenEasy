//! Target-aware conditional compilation preprocessor.
//!
//! Supports both:
//! - Classic `#如果` / `#否则如果` / `#否则` / `#结束如果` (alias `#如果结束`)
//! - Canonical `e26` `.条件判断开始 (<cond>)` / `.条件判断 (<cond>)` / `.条件默认` / `.条件判断结束`
//!
//! Preserves exact 1-based original line numbers by replacing skipped and directive
//! lines with empty lines.

use crate::span::{Diagnostic, Span, Target};

#[derive(Debug, Clone)]
struct BranchFrame {
    parent_active: bool,
    branch_taken: bool,
    current_active: bool,
    seen_else: bool,
    open_line: usize,
    is_e26_style: bool,
}

enum ParsedDirective<'a> {
    If {
        cond: &'a str,
        is_e26: bool,
    },
    ElseIf {
        cond: &'a str,
        is_e26: bool,
    },
    Else {
        is_e26: bool,
    },
    EndIf,
    UnknownHash(&'a str),
}

/// Preprocess source code for a single concrete [`Target`].
///
/// Every directive line and every line inside an inactive branch is replaced with an empty line,
/// ensuring downstream lexer/parser/checker diagnostics report exact original line numbers.
pub fn preprocess(source: &str, target: Target) -> Result<String, Vec<Diagnostic>> {
    let source = source.strip_prefix('\u{FEFF}').unwrap_or(source);
    let mut output_lines: Vec<&str> = Vec::new();
    let mut stack: Vec<BranchFrame> = Vec::new();
    let mut diagnostics: Vec<Diagnostic> = Vec::new();

    for (idx, raw_line) in source.split('\n').enumerate() {
        let line_no = idx + 1;
        let line = raw_line.strip_suffix('\r').unwrap_or(raw_line);
        let trimmed = line.trim_start();

        if let Some(directive) = parse_directive_line(trimmed) {
            let leading_chars = line.chars().count() - trimmed.chars().count();
            let col = leading_chars + 1;
            let full_end_col = col + trimmed.chars().count();

            match directive {
                ParsedDirective::If { cond, is_e26 } => {
                    let parent_active = stack.last().map_or(true, |f| f.current_active);
                    let cond_val = match eval_condition(cond, target) {
                        Ok(v) => v,
                        Err(msg) => {
                            let hint = if is_e26 {
                                "示例: .条件判断开始 (安卓) 或 .条件判断开始 (平台 ＝ 鸿蒙)"
                            } else {
                                "示例: #如果 平台 ＝ 安卓 或 #如果 平台 ＝ 鸿蒙"
                            };
                            diagnostics.push(
                                Diagnostic::error(msg, Some(Span::new(line_no, col, full_end_col)))
                                    .with_hint(hint),
                            );
                            false
                        }
                    };
                    let active = parent_active && cond_val;
                    stack.push(BranchFrame {
                        parent_active,
                        branch_taken: active,
                        current_active: active,
                        seen_else: false,
                        open_line: line_no,
                        is_e26_style: is_e26,
                    });
                }
                ParsedDirective::ElseIf { cond, is_e26 } => {
                    let open_kw = if is_e26 { ".条件判断开始" } else { "#如果" };
                    let self_kw = if is_e26 { ".条件判断" } else { "#否则如果" };
                    let else_kw = if is_e26 { ".条件默认" } else { "#否则" };
                    match stack.last_mut() {
                        None => {
                            diagnostics.push(Diagnostic::error(
                                format!("发现孤立的 '{self_kw}'，缺少对应的 '{open_kw}'"),
                                Some(Span::new(line_no, col, col + 5)),
                            ));
                        }
                        Some(frame) => {
                            if frame.seen_else {
                                diagnostics.push(Diagnostic::error(
                                    format!("'{self_kw}' 不能出现在 '{else_kw}' 之后"),
                                    Some(Span::new(line_no, col, col + 5)),
                                ));
                                frame.current_active = false;
                            } else {
                                let cond_val = match eval_condition(cond, target) {
                                    Ok(v) => v,
                                    Err(msg) => {
                                        let hint = if is_e26 {
                                            "示例: .条件判断 (鸿蒙)"
                                        } else {
                                            "示例: #否则如果 平台 ＝ 鸿蒙"
                                        };
                                        diagnostics.push(
                                            Diagnostic::error(
                                                msg,
                                                Some(Span::new(line_no, col, full_end_col)),
                                            )
                                            .with_hint(hint),
                                        );
                                        false
                                    }
                                };
                                let active =
                                    frame.parent_active && !frame.branch_taken && cond_val;
                                frame.current_active = active;
                                if active {
                                    frame.branch_taken = true;
                                }
                            }
                        }
                    }
                }
                ParsedDirective::Else { is_e26 } => {
                    let open_kw = if is_e26 { ".条件判断开始" } else { "#如果" };
                    let self_kw = if is_e26 { ".条件默认" } else { "#否则" };
                    match stack.last_mut() {
                        None => {
                            diagnostics.push(Diagnostic::error(
                                format!("发现孤立的 '{self_kw}'，缺少对应的 '{open_kw}'"),
                                Some(Span::new(line_no, col, col + 3)),
                            ));
                        }
                        Some(frame) => {
                            if frame.seen_else {
                                diagnostics.push(Diagnostic::error(
                                    format!("同一个条件编译块中不能重复出现 '{self_kw}'"),
                                    Some(Span::new(line_no, col, col + 3)),
                                ));
                                frame.current_active = false;
                            } else {
                                frame.seen_else = true;
                                frame.current_active = frame.parent_active && !frame.branch_taken;
                                if frame.current_active {
                                    frame.branch_taken = true;
                                }
                            }
                        }
                    }
                }
                ParsedDirective::EndIf => {
                    if stack.pop().is_none() {
                        diagnostics.push(Diagnostic::error(
                            "发现多余的条件编译闭合指令，缺少对应的 '#如果' 或 '.条件判断开始'",
                            Some(Span::new(line_no, col, col + 5)),
                        ));
                    }
                }
                ParsedDirective::UnknownHash(directive_str) => {
                    diagnostics.push(
                        Diagnostic::error(
                            format!("未知的条件编译指令 '#{directive_str}'"),
                            Some(Span::new(line_no, col, full_end_col)),
                        )
                        .with_hint(
                            "支持的指令: #如果 / #否则如果 / #否则 / #结束如果 或 .条件判断开始 / .条件判断 / .条件默认 / .条件判断结束",
                        ),
                    );
                }
            }
            output_lines.push("");
            continue;
        }

        let is_active = stack.last().map_or(true, |f| f.current_active);
        if is_active {
            output_lines.push(line);
        } else {
            output_lines.push("");
        }
    }

    for frame in stack {
        let (open_label, close_label) = if frame.is_e26_style {
            (".条件判断开始", ".条件判断结束")
        } else {
            ("#如果", "#结束如果")
        };
        diagnostics.push(
            Diagnostic::error(
                format!("第 {} 行的 '{open_label}' 未闭合", frame.open_line),
                Some(Span::new(frame.open_line, 1, 4)),
            )
            .with_hint(format!("请在条件编译块末尾补充 '{close_label}'")),
        );
    }

    if diagnostics.is_empty() {
        Ok(output_lines.join("\n"))
    } else {
        Err(diagnostics)
    }
}

fn parse_directive_line(trimmed: &str) -> Option<ParsedDirective<'_>> {
    if let Some(after_hash) = trimmed.strip_prefix('#') {
        let directive_str = strip_trailing_comment(after_hash).trim();
        if let Some(cond) = strip_directive_keyword(directive_str, "如果") {
            return Some(ParsedDirective::If {
                cond,
                is_e26: false,
            });
        }
        if let Some(cond) = strip_directive_keyword(directive_str, "否则如果") {
            return Some(ParsedDirective::ElseIf {
                cond,
                is_e26: false,
            });
        }
        if is_exact_directive(directive_str, "否则") {
            return Some(ParsedDirective::Else { is_e26: false });
        }
        if is_exact_directive(directive_str, "结束如果")
            || is_exact_directive(directive_str, "如果结束")
        {
            return Some(ParsedDirective::EndIf);
        }
        return Some(ParsedDirective::UnknownHash(directive_str));
    }

    if let Some(after_dot) = trimmed.strip_prefix('.') {
        let directive_str = strip_trailing_comment(after_dot).trim();
        if let Some(cond) = strip_directive_keyword(directive_str, "条件判断开始") {
            return Some(ParsedDirective::If { cond, is_e26: true });
        }
        if is_exact_directive(directive_str, "条件判断结束") {
            return Some(ParsedDirective::EndIf);
        }
        if is_exact_directive(directive_str, "条件默认") {
            return Some(ParsedDirective::Else { is_e26: true });
        }
        if let Some(cond) = strip_directive_keyword(directive_str, "条件判断") {
            return Some(ParsedDirective::ElseIf { cond, is_e26: true });
        }
    }

    None
}

fn strip_trailing_comment(s: &str) -> &str {
    let mut end = s.len();
    if let Some(pos) = s.find("//") {
        end = end.min(pos);
    }
    if let Some(pos) = s.find('\'') {
        end = end.min(pos);
    }
    &s[..end]
}

fn strip_directive_keyword<'a>(s: &'a str, kw: &str) -> Option<&'a str> {
    let rest = s.strip_prefix(kw)?;
    match rest.chars().next() {
        None => Some(""),
        Some(ch) if ch.is_whitespace() || ch == '(' || ch == '（' => Some(rest.trim()),
        _ => None,
    }
}

fn is_exact_directive(s: &str, kw: &str) -> bool {
    s == kw
}

fn eval_condition(raw_cond: &str, target: Target) -> Result<bool, String> {
    let cond = strip_outer_parens(raw_cond.trim());
    if cond.is_empty() {
        return Err("条件编译指令缺少判断条件".to_string());
    }

    // Support disjunction like `Android | Harmony`, `安卓 || 鸿蒙`, `安卓 或 鸿蒙`.
    if let Some(parts) = split_or_clauses(cond) {
        let mut result = false;
        for part in parts {
            if eval_single_condition(part, target)? {
                result = true;
            }
        }
        return Ok(result);
    }

    eval_single_condition(cond, target)
}

fn eval_single_condition(raw_cond: &str, target: Target) -> Result<bool, String> {
    let cond = strip_outer_parens(raw_cond.trim());
    if cond.is_empty() {
        return Err("条件编译指令缺少判断条件".to_string());
    }

    // 1. Comparison form: `平台 ＝ 安卓`, `平台 = android`, `平台 == 鸿蒙`, `平台 ≠ 安卓`, `平台 != 鸿蒙`.
    let comparison = if let Some((l, r)) = cond.split_once("==") {
        Some((l.trim(), true, r.trim()))
    } else if let Some((l, r)) = cond.split_once("!=") {
        Some((l.trim(), false, r.trim()))
    } else if let Some((l, r)) = cond.split_once('≠') {
        Some((l.trim(), false, r.trim()))
    } else if let Some((l, r)) = cond.split_once('＝') {
        Some((l.trim(), true, r.trim()))
    } else if let Some((l, r)) = cond.split_once('=') {
        Some((l.trim(), true, r.trim()))
    } else {
        None
    };

    if let Some((lhs, op_eq, rhs)) = comparison {
        let lhs_lower = lhs.to_ascii_lowercase();
        if lhs != "平台" && lhs_lower != "platform" && lhs_lower != "target" {
            return Err(format!(
                "不支持的条件编译变量 '{lhs}'，目前仅支持 '平台'"
            ));
        }

        let rhs_unquoted = unquote_platform_token(rhs);
        let expected = Target::parse_loose(rhs_unquoted).ok_or_else(|| {
            format!("未知的目标平台 '{rhs_unquoted}'，可选值: 安卓 / android / 鸿蒙 / harmony")
        })?;

        return Ok(if op_eq {
            target == expected
        } else {
            target != expected
        });
    }

    // 2. Canonical e26 shorthand: `(安卓)`, `(鸿蒙)`, `(Android)`, `(!安卓)`, `(非 鸿蒙)`.
    let (negated, inner) = if let Some(rest) = cond
        .strip_prefix('!')
        .or_else(|| cond.strip_prefix('！'))
        .or_else(|| cond.strip_prefix("非"))
    {
        (true, strip_outer_parens(rest.trim()))
    } else {
        (false, cond)
    };

    let token = unquote_platform_token(inner);
    let expected = Target::parse_loose(token)
        .ok_or_else(|| format!("无法解析条件编译表达式: '{raw_cond}'"))?;
    Ok(if negated {
        target != expected
    } else {
        target == expected
    })
}

fn strip_outer_parens(mut cond: &str) -> &str {
    loop {
        if let Some(inner) = cond
            .strip_prefix('(')
            .and_then(|s| s.strip_suffix(')'))
            .or_else(|| cond.strip_prefix('（').and_then(|s| s.strip_suffix('）')))
        {
            cond = inner.trim();
        } else {
            return cond;
        }
    }
}

fn unquote_platform_token(s: &str) -> &str {
    s.trim_matches('"')
        .trim_matches('“')
        .trim_matches('”')
        .trim()
}

fn split_or_clauses(cond: &str) -> Option<Vec<&str>> {
    if cond.contains("||") {
        return Some(cond.split("||").map(str::trim).collect());
    }
    if cond.contains('|') {
        return Some(cond.split('|').map(str::trim).collect());
    }
    if cond.contains(" 或 ") {
        return Some(cond.split(" 或 ").map(str::trim).collect());
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn selects_android_and_harmony_branches_preserving_line_numbers() {
        let src = "\
line1
#如果 平台 ＝ 安卓
android_only()
#否则如果 平台 = harmony
harmony_only()
#否则
fallback()
#结束如果
line9";

        let android = preprocess(src, Target::Android).expect("android preprocess");
        let a_lines: Vec<&str> = android.lines().collect();
        assert_eq!(a_lines.len(), 9);
        assert_eq!(a_lines[0], "line1");
        assert_eq!(a_lines[1], "");
        assert_eq!(a_lines[2], "android_only()");
        assert_eq!(a_lines[3], "");
        assert_eq!(a_lines[4], "");
        assert_eq!(a_lines[5], "");
        assert_eq!(a_lines[6], "");
        assert_eq!(a_lines[7], "");
        assert_eq!(a_lines[8], "line9");

        let harmony = preprocess(src, Target::Harmony).expect("harmony preprocess");
        let h_lines: Vec<&str> = harmony.lines().collect();
        assert_eq!(h_lines.len(), 9);
        assert_eq!(h_lines[2], "");
        assert_eq!(h_lines[4], "harmony_only()");
        assert_eq!(h_lines[6], "");
        assert_eq!(h_lines[8], "line9");
    }

    #[test]
    fn supports_nested_directives_and_alias_end_if() {
        let src = "\
#如果 平台 == ANDROID
outer_a
  #如果 平台 ＝ 鸿蒙
  never_seen
  #否则
  inner_a_else
  #如果结束
#否则
outer_h
#结束如果";

        let android = preprocess(src, Target::Android).expect("nested android");
        assert!(android.contains("outer_a"));
        assert!(android.contains("inner_a_else"));
        assert!(!android.contains("never_seen"));
        assert!(!android.contains("outer_h"));

        let harmony = preprocess(src, Target::Harmony).expect("nested harmony");
        assert!(!harmony.contains("outer_a"));
        assert!(!harmony.contains("inner_a_else"));
        assert!(harmony.contains("outer_h"));
    }

    #[test]
    fn rejects_unclosed_and_stray_directives() {
        let unclosed = "#如果 平台 ＝ 安卓\nx ＝ 1\n";
        let errs = preprocess(unclosed, Target::Android).unwrap_err();
        assert_eq!(errs.len(), 1);
        assert!(errs[0].message.contains("未闭合"));

        let stray = "#否则\nx ＝ 1\n#结束如果\n";
        let errs = preprocess(stray, Target::Android).unwrap_err();
        assert_eq!(errs.len(), 2);
    }

    #[test]
    fn supports_e26_conditional_directives_preserving_line_numbers() {
        let src = "\
.版本 2
.条件判断开始 (安卓)
a_only()
.条件判断 (鸿蒙)
h_only()
.条件默认
other()
.条件判断结束
tail()";
        let android = preprocess(src, Target::Android).expect("e26 android");
        let a_lines: Vec<&str> = android.lines().collect();
        assert_eq!(a_lines.len(), 9);
        assert_eq!(a_lines[0], ".版本 2");
        assert_eq!(a_lines[2], "a_only()");
        assert_eq!(a_lines[4], "");
        assert_eq!(a_lines[6], "");
        assert_eq!(a_lines[8], "tail()");

        let harmony = preprocess(src, Target::Harmony).expect("e26 harmony");
        let h_lines: Vec<&str> = harmony.lines().collect();
        assert_eq!(h_lines.len(), 9);
        assert_eq!(h_lines[2], "");
        assert_eq!(h_lines[4], "h_only()");
        assert_eq!(h_lines[6], "");
        assert_eq!(h_lines[8], "tail()");
    }
}
