//! Recursive-descent parser for OpenEasy Mobile `.e.txt` source files.

use crate::ast::{
    is_container_widget, BinOp, Expr, ExternalBindingDecl, PageDecl, Param, Program, StateDecl,
    Stmt, Subroutine, TypeName, UiNode, UiProp, UnaryOp,
};
use crate::lexer::{Token, TokenKind};
use crate::span::{Diagnostic, Span};

/// Parse a token stream (from [`crate::lexer::tokenize`]) into a typed [`Program`].
pub fn parse(tokens: &[Token]) -> Result<Program, Vec<Diagnostic>> {
    let mut parser = Parser {
        tokens,
        pos: 0,
        diagnostics: Vec::new(),
    };
    let program = parser.parse_program();
    if parser.diagnostics.is_empty() {
        Ok(program)
    } else {
        Err(parser.diagnostics)
    }
}

/// Parse a single expression starting at `*pos` in `tokens` (reused by `ui_ez`).
pub(crate) fn parse_expr_from_cursor(
    tokens: &[Token],
    pos: &mut usize,
    diagnostics: &mut Vec<Diagnostic>,
) -> Option<Expr> {
    let mut parser = Parser {
        tokens,
        pos: *pos,
        diagnostics: Vec::new(),
    };
    let expr = parser.parse_expr();
    *pos = parser.pos;
    diagnostics.extend(parser.diagnostics);
    expr
}

struct Parser<'a> {
    tokens: &'a [Token],
    pos: usize,
    diagnostics: Vec<Diagnostic>,
}

impl<'a> Parser<'a> {
    fn parse_program(&mut self) -> Program {
        let mut program = Program {
            version: None,
            app_name: String::new(),
            package_name: String::new(),
            has_explicit_app_name: false,
            has_explicit_package_name: false,
            assembly_name: None,
            imports: Vec::new(),
            external_bindings: Vec::new(),
            states: Vec::new(),
            subroutines: Vec::new(),
            pages: Vec::new(),
        };

        self.skip_newlines();
        while !self.is_eof() {
            match self.peek_kind() {
                TokenKind::Dot => {
                    let dot_span = self.advance().span;
                    let Some((kw, kw_span)) = self.expect_ident(
                        "期望指令名称（如 版本 / 移动程序 / 程序集 / 引用支持库 / 引用外部库 / 子程序）",
                    ) else {
                        self.skip_to_next_line();
                        self.skip_newlines();
                        continue;
                    };
                    let header_span = dot_span.merge(kw_span);
                    match kw.as_str() {
                        "版本" => {
                            if let Some(ver) = self.parse_version_number() {
                                program.version = Some(ver);
                            }
                            self.consume_line_end();
                        }
                        "移动程序" => {
                            self.parse_mobile_app_header(&mut program);
                            self.consume_line_end();
                        }
                        "程序集" => {
                            if let Some((asm_name, _)) = self.try_ident() {
                                program.assembly_name = Some(asm_name);
                            }
                            self.skip_to_next_line();
                        }
                        "引用支持库" => {
                            if let Some(lib_name) = self.parse_dotted_or_string_name("支持库名称") {
                                program.imports.push(lib_name);
                            }
                            self.consume_line_end();
                        }
                        "引用外部库" => {
                            if let Some(decl) = self.parse_external_binding_decl(header_span) {
                                program.external_bindings.push(decl);
                            }
                            self.consume_line_end();
                        }
                        "子程序" => {
                            if let Some(sub) = self.parse_subroutine(header_span) {
                                program.subroutines.push(sub);
                            }
                        }
                        other => {
                            self.error(
                                format!("未知的顶层指令 '.{other}'"),
                                Some(header_span),
                                Some(
                                    "合法顶层指令: .版本 / .移动程序 / .程序集 / .引用支持库 / .引用外部库 / .子程序",
                                ),
                            );
                            self.skip_to_next_line();
                        }
                    }
                }
                TokenKind::At => {
                    let at_span = self.advance().span;
                    let Some((kw, kw_span)) = self.expect_ident("期望声明关键字（如 状态 / 页面）") else {
                        self.skip_to_next_line();
                        self.skip_newlines();
                        continue;
                    };
                    let header_span = at_span.merge(kw_span);
                    match kw.as_str() {
                        "状态" => {
                            if let Some(state) = self.parse_state_decl(header_span) {
                                program.states.push(state);
                            }
                            self.consume_line_end();
                        }
                        "页面" => {
                            if let Some(page) = self.parse_page_decl(header_span) {
                                program.pages.push(page);
                            }
                        }
                        other => {
                            self.error(
                                format!("未知的顶层注解 '@{other}'"),
                                Some(header_span),
                                Some("合法顶层注解: @状态 / @页面"),
                            );
                            self.skip_to_next_line();
                        }
                    }
                }
                _ => {
                    let tok = self.peek().clone();
                    self.error(
                        format!("顶层出现未预期的语法元素: {:?}", tok.kind),
                        Some(tok.span),
                        Some("顶层仅允许 .版本 / .移动程序 / .程序集 / .引用支持库 / .引用外部库 / @状态 / .子程序 / @页面"),
                    );
                    self.skip_to_next_line();
                }
            }
            self.skip_newlines();
        }

        if program.app_name.is_empty() {
            program.app_name = "OpenEasyMobileApp".to_string();
        }
        if program.package_name.is_empty() {
            program.package_name = "com.openeasy.mobile.generated".to_string();
        }
        program
    }

