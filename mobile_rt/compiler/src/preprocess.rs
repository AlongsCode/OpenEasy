//! Target-aware conditional compilation preprocessor.
//!
//! Supports both:
//! - Unified OpenEasy `.条件判断开始 (<cond>)` / `.条件判断 (<cond>)` / `.条件默认` / `.条件判断结束`
//! - Compatibility `#如果` / `#否则如果` / `#否则` / `#结束如果` (alias `#如果结束`)
//!
//! Condition expressions align with desktop `eobjparse::sections::CompileConditions` while
//! supporting mobile platform comparisons:
//! - Logical operators: `且` / `&&` / `&`, `或` / `||` / `|`, prefix `!` / `！` / `非`
//! - Equality comparisons: `=真` / `=假`, `＝` / `=` / `==` / `≠` / `!=` / `<>`
//! - Platform comparisons: `平台 ＝ 安卓`, `platform == harmony`, `target != android`
//! - Parenthesized grouping: `(WINDOWS 且 X64) 或 (安卓 且 鸿蒙=假)`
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
    is_dot_style: bool,
}

enum ParsedDirective<'a> {
    If {
        cond: &'a str,
        is_dot: bool,
    },
    ElseIf {
        cond: &'a str,
        is_dot: bool,
    },
    Else {
        is_dot: bool,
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
                ParsedDirective::If { cond, is_dot } => {
                    let parent_active = stack.last().map_or(true, |f| f.current_active);
                    let cond_val = match eval_condition(cond, target) {
                        Ok(v) => v,
                        Err(msg) => {
                            let hint = if is_dot {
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
                        is_dot_style: is_dot,
                    });
                }
                ParsedDirective::ElseIf { cond, is_dot } => {
                    let open_kw = if is_dot { ".条件判断开始" } else { "#如果" };
                    let self_kw = if is_dot { ".条件判断" } else { "#否则如果" };
                    let else_kw = if is_dot { ".条件默认" } else { "#否则" };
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
                                        let hint = if is_dot {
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
                ParsedDirective::Else { is_dot } => {
                    let open_kw = if is_dot { ".条件判断开始" } else { "#如果" };
                    let self_kw = if is_dot { ".条件默认" } else { "#否则" };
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
        let (open_label, close_label) = if frame.is_dot_style {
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
                is_dot: false,
            });
        }
        if let Some(cond) = strip_directive_keyword(directive_str, "否则如果") {
            return Some(ParsedDirective::ElseIf {
                cond,
                is_dot: false,
            });
        }
        if is_exact_directive(directive_str, "否则") {
            return Some(ParsedDirective::Else { is_dot: false });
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
            return Some(ParsedDirective::If { cond, is_dot: true });
        }
        if is_exact_directive(directive_str, "条件判断结束") {
            return Some(ParsedDirective::EndIf);
        }
        if is_exact_directive(directive_str, "条件默认") {
            return Some(ParsedDirective::Else { is_dot: true });
        }
        if let Some(cond) = strip_directive_keyword(directive_str, "条件判断") {
            return Some(ParsedDirective::ElseIf { cond, is_dot: true });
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

const MAX_COND_PAREN_DEPTH: usize = 64;

/// Evaluate a conditional compilation predicate expression (used by `.条件判断开始` and `@启用条件`).
pub fn eval_condition(raw_cond: &str, target: Target) -> Result<bool, String> {
    let trimmed = raw_cond.trim();
    if trimmed.is_empty() {
        return Err("条件编译指令缺少判断条件".to_string());
    }
    let mut parser = CondParser {
        rest: trimmed,
        target,
    };
    let val = parser.parse_or(0)?;
    parser.skip_ws();
    if !parser.rest.is_empty() {
        return Err(format!("无法解析条件编译表达式剩余内容: '{}'", parser.rest));
    }
    Ok(val)
}

struct CondParser<'a> {
    rest: &'a str,
    target: Target,
}

impl<'a> CondParser<'a> {
    fn skip_ws(&mut self) {
        while let Some(ch) = self.rest.chars().next() {
            if ch == ' ' || ch == '\t' || ch == '\u{3000}' {
                self.rest = &self.rest[ch.len_utf8()..];
            } else {
                break;
            }
        }
    }

    fn take_str(&mut self, token: &str) -> bool {
        self.skip_ws();
        if let Some(after) = self.rest.strip_prefix(token) {
            self.rest = after;
            true
        } else {
            false
        }
    }

    fn take_or_op(&mut self) -> bool {
        self.take_str("||") || self.take_str("或") || self.take_str("|")
    }

    fn take_and_op(&mut self) -> bool {
        self.take_str("&&") || self.take_str("且") || self.take_str("&")
    }

    fn take_eq_op(&mut self) -> Option<bool> {
        if self.take_str("!=") || self.take_str("！=") || self.take_str("!＝") || self.take_str("！＝") || self.take_str("≠") || self.take_str("<>") || self.take_str("＜＞") {
            Some(false)
        } else if self.take_str("==") || self.take_str("＝") || self.take_str("=") {
            Some(true)
        } else {
            None
        }
    }

    fn take_not_prefix(&mut self) -> bool {
        self.skip_ws();
        if let Some(after) = self.rest.strip_prefix('!') {
            if !after.starts_with('=') && !after.starts_with('＝') {
                self.rest = after;
                return true;
            }
        }
        if let Some(after) = self.rest.strip_prefix('！') {
            if !after.starts_with('=') && !after.starts_with('＝') {
                self.rest = after;
                return true;
            }
        }
        // Treat `非` as logical NOT only on a clear token boundary so identifiers like `非常量` stay intact.
        if let Some(after) = self.rest.strip_prefix("非") {
            let boundary = match after.chars().next() {
                None => true,
                Some(ch) => {
                    ch == ' '
                        || ch == '\t'
                        || ch == '\u{3000}'
                        || matches!(ch, '(' | '（' | '!' | '！')
                }
            };
            if boundary {
                self.rest = after;
                return true;
            }
        }
        false
    }

    fn parse_or(&mut self, depth: usize) -> Result<bool, String> {
        let mut lhs = self.parse_and(depth)?;
        while self.take_or_op() {
            let rhs = self.parse_and(depth)?;
            lhs = lhs || rhs;
        }
        Ok(lhs)
    }

    fn parse_and(&mut self, depth: usize) -> Result<bool, String> {
        let mut lhs = self.parse_compare(depth)?;
        while self.take_and_op() {
            let rhs = self.parse_compare(depth)?;
            lhs = lhs && rhs;
        }
        Ok(lhs)
    }

    fn parse_compare(&mut self, depth: usize) -> Result<bool, String> {
        self.skip_ws();
        // Handle `平台 ＝ 安卓` / `platform == harmony` / `target != android` directly.
        if self.peek_is_platform_var() {
            let var_name = self.take_token();
            let Some(op_eq) = self.take_eq_op() else {
                return Err(format!(
                    "条件编译变量 '{var_name}' 后缺少比较运算符（期望 '＝' / '==' / '!='）"
                ));
            };
            let rhs_raw = self.take_platform_value()?;
            let rhs_clean = unquote_platform_token(rhs_raw);
            let expected = Target::parse_loose(rhs_clean).ok_or_else(|| {
                format!("未知的目标平台 '{rhs_clean}'，可选值: 安卓 / android / 鸿蒙 / harmony")
            })?;
            return Ok(if op_eq {
                self.target == expected
            } else {
                self.target != expected
            });
        }

        let lhs = self.parse_unary(depth)?;
        if let Some(op_eq) = self.take_eq_op() {
            let rhs = self.parse_unary(depth)?;
            Ok(if op_eq { lhs == rhs } else { lhs != rhs })
        } else {
            Ok(lhs)
        }
    }

    fn parse_unary(&mut self, depth: usize) -> Result<bool, String> {
        if self.take_not_prefix() {
            if depth >= MAX_COND_PAREN_DEPTH {
                return Err("条件编译表达式嵌套过深".to_string());
            }
            let inner = self.parse_unary(depth + 1)?;
            return Ok(!inner);
        }
        self.parse_primary(depth)
    }

    fn parse_primary(&mut self, depth: usize) -> Result<bool, String> {
        self.skip_ws();
        if self.take_str("(") || self.take_str("（") {
            if depth >= MAX_COND_PAREN_DEPTH {
                return Err("条件编译表达式括号嵌套过深".to_string());
            }
            let val = self.parse_or(depth + 1)?;
            if !self.take_str(")") && !self.take_str("）") {
                return Err("条件编译表达式缺少右括号 ')'".to_string());
            }
            return Ok(val);
        }

        let tok = self.take_token();
        if tok.is_empty() {
            return Err("条件编译表达式缺少条件项（期望平台名、宏名称、真/假或括号表达式）".to_string());
        }
        let cleaned = unquote_platform_token(tok);
        if cleaned.is_empty() {
            return Err("条件编译表达式包含空条件项".to_string());
        }
        Ok(eval_macro_name(cleaned, self.target))
    }

    fn peek_is_platform_var(&self) -> bool {
        let s = self.rest;
        let tok = peek_token_slice(s);
        tok == "平台"
            || tok.eq_ignore_ascii_case("platform")
            || tok.eq_ignore_ascii_case("target")
    }

    fn take_token(&mut self) -> &'a str {
        self.skip_ws();
        let tok = peek_token_slice(self.rest);
        self.rest = &self.rest[tok.len()..];
        tok
    }

    fn take_platform_value(&mut self) -> Result<&'a str, String> {
        self.skip_ws();
        let tok = self.take_token();
        if tok.is_empty() {
            Err("平台比较表达式右侧缺少目标平台名称".to_string())
        } else {
            Ok(tok)
        }
    }
}

fn peek_token_slice(s: &str) -> &str {
    if s.is_empty() {
        return "";
    }
    // Quoted token: `"..."` or `“...”`
    if let Some(after) = s.strip_prefix('"') {
        if let Some(end) = after.find('"') {
            return &s[..1 + end + 1];
        }
        return s;
    }
    if let Some(after) = s.strip_prefix('“') {
        if let Some(end) = after.find('”') {
            return &s[..'“'.len_utf8() + end + '”'.len_utf8()];
        }
        return s;
    }

    let mut end = 0;
    for (idx, ch) in s.char_indices() {
        if ch == ' '
            || ch == '\t'
            || ch == '\u{3000}'
            || matches!(
                ch,
                '(' | ')'
                    | '（'
                    | '）'
                    | '='
                    | '＝'
                    | '!'
                    | '！'
                    | '≠'
                    | '<'
                    | '>'
                    | '＜'
                    | '＞'
                    | '&'
                    | '|'
                    | ','
                    | '，'
                    | '"'
                    | '“'
                    | '”'
            )
        {
            break;
        }
        let tail = &s[idx..];
        if tail.starts_with("且") || tail.starts_with("或") {
            break;
        }
        end = idx + ch.len_utf8();
    }
    &s[..end]
}

fn eval_macro_name(name: &str, target: Target) -> bool {
    if name == "真" || name.eq_ignore_ascii_case("true") {
        return true;
    }
    if name == "假" || name.eq_ignore_ascii_case("false") {
        return false;
    }
    if let Some(expected) = Target::parse_loose(name) {
        return target == expected;
    }
    if name == "移动" || name.eq_ignore_ascii_case("mobile") {
        return true;
    }
    match name.to_ascii_uppercase().as_str() {
        "ARM64" | "64位" | "发布版" => true,
        // Desktop / non-mobile built-in macros & undefined custom macros evaluate to false on mobile.
        _ => false,
    }
}

fn unquote_platform_token(s: &str) -> &str {
    s.trim_matches('"')
        .trim_matches('“')
        .trim_matches('”')
        .trim()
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
    fn supports_dot_conditional_directives_preserving_line_numbers() {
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
        let android = preprocess(src, Target::Android).expect("dot cond android");
        let a_lines: Vec<&str> = android.lines().collect();
        assert_eq!(a_lines.len(), 9);
        assert_eq!(a_lines[0], ".版本 2");
        assert_eq!(a_lines[2], "a_only()");
        assert_eq!(a_lines[4], "");
        assert_eq!(a_lines[6], "");
        assert_eq!(a_lines[8], "tail()");

        let harmony = preprocess(src, Target::Harmony).expect("dot cond harmony");
        let h_lines: Vec<&str> = harmony.lines().collect();
        assert_eq!(h_lines.len(), 9);
        assert_eq!(h_lines[2], "");
        assert_eq!(h_lines[4], "h_only()");
        assert_eq!(h_lines[6], "");
        assert_eq!(h_lines[8], "tail()");
    }

    #[test]
    fn supports_unified_boolean_expressions_and_desktop_parity() {
        let src = "\
.版本 2
.条件判断开始 (WINDOWS 且 X64)
desktop_only()
.条件判断 (ANDROID=真 且 鸿蒙=假)
android_eq_branch()
.条件判断 (!安卓 且 非 桌面)
harmony_not_branch()
.条件默认
fallback_branch()
.条件判断结束
.条件判断开始 (非 (安卓 且 鸿蒙) 且 (LINUX 或 安卓 或 鸿蒙))
both_mobile()
.条件判断结束
.条件判断开始 (非常量=假 且 非 非常量)
ident_boundary_ok()
.条件判断结束
.条件判断开始 (！(平台 ＝ 鸿蒙))
not_harmony_platform()
.条件判断结束";

        let android = preprocess(src, Target::Android).expect("unified android");
        assert!(!android.contains("desktop_only()"));
        assert!(android.contains("android_eq_branch()"));
        assert!(!android.contains("harmony_not_branch()"));
        assert!(android.contains("both_mobile()"));
        assert!(android.contains("ident_boundary_ok()"));
        assert!(android.contains("not_harmony_platform()"));

        let harmony = preprocess(src, Target::Harmony).expect("unified harmony");
        assert!(!harmony.contains("desktop_only()"));
        assert!(!harmony.contains("android_eq_branch()"));
        assert!(harmony.contains("harmony_not_branch()"));
        assert!(harmony.contains("both_mobile()"));
        assert!(harmony.contains("ident_boundary_ok()"));
        assert!(!harmony.contains("not_harmony_platform()"));
    }

    #[test]
    fn rejects_malformed_conditional_expressions() {
        for bad in [
            ".条件判断开始 ()\n.条件判断结束\n",
            ".条件判断开始 (安卓 且)\n.条件判断结束\n",
            ".条件判断开始 ((安卓)\n.条件判断结束\n",
            ".条件判断开始 (平台 ＝ 不存在的平台)\n.条件判断结束\n",
            "#如果 平台\n#结束如果\n",
        ] {
            assert!(
                preprocess(bad, Target::Android).is_err(),
                "expected error for malformed condition: {bad}"
            );
        }
    }
}
