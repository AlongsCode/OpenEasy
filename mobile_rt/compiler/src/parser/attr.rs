//! General `.属性` / `@属性` metadata line parsing and array dimension bound parsing.

use crate::ast::{
    normalize_attr_name, Attribute, ExternalBindingDecl, StateDecl, TypeName,
};
use crate::lexer::TokenKind;
use crate::span::Span;

use super::Parser;

/// Returns true if `@<raw>` is a recognized shorthand attribute prefix (e.g. `@可错误`, `@异步`, `@启用条件`).
pub(super) fn is_known_shorthand_at_attr(raw: &str) -> bool {
    matches!(
        normalize_attr_name(raw).as_str(),
        "启用条件"
            | "状态"
            | "异步"
            | "可错误"
            | "对齐长度"
            | "易包"
            | "JSON名"
            | "忽略JSON"
            | "空值省略"
            | "必填"
            | "只读"
            | "范围"
            | "超时"
            | "定时执行"
            | "边界编码"
            | "废弃"
    )
}

impl<'a> Parser<'a> {
    pub(super) fn parse_external_binding_decl(
        &mut self,
        header_span: Span,
    ) -> Option<ExternalBindingDecl> {
        let (alias, alias_span) = self.expect_ident("'.引用外部库' 后期望外部库别名")?;
        if !self.eat(&TokenKind::Comma) {
            let span = self.peek().span;
            self.error(
                format!("外部库 '{alias}' 声明缺少逗号与清单路径"),
                Some(span),
                Some("格式: .引用外部库 别名, “bindings/lib.ebind.json”"),
            );
            return None;
        }
        match self.peek_kind().clone() {
            TokenKind::Str(manifest_path) => {
                let path_span = self.advance().span;
                Some(ExternalBindingDecl {
                    alias,
                    manifest_path,
                    span: header_span.merge(alias_span).merge(path_span),
                    source_file: None,
                    base_dir: None,
                })
            }
            _ => {
                let span = self.peek().span;
                self.error(
                    "'.引用外部库' 第二个参数期望字符串形式的 .ebind.json 清单路径",
                    Some(span),
                    Some("格式: .引用外部库 别名, “bindings/lib.ebind.json”"),
                );
                None
            }
        }
    }

    pub(super) fn parse_dotted_or_string_name(&mut self, label: &str) -> Option<String> {
        match self.peek_kind().clone() {
            TokenKind::Str(s) => {
                self.advance();
                Some(s)
            }
            TokenKind::Ident(first) => {
                self.advance();
                let mut out = first;
                loop {
                    if self.eat(&TokenKind::Dot) {
                        out.push('.');
                        if let Some((seg, _)) =
                            self.expect_ident(&format!("{label} '.' 后期望标识符"))
                        {
                            out.push_str(&seg);
                        } else {
                            break;
                        }
                    } else if self.eat(&TokenKind::Minus) {
                        out.push('-');
                        if let Some((seg, _)) =
                            self.expect_ident(&format!("{label} '-' 后期望标识符"))
                        {
                            out.push_str(&seg);
                        } else {
                            break;
                        }
                    } else {
                        break;
                    }
                }
                Some(out)
            }
            _ => {
                let span = self.peek().span;
                self.error(format!("期望{label}"), Some(span), None);
                None
            }
        }
    }