    fn parse_version_number(&mut self) -> Option<i64> {
        match self.peek_kind().clone() {
            TokenKind::Int(v) => {
                self.advance();
                Some(v)
            }
            TokenKind::Float(v, _) => {
                self.advance();
                Some(v as i64)
            }
            _ => {
                let span = self.peek().span;
                self.error("'.版本' 后期望整数版本号（例如 '.版本 2'）", Some(span), None);
                None
            }
        }
    }

    fn parse_mobile_app_header(&mut self, program: &mut Program) {
        if let Some(name) = self.parse_dotted_or_string_name("应用名称") {
            program.app_name = name;
            program.has_explicit_app_name = true;
        } else {
            return;
        }
        if self.eat(&TokenKind::Comma) {
            if let Some(pkg) = self.parse_dotted_or_string_name("包名") {
                program.package_name = pkg;
                program.has_explicit_package_name = true;
            }
        }
    }

    fn parse_external_binding_decl(&mut self, header_span: Span) -> Option<ExternalBindingDecl> {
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

    fn parse_dotted_or_string_name(&mut self, label: &str) -> Option<String> {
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
                        if let Some((seg, _)) = self.expect_ident(&format!("{label} '.' 后期望标识符")) {
                            out.push_str(&seg);
                        } else {
                            break;
                        }
                    } else if self.eat(&TokenKind::Minus) {
                        out.push('-');
                        if let Some((seg, _)) = self.expect_ident(&format!("{label} '-' 后期望标识符")) {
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

    fn parse_state_decl(&mut self, header_span: Span) -> Option<StateDecl> {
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
        let (ty_name, _) = self.expect_ident("期望状态类型（如 整数型 / 小数型 / 文本型 / 逻辑型）")?;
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
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    fn parse_subroutine(&mut self, header_span: Span) -> Option<Subroutine> {
        let (name, name_span) = self.expect_ident("'.子程序' 后期望子程序名称")?;
        let mut return_type = None;

        if self.eat(&TokenKind::Comma) {
            if let Some((ty_ident, _)) = self.try_ident() {
                if !matches!(ty_ident.as_str(), "公开" | "私有") {
                    return_type = Some(TypeName::from_zh(&ty_ident));
                }
                // Optional trailing visibility modifier `, 公开` & e26 remark column
                if self.eat(&TokenKind::Comma) {
                    let _ = self.try_ident();
                }
            } else if self.eat(&TokenKind::Comma) {
                // Canonical e26 form: `.子程序 名称, , 公开`
                let _ = self.try_ident();
            }
            // Allow optional e26 4th remark column on `.子程序` header
            if self.eat(&TokenKind::Comma) {
                self.skip_to_next_line();
            } else {
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        let mut params = Vec::new();
        let mut body = Vec::new();

        self.skip_newlines();
        while !self.is_eof() && !self.is_at_top_level_header() {
            if self.peek_dot_keyword("参数") {
                let p_start = self.advance().span;
                self.advance(); // `参数`
                if let Some((p_name, p_span)) = self.expect_ident("'.参数' 后期望参数名") {
                    if self.eat(&TokenKind::Comma) {
                        if let Some((ty_ident, ty_span)) = self.expect_ident("期望参数类型") {
                            params.push(Param {
                                name: p_name,
                                ty: TypeName::from_zh(&ty_ident),
                                span: p_start.merge(p_span).merge(ty_span),
                            });
                        }
                    } else {
                        let span = self.peek().span;
                        self.error(
                            format!("参数 '{p_name}' 缺少逗号与类型"),
                            Some(span),
                            Some("格式: .参数 名称, 类型"),
                        );
                    }
                }
                self.consume_line_end();
                self.skip_newlines();
                continue;
            }

            if let Some(stmt) = self.parse_stmt() {
                body.push(stmt);
            }
            self.skip_newlines();
        }

        Some(Subroutine {
            name,
            return_type,
            params,
            body,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    fn parse_stmt_block(&mut self, terminators: &[&str]) -> Vec<Stmt> {
        let mut stmts = Vec::new();
        self.skip_newlines();
        while !self.is_eof() && !self.is_at_top_level_header() {
            if let TokenKind::Ident(ref kw) = self.peek_kind() {
                if terminators.iter().any(|t| t == kw) {
                    break;
                }
            }
            if let Some(stmt) = self.parse_stmt() {
                stmts.push(stmt);
            }
            self.skip_newlines();
        }
        stmts
    }

    fn parse_stmt(&mut self) -> Option<Stmt> {
        // `.局部变量 名称, 类型 [, 初值]`
        if self.peek_dot_keyword("局部变量") {
            let dot_span = self.advance().span;
            self.advance(); // `局部变量`
            let (name, name_span) = self.expect_ident("'.局部变量' 后期望变量名")?;
            if !self.eat(&TokenKind::Comma) {
                let span = self.peek().span;
                self.error(
                    format!("局部变量 '{name}' 缺少逗号与类型"),
                    Some(span),
                    Some("格式: .局部变量 名称, 类型 [, 初值]"),
                );
                self.skip_to_next_line();
                return None;
            }
            let (ty_ident, ty_span) = self.expect_ident("期望局部变量类型")?;
            let ty = TypeName::from_zh(&ty_ident);
            let init = if self.eat(&TokenKind::Comma) {
                self.parse_expr()
            } else {
                None
            };
            self.consume_line_end();
            return Some(Stmt::LocalVar {
                name,
                ty,
                init,
                span: dot_span.merge(name_span).merge(ty_span),
            });
        }

        // Keyword statements: `如果真`, `如果`, `计次循环首`, `判断循环首`, `跳出循环`, `到循环尾`, `返回`
        if let TokenKind::Ident(kw) = self.peek_kind().clone() {
            match kw.as_str() {
                "如果真" => return self.parse_if_true(),
                "如果" => return self.parse_if_else(),
                "计次循环首" => return self.parse_count_loop(),
                "判断循环首" => return self.parse_while_loop(),
                "跳出循环" => return self.parse_break(),
                "到循环尾" => return self.parse_continue(),
                "返回" => return self.parse_return(),
                "否则" | "否则如果" | "如果结束" | "结束如果" | "如果真结束" | "结束如果真"
                | "计次循环尾" | "判断循环尾" => {
                    let tok = self.advance().clone();
                    self.error(
                        format!("发现未匹配的控制流关键字 '{}'", kw),
                        Some(tok.span),
                        None,
                    );
                    self.skip_to_next_line();
                    return None;
                }
                _ => {}
            }
        }

        // Assignment: `<ident> ＝ <expr>` (single `=` / `＝`, not `==`)
        if let TokenKind::Ident(target) = self.peek_kind().clone() {
            if matches!(self.peek_n_kind(1), TokenKind::Eq) {
                let target_span = self.advance().span;
                self.advance(); // consume `＝` / `=`
                let value = self.parse_expr()?;
                let end_span = value.span();
                self.consume_line_end();
                return Some(Stmt::Assign {
                    target,
                    value,
                    span: target_span.merge(end_span),
                });
            }
        }

        // Expression statement (e.g. subroutine or runtime call)
        let expr = match self.parse_expr() {
            Some(e) => e,
            None => {
                self.skip_to_next_line();
                return None;
            }
        };
        let span = expr.span();
        self.consume_line_end();
        Some(Stmt::ExprStmt { expr, span })
    }

    fn parse_if_true(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `如果真`
        let cond = self.parse_condition_expr("如果真")?;
        self.consume_line_end();
        let body = self.parse_stmt_block(&["如果真结束", "结束如果真"]);

        if self.eat_ident("如果真结束") || self.eat_ident("结束如果真") {
            self.consume_line_end();
        } else {
            self.error(
                "'如果真' 语句块缺少闭合关键字 '如果真结束'",
                Some(start_span),
                Some("请在条件块末尾添加 '如果真结束'"),
            );
        }

        Some(Stmt::IfTrue {
            cond,
            body,
            span: start_span,
        })
    }

    fn parse_if_else(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `如果`
        let cond = self.parse_condition_expr("如果")?;
        self.consume_line_end();

        let then_body = self.parse_stmt_block(&["否则如果", "否则", "如果结束", "结束如果"]);
        let mut else_body = Vec::new();

        if self.peek_ident("否则如果") {
            if let Some(nested) = self.parse_else_if_chain() {
                else_body.push(nested);
            }
        } else if self.eat_ident("否则") {
            self.consume_line_end();
            else_body = self.parse_stmt_block(&["如果结束", "结束如果"]);
        }

        if self.eat_ident("如果结束") || self.eat_ident("结束如果") {
            self.consume_line_end();
        } else {
            self.error(
                "'如果' 语句块缺少闭合关键字 '如果结束'",
                Some(start_span),
                Some("请在条件块末尾添加 '如果结束'"),
            );
        }

        Some(Stmt::IfElse {
            cond,
            then_body,
            else_body,
            span: start_span,
        })
    }

    fn parse_else_if_chain(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `否则如果`
        let cond = self.parse_condition_expr("否则如果")?;
        self.consume_line_end();

        let then_body = self.parse_stmt_block(&["否则如果", "否则", "如果结束", "结束如果"]);
        let mut else_body = Vec::new();

        if self.peek_ident("否则如果") {
            if let Some(nested) = self.parse_else_if_chain() {
                else_body.push(nested);
            }
        } else if self.eat_ident("否则") {
            self.consume_line_end();
            else_body = self.parse_stmt_block(&["如果结束", "结束如果"]);
        }

        Some(Stmt::IfElse {
            cond,
            then_body,
            else_body,
            span: start_span,
        })
    }

    fn parse_condition_expr(&mut self, kw: &str) -> Option<Expr> {
        if self.eat(&TokenKind::LParen) {
            self.skip_newlines();
            let cond = self.parse_expr()?;
            self.skip_newlines();
            if !self.eat(&TokenKind::RParen) {
                let span = self.peek().span;
                self.error(format!("'{kw}' 条件缺少右括号 ')'"), Some(span), None);
            }
            Some(cond)
        } else {
            self.parse_expr()
        }
    }

    fn parse_count_loop(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `计次循环首`
        if !self.eat(&TokenKind::LParen) {
            let span = self.peek().span;
            self.error(
                "'计次循环首' 后期望 '('",
                Some(span),
                Some("格式: 计次循环首 (循环次数, 计数变量)"),
            );
            self.skip_to_next_line();
            return None;
        }
        self.skip_newlines();
        let count = self.parse_expr()?;
        self.skip_newlines();

        let var = if self.eat(&TokenKind::Comma) {
            self.skip_newlines();
            let (name, _) = self.expect_ident("'计次循环首' 第二个参数期望循环变量标识符")?;
            self.skip_newlines();
            Some(name)
        } else {
            None
        };

        if !self.eat(&TokenKind::RParen) {
            let span = self.peek().span;
            self.error("'计次循环首' 缺少右括号 ')'", Some(span), None);
        }
        self.consume_line_end();

        let body = self.parse_stmt_block(&["计次循环尾"]);

        if self.eat_ident("计次循环尾") {
            if self.eat(&TokenKind::LParen) {
                self.skip_newlines();
                let _ = self.eat(&TokenKind::RParen);
            }
            self.consume_line_end();
        } else {
            self.error(
                "'计次循环首' 缺少闭合关键字 '计次循环尾 ()'",
                Some(start_span),
                Some("请在循环体末尾添加 '计次循环尾 ()'"),
            );
        }

        Some(Stmt::CountLoop {
            count,
            var,
            body,
            span: start_span,
        })
    }

    fn parse_while_loop(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `判断循环首`
        let cond = self.parse_condition_expr("判断循环首")?;
        self.consume_line_end();

        let body = self.parse_stmt_block(&["判断循环尾"]);

        if self.eat_ident("判断循环尾") {
            if self.eat(&TokenKind::LParen) {
                self.skip_newlines();
                let _ = self.eat(&TokenKind::RParen);
            }
            self.consume_line_end();
        } else {
            self.error(
                "'判断循环首' 缺少闭合关键字 '判断循环尾 ()'",
                Some(start_span),
                Some("请在循环体末尾添加 '判断循环尾 ()'"),
            );
        }

        Some(Stmt::While {
            cond,
            body,
            span: start_span,
        })
    }

    fn parse_break(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `跳出循环`
        let mut end_span = start_span;
        if self.eat(&TokenKind::LParen) {
            self.skip_newlines();
            if matches!(self.peek_kind(), TokenKind::RParen) {
                end_span = self.advance().span;
            } else {
                let cur = self.peek().span;
                self.error("'跳出循环' 不接受参数且缺少右括号 ')'", Some(cur), None);
                self.recover_in_parens();
                let _ = self.eat(&TokenKind::RParen);
            }
        }
        self.consume_line_end();
        Some(Stmt::Break(start_span.merge(end_span)))
    }

    fn parse_continue(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `到循环尾`
        let mut end_span = start_span;
        if self.eat(&TokenKind::LParen) {
            self.skip_newlines();
            if matches!(self.peek_kind(), TokenKind::RParen) {
                end_span = self.advance().span;
            } else {
                let cur = self.peek().span;
                self.error("'到循环尾' 不接受参数且缺少右括号 ')'", Some(cur), None);
                self.recover_in_parens();
                let _ = self.eat(&TokenKind::RParen);
            }
        }
        self.consume_line_end();
        Some(Stmt::Continue(start_span.merge(end_span)))
    }

    fn parse_return(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `返回`
        let value = if self.eat(&TokenKind::LParen) {
            self.skip_newlines();
            if self.eat(&TokenKind::RParen) {
                None
            } else {
                let expr = self.parse_expr();
                self.skip_newlines();
                if !self.eat(&TokenKind::RParen) {
                    let span = self.peek().span;
                    self.error("'返回' 语句缺少右括号 ')'", Some(span), None);
                }
                expr
            }
        } else if matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof) {
            None
        } else {
            self.parse_expr()
        };
        self.consume_line_end();
        Some(Stmt::Return {
            value,
            span: start_span,
        })
    }

    fn parse_page_decl(&mut self, header_span: Span) -> Option<PageDecl> {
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
                        if closing_target == container_name || closing_target == "组件" {
                            self.advance();
                            self.consume_line_end();
                            break;
                        } else {
                            let tok = self.advance().clone();
                            self.error(
                                format!(
                                    "闭合标签 '{ident}' 与当前容器 '{container_name}' 不匹配"
                                ),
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
        let (widget, span) = self.expect_ident("期望界面组件名称")?;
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
                        format!("组件 '{widget}' 的属性 '{prop_name}' 缺少 '＝'"),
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
                self.error(format!("组件 '{widget}' 属性列表缺少 ')'"), Some(cur), None);
            }
        }
        self.consume_line_end();

        let children = if is_container_widget(&widget) {
            self.parse_ui_children(Some((&widget, span)))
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

    fn parse_expr(&mut self) -> Option<Expr> {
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
                            && !matches!(
                                self.peek_kind(),
                                TokenKind::RBracket | TokenKind::Newline
                            )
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

    // ==================== Cursor Helpers ====================

    fn peek(&self) -> &Token {
        self.tokens
            .get(self.pos)
            .unwrap_or_else(|| self.tokens.last().expect("tokens always ends with Eof"))
    }

    fn peek_kind(&self) -> &TokenKind {
        &self.peek().kind
    }

    fn peek_n_kind(&self, offset: usize) -> &TokenKind {
        self.tokens
            .get(self.pos + offset)
            .map(|t| &t.kind)
            .unwrap_or(&TokenKind::Eof)
    }

    fn advance(&mut self) -> &Token {
        let idx = self.pos;
        if self.pos + 1 < self.tokens.len() {
            self.pos += 1;
        }
        &self.tokens[idx]
    }

    fn is_eof(&self) -> bool {
        matches!(self.peek_kind(), TokenKind::Eof)
    }

    fn eat(&mut self, expected: &TokenKind) -> bool {
        if self.peek_kind() == expected {
            self.advance();
            true
        } else {
            false
        }
    }

    fn try_ident(&mut self) -> Option<(String, Span)> {
        if let TokenKind::Ident(s) = self.peek_kind().clone() {
            let span = self.advance().span;
            Some((s, span))
        } else {
            None
        }
    }

    fn expect_ident(&mut self, msg: &str) -> Option<(String, Span)> {
        if let Some(pair) = self.try_ident() {
            Some(pair)
        } else {
            let span = self.peek().span;
            self.error(msg, Some(span), None);
            None
        }
    }

    fn peek_ident(&self, kw: &str) -> bool {
        matches!(self.peek_kind(), TokenKind::Ident(s) if s == kw)
    }

    fn eat_ident(&mut self, kw: &str) -> bool {
        if self.peek_ident(kw) {
            self.advance();
            true
        } else {
            false
        }
    }

    fn peek_dot_keyword(&self, kw: &str) -> bool {
        matches!(self.peek_kind(), TokenKind::Dot)
            && matches!(self.peek_n_kind(1), TokenKind::Ident(s) if s == kw)
    }

    fn peek_at_keyword(&self, kw: &str) -> bool {
        matches!(self.peek_kind(), TokenKind::At)
            && matches!(self.peek_n_kind(1), TokenKind::Ident(s) if s == kw)
    }

    fn is_at_top_level_header(&self) -> bool {
        if matches!(self.peek_kind(), TokenKind::Dot) {
            matches!(
                self.peek_n_kind(1),
                TokenKind::Ident(s)
                    if matches!(
                        s.as_str(),
                        "版本" | "移动程序" | "程序集" | "引用支持库" | "引用外部库" | "子程序"
                    )
            )
        } else if matches!(self.peek_kind(), TokenKind::At) {
            matches!(
                self.peek_n_kind(1),
                TokenKind::Ident(s) if matches!(s.as_str(), "状态" | "页面")
            )
        } else {
            false
        }
    }

    fn skip_newlines(&mut self) {
        while matches!(self.peek_kind(), TokenKind::Newline) {
            self.advance();
        }
    }

    fn consume_line_end(&mut self) {
        if !matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof) {
            let tok = self.peek().clone();
            self.error(
                format!("行末出现多余的语法元素: {:?}", tok.kind),
                Some(tok.span),
                None,
            );
            self.skip_to_next_line();
        }
        self.skip_newlines();
    }

    fn skip_to_next_line(&mut self) {
        while !matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof) {
            self.advance();
        }
        self.skip_newlines();
    }

    fn recover_in_parens(&mut self) {
        while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RParen | TokenKind::Comma) {
            self.advance();
        }
    }

    fn error(&mut self, msg: impl Into<String>, span: Option<Span>, hint: Option<&str>) {
        let mut diag = Diagnostic::error(msg, span);
        if let Some(h) = hint {
            diag = diag.with_hint(h);
        }
        self.diagnostics.push(diag);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::lexer::tokenize;

    #[test]
    fn parses_complete_program_with_subroutines_and_ui_tree() {
        let src = "\
.版本 2
.移动程序 体态打卡助手, com.openeasy.mobile.generated
.引用支持库 openeasy_mobile_core

@状态 深色模式, 逻辑型, 假
@状态 综合评分, 整数型, 92
@状态 头倾角, 小数型, 2.4

.子程序 初始化
    .局部变量 次数, 整数型, 3
    .局部变量 索引, 整数型
    计次循环首 (次数, 索引)
        如果真 (索引 ＝ 3)
            综合评分 ＝ 95
        如果真结束
    计次循环尾 ()

.子程序 切换主题
    如果 (深色模式)
        深色模式 ＝ 假
    否则
        深色模式 ＝ 真
    如果结束

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 14)
        液态玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
            文本 (内容 ＝ “体态打卡助手”, 样式 ＝ “标题”)
            胶囊标签 (文字 ＝ “切换主题”, 高亮 ＝ 深色模式, 点击 ＝ 切换主题)
        结束液态玻璃卡片
    结束滚动区域
@结束页面
";
        let tokens = tokenize(src).expect("lex");
        let prog = parse(&tokens).expect("parse");
        assert_eq!(prog.version, Some(2));
        assert_eq!(prog.app_name, "体态打卡助手");
        assert_eq!(prog.package_name, "com.openeasy.mobile.generated");
        assert_eq!(prog.imports, vec!["openeasy_mobile_core"]);
        assert_eq!(prog.states.len(), 3);
        assert_eq!(prog.subroutines.len(), 2);
        assert_eq!(prog.pages.len(), 1);
        assert_eq!(prog.pages[0].children.len(), 1);
        assert_eq!(prog.pages[0].children[0].widget, "滚动区域");
        assert_eq!(prog.pages[0].children[0].children[0].widget, "液态玻璃卡片");
        assert_eq!(
            prog.pages[0].children[0].children[0].children.len(),
            2
        );
    }
}
