//! Imperative statement, structured error handling (`.尝试` / `.出错` / `返回错误`),
//! and compound assignment parsing.

use crate::ast::{CompoundOp, Expr, Stmt, TypeName};
use crate::lexer::TokenKind;
use crate::span::Span;

use super::Parser;

impl<'a> Parser<'a> {
    pub(super) fn parse_stmt_block(&mut self, terminators: &[&str]) -> Vec<Stmt> {
        let mut stmts = Vec::new();
        self.skip_newlines();
        while !self.is_eof() && !self.is_at_top_level_header() {
            let hit_terminator = terminators.iter().any(|t| {
                if let Some(dot_kw) = t.strip_prefix('.') {
                    self.peek_dot_keyword(dot_kw)
                } else {
                    self.peek_ident(t)
                }
            });
            if hit_terminator {
                break;
            }
            if let Some(stmt) = self.parse_stmt() {
                stmts.push(stmt);
            }
            self.skip_newlines();
        }
        stmts
    }

    pub(super) fn parse_stmt(&mut self) -> Option<Stmt> {
        // 1. `.局部变量` (both standard 5-column and 3-column inline-init forms)
        if self.peek_dot_keyword("局部变量") {
            return self.parse_local_var_stmt();
        }

        // 2. `.尝试 ... .出错 [(错误)] ... .尝试结束`
        if self.peek_dot_keyword("尝试") {
            return self.parse_try_catch();
        }
        if self.peek_dot_keyword("出错") || self.peek_dot_keyword("尝试结束") {
            let dot_span = self.advance().span;
            let (kw, kw_span) = self.try_ident().expect("checked dot keyword");
            self.error(
                format!("发现未匹配的错误处理关键字 '.{kw}'"),
                Some(dot_span.merge(kw_span)),
                None,
            );
            self.skip_to_next_line();
            return None;
        }
        if self.peek_dot_keyword("属性") {
            let dot_span = self.advance().span;
            let kw_span = self.advance().span;
            self.error(
                "'.属性' 只能紧跟在声明头（如 .子程序 / .参数 / .局部变量）之后，不能出现在普通语句之后",
                Some(dot_span.merge(kw_span)),
                None,
            );
            self.skip_to_next_line();
            return None;
        }

        // 3. Prefix `++target` / `--target`
        if matches!(self.peek_kind(), TokenKind::PlusPlus | TokenKind::MinusMinus) {
            let is_inc = matches!(self.peek_kind(), TokenKind::PlusPlus);
            let op_span = self.advance().span;
            let Some((target, fields, lv_span)) = self.try_parse_lvalue_chain() else {
                let cur = self.peek().span;
                self.error("自增/自减运算符后期望变量或成员路径", Some(cur), None);
                self.skip_to_next_line();
                return None;
            };
            self.consume_line_end();
            return Some(Stmt::CompoundAssign {
                target,
                fields,
                op: if is_inc {
                    CompoundOp::AddAssign
                } else {
                    CompoundOp::SubAssign
                },
                value: Expr::IntLit(1, op_span),
                span: op_span.merge(lv_span),
            });
        }

        // 4. Control-flow and error-returning keywords
        if let TokenKind::Ident(kw) = self.peek_kind().clone() {
            match kw.as_str() {
                "如果真" => return self.parse_if_true(),
                "如果" => return self.parse_if_else(),
                "计次循环首" => return self.parse_count_loop(),
                "判断循环首" => return self.parse_while_loop(),
                "跳出循环" => return self.parse_break(),
                "到循环尾" => return self.parse_continue(),
                "返回" => return self.parse_return(),
                "返回错误" => return self.parse_return_error(),
                "否则" | "否则如果" | "如果结束" | "结束如果" | "如果真结束" | "结束如果真"
                | "计次循环尾" | "判断循环尾" => {
                    let tok = self.advance().clone();
                    self.error(
                        format!("发现未匹配的控制流关键字 '{kw}'"),
                        Some(tok.span),
                        None,
                    );
                    self.skip_to_next_line();
                    return None;
                }
                _ => {}
            }
        }

        // 5. LValue assignment (`=`), compound assignment (`+=`, `-=`, `*=`, `/=`, `%=`), or postfix `++`/`--`
        if matches!(self.peek_kind(), TokenKind::Ident(_)) {
            let saved_pos = self.pos;
            if let Some((target, fields, lv_span)) = self.try_parse_lvalue_chain() {
                match self.peek_kind() {
                    TokenKind::Eq => {
                        self.advance();
                        let value = self.parse_expr()?;
                        let end_span = value.span();
                        self.consume_line_end();
                        return Some(Stmt::Assign {
                            target,
                            fields,
                            value,
                            span: lv_span.merge(end_span),
                        });
                    }
                    TokenKind::PlusAssign
                    | TokenKind::MinusAssign
                    | TokenKind::StarAssign
                    | TokenKind::SlashAssign
                    | TokenKind::PercentAssign => {
                        let op = match self.advance().kind {
                            TokenKind::PlusAssign => CompoundOp::AddAssign,
                            TokenKind::MinusAssign => CompoundOp::SubAssign,
                            TokenKind::StarAssign => CompoundOp::MulAssign,
                            TokenKind::SlashAssign => CompoundOp::DivAssign,
                            TokenKind::PercentAssign => CompoundOp::ModAssign,
                            _ => unreachable!(),
                        };
                        let value = self.parse_expr()?;
                        let end_span = value.span();
                        self.consume_line_end();
                        return Some(Stmt::CompoundAssign {
                            target,
                            fields,
                            op,
                            value,
                            span: lv_span.merge(end_span),
                        });
                    }
                    TokenKind::PlusPlus | TokenKind::MinusMinus => {
                        let is_inc = matches!(self.peek_kind(), TokenKind::PlusPlus);
                        let op_span = self.advance().span;
                        self.consume_line_end();
                        return Some(Stmt::CompoundAssign {
                            target,
                            fields,
                            op: if is_inc {
                                CompoundOp::AddAssign
                            } else {
                                CompoundOp::SubAssign
                            },
                            value: Expr::IntLit(1, op_span),
                            span: lv_span.merge(op_span),
                        });
                    }
                    _ => {
                        self.pos = saved_pos;
                    }
                }
            } else {
                self.pos = saved_pos;
            }
        }

        // 6. Expression statement (e.g. subroutine or runtime call)
        let Some(expr) = self.parse_expr() else {
            self.skip_to_next_line();
            return None;
        };
        let span = expr.span();
        self.consume_line_end();
        Some(Stmt::ExprStmt { expr, span })
    }

