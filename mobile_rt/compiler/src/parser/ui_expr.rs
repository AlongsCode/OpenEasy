//! Inline `@页面 ... @结束页面` declarative UI tree and Pratt/recursive-descent expression parsing.

use crate::ast::{
    canonical_widget_name, is_container_widget, BinOp, Expr, PageDecl, UiNode, UiProp, UnaryOp,
};
use crate::lexer::TokenKind;
use crate::span::Span;

use super::Parser;

impl<'a> Parser<'a> {
    pub(super) fn parse_page_decl(&mut self, header_span: Span) -> Option<PageDecl> {
        let (name, name_span) = self.expect_ident("'@页面' 后期望页面名称")?;
        self.consume_line_end();

        let children = self.parse_ui_children(None);

        if self.peek_at_keyword("结束页面") || self.peek_at_keyword("页面结束") {
            self.advance(); // `@`
            self.advance(); // `结束页面`
            self.consume_line_end();
        } else {
            self.error(
                format!("页面 '@页面 {name}' 未闭合，缺少 '@结束页面'"),
                Some(header_span.merge(name_span)),
                Some("请在页面布局末尾补充 '@结束页面'"),
            );
        }

        Some(PageDecl {
            name,
            children,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    fn parse_ui_children(&mut self, open_container: Option<(&str, Span)>) -> Vec<UiNode> {
        let mut nodes = Vec::new();
        self.skip_newlines();

        while !self.is_eof() {
            if self.peek_at_keyword("结束页面") || self.peek_at_keyword("页面结束") {
                if let Some((container_name, open_span)) = open_container {
                    self.error(
                        format!("容器组件 '{container_name}' 未闭合，期望 '结束{container_name}'"),
                        Some(open_span),
                        None,
                    );
                }
                break;
            }

            if self.is_at_top_level_header() {
                if let Some((container_name, open_span)) = open_container {
                    self.error(
                        format!("容器组件 '{container_name}' 未闭合，期望 '结束{container_name}'"),
                        Some(open_span),
                        None,
                    );
                }
                break;
            }

            if let TokenKind::Ident(ident) = self.peek_kind().clone() {
                if let Some(closing_target) = ident.strip_prefix("结束") {
                    if let Some((container_name, _)) = open_container {
                        if closing_target == container_name
                            || canonical_widget_name(closing_target)
                                == canonical_widget_name(container_name)
                            || closing_target == "组件"
                        {
                            self.advance();
                            self.consume_line_end();
                            break;
                        } else {
                            let tok = self.advance().clone();
                            self.error(
                                format!("闭合标签 '{ident}' 与当前容器 '{container_name}' 不匹配"),
                                Some(tok.span),
                                Some(&format!("期望 '结束{container_name}' 或 '结束组件'")),
                            );
                            self.consume_line_end();
                            break;
                        }
                    } else {
                        let tok = self.advance().clone();
                        self.error(
                            format!("发现多余的闭合标签 '{ident}'，当前没有待闭合的容器组件"),
                            Some(tok.span),
                            None,
                        );
                        self.consume_line_end();
                        self.skip_newlines();
                        continue;
                    }
                }

                if let Some(node) = self.parse_ui_node() {
                    nodes.push(node);
                }
                self.skip_newlines();
            } else {
                let tok = self.peek().clone();
                self.error(
                    format!("'@页面' 块中期望界面组件名称，实际遇到 {:?}", tok.kind),
                    Some(tok.span),
                    None,
                );
                self.skip_to_next_line();
                self.skip_newlines();
            }
        }

        nodes
    }

    fn parse_ui_node(&mut self) -> Option<UiNode> {
        let (raw_widget, span) = self.expect_ident("期望界面组件名称")?;
        let widget = canonical_widget_name(&raw_widget).to_string();
        let mut props = Vec::new();

        if self.eat(&TokenKind::LParen) {
            self.skip_newlines();
            while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RParen) {
                let Some((prop_name, prop_span)) = self.expect_ident("期望组件属性名称") else {
                    self.recover_in_parens();
                    break;
                };
                self.skip_newlines();
                if !self.eat(&TokenKind::Eq) {
                    let cur = self.peek().span;
                    self.error(
                        format!("组件 '{raw_widget}' 的属性 '{prop_name}' 缺少 '＝'"),
                        Some(cur),
                        Some("格式: 属性名 ＝ 表达式"),
                    );
                    self.recover_in_parens();
                    break;
                }
                self.skip_newlines();
                let Some(value) = self.parse_expr() else {
                    self.recover_in_parens();
                    break;
                };
                let full_span = prop_span.merge(value.span());
                props.push(UiProp {
                    name: prop_name,
                    value,
                    span: full_span,
                });
                self.skip_newlines();
                if !self.eat(&TokenKind::Comma) {
                    break;
                }
                self.skip_newlines();
            }
            if !self.eat(&TokenKind::RParen) {
                let cur = self.peek().span;
                self.error(
                    format!("组件 '{raw_widget}' 属性列表缺少 ')'"),
                    Some(cur),
                    None,
                );
            }
        }
        self.consume_line_end();

        let children = if is_container_widget(&widget) {
            self.parse_ui_children(Some((&raw_widget, span)))
        } else {
            Vec::new()
        };

        Some(UiNode {
            widget,
            props,
            children,
            span,
        })
    }

    // ==================== Expressions ====================

    pub(super) fn parse_expr(&mut self) -> Option<Expr> {
        self.parse_or()
    }

    fn parse_or(&mut self) -> Option<Expr> {
        let mut left = self.parse_and()?;
        while self.eat(&TokenKind::Or) {
            let right = self.parse_and()?;
            let span = left.span().merge(right.span());
            left = Expr::Binary {
                op: BinOp::Or,
                left: Box::new(left),
                right: Box::new(right),
                span,
            };
        }
        Some(left)
    }

    fn parse_and(&mut self) -> Option<Expr> {
        let mut left = self.parse_equality()?;
        while self.eat(&TokenKind::And) {
            let right = self.parse_equality()?;
            let span = left.span().merge(right.span());
            left = Expr::Binary {
                op: BinOp::And,
                left: Box::new(left),
                right: Box::new(right),
                span,
            };
        }
        Some(left)
    }

    fn parse_equality(&mut self) -> Option<Expr> {
        let mut left = self.parse_comparison()?;
        loop {
            let op = match self.peek_kind() {
                TokenKind::Eq | TokenKind::EqEq => BinOp::Eq,
                TokenKind::NotEq => BinOp::NotEq,
                _ => break,
            };
            self.advance();
            let right = self.parse_comparison()?;
            let span = left.span().merge(right.span());
            left = Expr::Binary {
                op,
                left: Box::new(left),
                right: Box::new(right),
                span,
            };
        }
        Some(left)
    }

    fn parse_comparison(&mut self) -> Option<Expr> {
        let mut left = self.parse_additive()?;
        loop {
            let op = match self.peek_kind() {
                TokenKind::Gt => BinOp::Gt,
                TokenKind::Ge => BinOp::Ge,
                TokenKind::Lt => BinOp::Lt,
                TokenKind::Le => BinOp::Le,
                _ => break,
            };
            self.advance();
            let right = self.parse_additive()?;
            let span = left.span().merge(right.span());
            left = Expr::Binary {
                op,
                left: Box::new(left),
                right: Box::new(right),
                span,
            };
        }
        Some(left)
    }

    fn parse_additive(&mut self) -> Option<Expr> {
        let mut left = self.parse_multiplicative()?;
        loop {
            let op = match self.peek_kind() {
                TokenKind::Plus => BinOp::Add,
                TokenKind::Minus => BinOp::Sub,
                _ => break,
            };
            self.advance();
            let right = self.parse_multiplicative()?;
            let span = left.span().merge(right.span());
            left = Expr::Binary {
                op,
                left: Box::new(left),
                right: Box::new(right),
                span,
            };
        }
        Some(left)
    }

    fn parse_multiplicative(&mut self) -> Option<Expr> {
        let mut left = self.parse_unary()?;
        loop {
            let op = match self.peek_kind() {
                TokenKind::Star => BinOp::Mul,
                TokenKind::Slash => BinOp::Div,
                TokenKind::Percent => BinOp::Mod,
                _ => break,
            };
            self.advance();
            let right = self.parse_unary()?;
            let span = left.span().merge(right.span());
            left = Expr::Binary {
                op,
                left: Box::new(left),
                right: Box::new(right),
                span,
            };
        }
        Some(left)
    }

    fn parse_unary(&mut self) -> Option<Expr> {
        match self.peek_kind() {
            TokenKind::Minus => {
                let op_span = self.advance().span;
                let expr = self.parse_unary()?;
                let span = op_span.merge(expr.span());
                Some(Expr::Unary {
                    op: UnaryOp::Neg,
                    expr: Box::new(expr),
                    span,
                })
            }
            TokenKind::Bang => {
                let op_span = self.advance().span;
                let expr = self.parse_unary()?;
                let span = op_span.merge(expr.span());
                Some(Expr::Unary {
                    op: UnaryOp::Not,
                    expr: Box::new(expr),
                    span,
                })
            }
            TokenKind::Plus => {
                self.advance();
                self.parse_unary()
            }
            _ => self.parse_postfix(),
        }
    }

    fn parse_postfix(&mut self) -> Option<Expr> {
        let mut expr = self.parse_primary()?;
        loop {
            if self.eat(&TokenKind::Dot) {
                let (field, field_span) = self.expect_ident("'.' 后期望成员或方法名称")?;
                let span = expr.span().merge(field_span);
                expr = Expr::FieldAccess {
                    target: Box::new(expr),
                    field,
                    span,
                };
            } else if self.eat(&TokenKind::LParen) {
                self.skip_newlines();
                let mut args = Vec::new();
                while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RParen) {
                    let arg = self.parse_expr()?;
                    args.push(arg);
                    self.skip_newlines();
                    if !self.eat(&TokenKind::Comma) {
                        break;
                    }
                    self.skip_newlines();
                }
                let close_span = if matches!(self.peek_kind(), TokenKind::RParen) {
                    self.advance().span
                } else {
                    let cur = self.peek().span;
                    self.error("函数调用缺少右括号 ')'", Some(cur), None);
                    cur
                };
                let span = expr.span().merge(close_span);
                expr = Expr::Call {
                    callee: Box::new(expr),
                    args,
                    span,
                };
            } else {
                break;
            }
        }
        Some(expr)
    }

    fn parse_primary(&mut self) -> Option<Expr> {
        let tok = self.peek().clone();
        match tok.kind {
            TokenKind::Int(v) => {
                self.advance();
                Some(Expr::IntLit(v, tok.span))
            }
            TokenKind::Float(v, lex) => {
                self.advance();
                Some(Expr::FloatLit(v, lex, tok.span))
            }
            TokenKind::Str(s) => {
                self.advance();
                Some(Expr::StringLit(s, tok.span))
            }
            TokenKind::Bool(b) => {
                self.advance();
                Some(Expr::BoolLit(b, tok.span))
            }
            TokenKind::Ident(name) if name == "空列表" => {
                self.advance();
                Some(Expr::ListLit(Vec::new(), tok.span))
            }
            TokenKind::Ident(name) => {
                self.advance();
                Some(Expr::Ident(name, tok.span))
            }
            TokenKind::LBracket => {
                let start_span = self.advance().span;
                self.skip_newlines();
                let mut items = Vec::new();
                while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RBracket) {
                    let Some(item) = self.parse_expr() else {
                        while !self.is_eof()
                            && !matches!(self.peek_kind(), TokenKind::RBracket | TokenKind::Newline)
                        {
                            self.advance();
                        }
                        break;
                    };
                    items.push(item);
                    self.skip_newlines();
                    if !self.eat(&TokenKind::Comma) {
                        break;
                    }
                    self.skip_newlines();
                }
                let end_span = if matches!(self.peek_kind(), TokenKind::RBracket) {
                    self.advance().span
                } else {
                    let cur = self.peek().span;
                    self.error("列表字面量缺少右方括号 ']'", Some(cur), None);
                    cur
                };
                Some(Expr::ListLit(items, start_span.merge(end_span)))
            }
            TokenKind::LParen => {
                self.advance();
                self.skip_newlines();
                let inner = self.parse_expr()?;
                self.skip_newlines();
                if !self.eat(&TokenKind::RParen) {
                    let cur = self.peek().span;
                    self.error("括号表达式缺少右括号 ')'", Some(cur), None);
                }
                Some(inner)
            }
            _ => {
                self.error(
                    format!("期望表达式，实际遇到 {:?}", tok.kind),
                    Some(tok.span),
                    None,
                );
                None
            }
        }
    }
}