    pub(super) fn parse_state_decl(
        &mut self,
        header_span: Span,
        attrs: Vec<Attribute>,
    ) -> Option<StateDecl> {
        let (name, name_span) = self.expect_ident("'@状态' 后期望状态变量名称")?;
        if !self.eat(&TokenKind::Comma) {
            let span = self.peek().span;
            self.error(
                format!("状态 '{name}' 声明缺少逗号与类型"),
                Some(span),
                Some("格式: @状态 名称, 类型, 初值"),
            );
            return None;
        }
        let (ty_name, _) =
            self.expect_ident("期望状态类型（如 整数型 / 小数型 / 文本型 / 逻辑型）")?;
        let ty = TypeName::from_zh(&ty_name);

        if !self.eat(&TokenKind::Comma) {
            let span = self.peek().span;
            self.error(
                format!("状态 '{name}' 声明缺少初始值表达式"),
                Some(span),
                Some("格式: @状态 名称, 类型, 初值"),
            );
            return None;
        }
        let init = self.parse_expr()?;
        Some(StateDecl {
            name,
            ty,
            init,
            attrs,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    pub(super) fn flush_unexpected_pending_attrs(
        &mut self,
        pending_attrs: &mut Vec<Attribute>,
        target_kw: &str,
    ) {
        if let Some(first) = pending_attrs.first() {
            self.error(
                format!("属性 '@{}' 不能修饰 '{target_kw}'", first.name),
                Some(first.span),
                None,
            );
            pending_attrs.clear();
        }
    }

    /// Parse array dimension bounds string such as `"0"`, `"4"`, `"3,4"`, or `""`.
    pub(super) fn parse_array_bounds(&mut self, raw: &str, span: Span) -> Vec<u32> {
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            return Vec::new();
        }
        let mut bounds = Vec::new();
        for seg in trimmed.split([',', '，']) {
            let s = seg.trim();
            match s.parse::<u32>() {
                Ok(n) => bounds.push(n),
                Err(_) => {
                    self.error(
                        format!(
                            "非法的数组维度定义 \"{raw}\"（期望非负整数列表，例如 \"0\" 或 \"3,4\"）"
                        ),
                        Some(span),
                        None,
                    );
                    return Vec::new();
                }
            }
        }
        bounds
    }

    /// Consume any immediately following `.属性 [@]名称 [, 值]` rows attached to the preceding declaration.
    pub(super) fn collect_trailing_attrs(&mut self, attrs: &mut Vec<Attribute>) {
        self.skip_newlines();
        while self.peek_dot_keyword("属性") {
            let dot_span = self.advance().span;
            let kw_span = self.advance().span; // `属性`
            let _ = self.eat(&TokenKind::At);
            let Some((raw_name, name_span)) =
                self.expect_ident("'.属性' 后期望属性名称（如 启用条件 / 状态 / 异步 / 可错误）")
            else {
                self.skip_to_next_line();
                continue;
            };
            let mut full_span = dot_span.merge(kw_span).merge(name_span);
            let value = if self.eat(&TokenKind::Comma) {
                let (val_str, val_span) = self.read_raw_rest_of_line();
                if let Some(vs) = val_span {
                    full_span = full_span.merge(vs);
                }
                if val_str.is_empty() {
                    None
                } else {
                    Some(val_str)
                }
            } else if !self.is_at_line_end() {
                let (val_str, val_span) = self.read_raw_rest_of_line();
                if let Some(vs) = val_span {
                    full_span = full_span.merge(vs);
                }
                strip_outer_parens_if_enclosing(&val_str)
            } else {
                None
            };
            self.consume_line_end();
            attrs.push(Attribute {
                name: normalize_attr_name(&raw_name),
                value,
                span: full_span,
            });
        }
    }

    pub(super) fn parse_shorthand_at_attr(&mut self, raw_name: &str, mut span: Span) -> Attribute {
        let _ = self.eat(&TokenKind::Comma);
        let value = if self.is_at_line_end() {
            None
        } else {
            let (raw_val, val_span) = self.read_raw_rest_of_line();
            if let Some(vs) = val_span {
                span = span.merge(vs);
            }
            strip_outer_parens_if_enclosing(&raw_val)
        };
        self.consume_line_end();
        Attribute {
            name: normalize_attr_name(raw_name),
            value,
            span,
        }
    }

    fn read_raw_rest_of_line(&mut self) -> (String, Option<Span>) {
        let mut out = String::new();
        let mut merged_span: Option<Span> = None;
        let mut prev_end_col: Option<(usize, usize)> = None;

        while !self.is_at_line_end() {
            let tok = self.advance().clone();
            if let Some((p_line, p_end)) = prev_end_col {
                if tok.span.line == p_line && tok.span.col > p_end {
                    out.push(' ');
                }
            }
            prev_end_col = Some((tok.span.line, tok.span.end_col));
            merged_span = Some(match merged_span {
                Some(s) => s.merge(tok.span),
                None => tok.span,
            });
            match tok.kind {
                TokenKind::Ident(s) | TokenKind::Str(s) => out.push_str(&s),
                TokenKind::Int(v) => out.push_str(&v.to_string()),
                TokenKind::Float(_, lex) => out.push_str(&lex),
                TokenKind::Bool(b) => out.push_str(if b { "真" } else { "假" }),
                TokenKind::Comma => out.push(','),
                TokenKind::Colon => out.push(':'),
                TokenKind::Semicolon => out.push(';'),
                TokenKind::Dot => out.push('.'),
                TokenKind::At => out.push('@'),
                TokenKind::LParen => out.push('('),
                TokenKind::RParen => out.push(')'),
                TokenKind::LBrace => out.push('{'),
                TokenKind::RBrace => out.push('}'),
                TokenKind::LBracket => out.push('['),
                TokenKind::RBracket => out.push(']'),
                TokenKind::Eq => out.push('='),
                TokenKind::EqEq => out.push_str("=="),
                TokenKind::NotEq => out.push_str("!="),
                TokenKind::Gt => out.push('>'),
                TokenKind::Ge => out.push_str(">="),
                TokenKind::Lt => out.push('<'),
                TokenKind::Le => out.push_str("<="),
                TokenKind::Plus => out.push('+'),
                TokenKind::Minus => out.push('-'),
                TokenKind::Star => out.push('*'),
                TokenKind::Slash => out.push('/'),
                TokenKind::Percent => out.push('%'),
                TokenKind::PlusAssign => out.push_str("+="),
                TokenKind::MinusAssign => out.push_str("-="),
                TokenKind::StarAssign => out.push_str("*="),
                TokenKind::SlashAssign => out.push_str("/="),
                TokenKind::PercentAssign => out.push_str("%="),
                TokenKind::PlusPlus => out.push_str("++"),
                TokenKind::MinusMinus => out.push_str("--"),
                TokenKind::Bang => out.push('!'),
                TokenKind::And => out.push_str("&&"),
                TokenKind::Or => out.push_str("||"),
                TokenKind::Newline | TokenKind::Eof => break,
            }
        }
        (out.trim().to_string(), merged_span)
    }
}

fn strip_outer_parens_if_enclosing(raw: &str) -> Option<String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return None;
    }
    if trimmed.starts_with('(') && trimmed.ends_with(')') {
        let mut depth = 0i32;
        let mut encloses_all = true;
        for (idx, ch) in trimmed.char_indices() {
            match ch {
                '(' => depth += 1,
                ')' => {
                    depth -= 1;
                    if depth == 0 && idx + ch.len_utf8() < trimmed.len() {
                        encloses_all = false;
                        break;
                    }
                }
                _ => {}
            }
        }
        if encloses_all && depth == 0 {
            let inner = trimmed[1..trimmed.len() - 1].trim();
            return if inner.is_empty() {
                None
            } else {
                Some(inner.to_string())
            };
        }
    }
    Some(trimmed.to_string())
}