    fn try_parse_lvalue_chain(&mut self) -> Option<(String, Vec<String>, Span)> {
        let (target, mut span) = self.try_ident()?;
        let mut fields = Vec::new();
        while self.eat(&TokenKind::Dot) {
            let (field, f_span) = self.try_ident()?;
            span = span.merge(f_span);
            fields.push(field);
        }
        Some((target, fields, span))
    }

    fn parse_local_var_stmt(&mut self) -> Option<Stmt> {
        let dot_span = self.advance().span;
        self.advance(); // `局部变量`
        let (name, name_span) = self.expect_ident("'.局部变量' 后期望变量名")?;
        if !self.eat(&TokenKind::Comma) {
            let span = self.peek().span;
            self.error(
                format!("局部变量 '{name}' 缺少逗号与类型"),
                Some(span),
                Some("格式: .局部变量 名称, 类型 [, 静态, \"数组维度\", 备注] 或 .局部变量 名称, 类型 [, 初值]"),
            );
            self.skip_to_next_line();
            return None;
        }
        let (ty_ident, ty_span) = self.expect_ident("期望局部变量类型")?;
        let ty = TypeName::from_zh(&ty_ident);
        let mut is_static = false;
        let mut array_bounds = Vec::new();
        let mut init = None;

        if self.eat(&TokenKind::Comma) {
            let is_standard_table = matches!(self.peek_kind(), TokenKind::Comma)
                || self.is_at_line_end()
                || self.peek_ident("静态")
                || self.peek_ident("非静态");

            if is_standard_table {
                if self.eat_ident("静态") {
                    is_static = true;
                } else {
                    let _ = self.eat_ident("非静态");
                }
                if self.eat(&TokenKind::Comma) {
                    if let TokenKind::Str(bounds_str) = self.peek_kind().clone() {
                        let b_span = self.advance().span;
                        array_bounds = self.parse_array_bounds(&bounds_str, b_span);
                    }
                    if self.eat(&TokenKind::Comma) {
                        self.skip_to_next_line();
                    } else {
                        self.consume_line_end();
                    }
                } else {
                    self.consume_line_end();
                }
            } else {
                init = self.parse_expr();
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        let mut attrs = Vec::new();
        self.collect_trailing_attrs(&mut attrs);

        Some(Stmt::LocalVar {
            name,
            ty,
            is_static,
            array_bounds,
            init,
            attrs,
            span: dot_span.merge(name_span).merge(ty_span),
        })
    }

    fn parse_try_catch(&mut self) -> Option<Stmt> {
        let dot_span = self.advance().span;
        let kw_span = self.advance().span; // `尝试`
        let start_span = dot_span.merge(kw_span);
        self.consume_line_end();

        let try_body = self.parse_stmt_block(&[".出错", ".尝试结束"]);

        if !self.peek_dot_keyword("出错") {
            if self.peek_dot_keyword("尝试结束") {
                let end_dot = self.advance().span;
                let end_kw = self.advance().span;
                self.consume_line_end();
                self.error(
                    "'.尝试' 语句块缺少 '.出错' 分支",
                    Some(start_span.merge(end_dot).merge(end_kw)),
                    Some("格式: .尝试 ... .出错 (错误) ... .尝试结束"),
                );
            } else {
                self.error(
                    "'.尝试' 语句块未闭合，缺少 '.出错' 分支与 '.尝试结束'",
                    Some(start_span),
                    Some("请在错误处理块中补充 '.出错 (错误)' 与 '.尝试结束'"),
                );
            }
            return None;
        }

        let catch_dot = self.advance().span;
        let catch_kw = self.advance().span; // `出错`
        let mut catch_span = catch_dot.merge(catch_kw);
        let mut catch_var = None;

        if self.eat(&TokenKind::LParen) {
            self.skip_newlines();
            if !self.eat(&TokenKind::RParen) {
                let (var_name, var_span) = self.expect_ident("'.出错 (' 后期望错误变量名称")?;
                catch_span = catch_span.merge(var_span);
                catch_var = Some(var_name);
                self.skip_newlines();
                if !self.eat(&TokenKind::RParen) {
                    let cur = self.peek().span;
                    self.error("'.出错' 参数缺少右括号 ')'", Some(cur), None);
                }
            }
        } else if !self.is_at_line_end() {
            let (var_name, var_span) = self.expect_ident("'.出错' 后期望 '(' 或错误变量名称")?;
            catch_span = catch_span.merge(var_span);
            catch_var = Some(var_name);
        }
        self.consume_line_end();

        let catch_body = self.parse_stmt_block(&[".尝试结束", ".出错"]);

        if self.peek_dot_keyword("出错") {
            let dup_dot = self.advance().span;
            let dup_kw = self.advance().span;
            self.error(
                "'.尝试' 语句块只能包含一个 '.出错' 分支",
                Some(dup_dot.merge(dup_kw)),
                None,
            );
            self.skip_to_next_line();
            let _ = self.parse_stmt_block(&[".尝试结束"]);
        }

        if self.peek_dot_keyword("尝试结束") {
            self.advance();
            self.advance();
            self.consume_line_end();
        } else {
            self.error(
                "'.尝试' 语句块缺少闭合关键字 '.尝试结束'",
                Some(start_span),
                Some("请在出错分支末尾添加 '.尝试结束'"),
            );
        }

        Some(Stmt::TryCatch {
            try_body,
            catch_var,
            catch_span,
            catch_body,
            span: start_span,
        })
    }

    fn parse_return_error(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span; // `返回错误`
        let mut end_span = start_span;
        let has_paren = self.eat(&TokenKind::LParen);
        if has_paren {
            self.skip_newlines();
            if self.eat(&TokenKind::RParen) {
                self.error(
                    "'返回错误' 至少需要一个错误信息参数",
                    Some(start_span),
                    Some("格式: 返回错误 (错误信息 [, 错误码])"),
                );
                self.consume_line_end();
                return None;
            }
        } else if self.is_at_line_end() {
            self.error(
                "'返回错误' 至少需要一个错误信息参数",
                Some(start_span),
                Some("格式: 返回错误 (错误信息 [, 错误码])"),
            );
            self.consume_line_end();
            return None;
        }

        let message = self.parse_expr()?;
        end_span = end_span.merge(message.span());
        if has_paren {
            self.skip_newlines();
        }

        let code = if self.eat(&TokenKind::Comma) {
            if has_paren {
                self.skip_newlines();
            }
            let c = self.parse_expr()?;
            end_span = end_span.merge(c.span());
            if has_paren {
                self.skip_newlines();
            }
            Some(c)
        } else {
            None
        };

        if self.eat(&TokenKind::Comma) {
            let cur = self.peek().span;
            self.error("'返回错误' 最多接受 2 个参数（错误信息 [, 错误码]）", Some(cur), None);
            if has_paren {
                self.recover_in_parens();
            }
        }

        if has_paren {
            if matches!(self.peek_kind(), TokenKind::RParen) {
                end_span = end_span.merge(self.advance().span);
            } else {
                let cur = self.peek().span;
                self.error("'返回错误' 语句缺少右括号 ')'", Some(cur), None);
            }
        }
        self.consume_line_end();

        Some(Stmt::ReturnError {
            message,
            code,
            span: end_span,
        })
    }

    fn parse_if_true(&mut self) -> Option<Stmt> {
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        let start_span = self.advance().span;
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
        } else if self.is_at_line_end() {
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
}
