//! Strict ArkTS expression emission, operator precedence, and string literal escaping.

use std::collections::HashSet;

use crate::ast::{is_nav_builtin, BinOp, Expr};
use crate::span::Target;

use super::bindings::is_runtime_module;
use super::ArkTsEmitter;

impl<'a> ArkTsEmitter<'a> {
    pub(super) fn emit_expr(&mut self, expr: &Expr, locals: &HashSet<String>) -> String {
        match expr {
            Expr::IntLit(v, _) => v.to_string(),
            Expr::FloatLit(_, lex, _) => lex.clone(),
            Expr::StringLit(s, _) => arkts_string_literal(s),
            Expr::BoolLit(b, _) => if *b { "true" } else { "false" }.to_string(),
            Expr::ListLit(items, _) => {
                let rendered: Vec<String> = items
                    .iter()
                    .map(|it| self.emit_expr(it, locals))
                    .collect();
                format!("[{}]", rendered.join(", "))
            }
            Expr::Ident(name, _) => {
                if let Some(static_backing) = self.current_static_locals.get(name) {
                    format!("this.{static_backing}")
                } else if !locals.contains(name) && self.state_names.contains(name) {
                    format!("this.{name}")
                } else {
                    name.clone()
                }
            }
            Expr::Unary { op, expr: inner, .. } => {
                let inner_code = self.emit_expr(inner, locals);
                let wrap = matches!(inner.as_ref(), Expr::Binary { .. })
                    || inner_code.starts_with("await ");
                if wrap {
                    format!("{}({inner_code})", op.symbol())
                } else {
                    format!("{}{inner_code}", op.symbol())
                }
            }
            Expr::Binary {
                op, left, right, ..
            } => {
                let l_raw = self.emit_expr(left, locals);
                let r_raw = self.emit_expr(right, locals);
                let l = if needs_parens(left, *op, false) || l_raw.starts_with("await ") {
                    format!("({l_raw})")
                } else {
                    l_raw
                };
                let r = if needs_parens(right, *op, true) || r_raw.starts_with("await ") {
                    format!("({r_raw})")
                } else {
                    r_raw
                };
                let op_str = match op {
                    BinOp::Eq => "===",
                    BinOp::NotEq => "!==",
                    other => other.symbol(),
                };
                format!("{l} {op_str} {r}")
            }
            Expr::FieldAccess { target, field, .. } => {
                if let Expr::Ident(owner, _) = target.as_ref() {
                    if !locals.contains(owner) && !self.state_names.contains(owner) {
                        let mapped = if owner == "MiniErtNative" {
                            "MiniErtNapi"
                        } else {
                            owner.as_str()
                        };
                        if is_runtime_module(mapped) {
                            self.rt_imports.insert(mapped.to_string());
                            return format!("{mapped}.{field}");
                        }
                    }
                }
                let recv = self.emit_expr(target, locals);
                if recv.starts_with("await ") {
                    format!("({recv}).{field}")
                } else {
                    format!("{recv}.{field}")
                }
            }
            Expr::Call { callee, args, .. } => self.emit_call(callee, args, locals),
        }
    }

    fn emit_call(&mut self, callee: &Expr, args: &[Expr], locals: &HashSet<String>) -> String {
        if let Expr::Ident(name, _) = callee {
            match name.as_str() {
                "到文本" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals);
                    return format!("String({a})");
                }
                "到整数" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals);
                    return format!("Math.trunc(Number({a}))");
                }
                "到小数" | "到双精度" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals);
                    return format!("Number({a})");
                }
                "取反" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals);
                    return format!("!({a})");
                }
                _ => {}
            }

            if is_nav_builtin(name) {
                if name == "进入页面" {
                    let arg = args
                        .first()
                        .map(|a| self.emit_expr(a, locals))
                        .unwrap_or_else(|| "''".to_string());
                    return format!("this.进入页面({arg})");
                }
                return format!("this.{name}()");
            }

            if self.sub_names.contains(name) {
                let emitted_args: Vec<String> =
                    args.iter().map(|a| self.emit_expr(a, locals)).collect();
                let call_str = format!("this.{name}({})", emitted_args.join(", "));
                if self.in_async_sub && self.async_subs.get(name).copied().unwrap_or(false) {
                    return format!("await {call_str}");
                }
                return call_str;
            }

            if let Some((owner, method)) = self.spec.resolve_unqualified(name, Target::Harmony) {
                let owner = owner.to_string();
                let method = method.to_string();
                self.rt_imports.insert(owner.clone());
                let emitted_args: Vec<String> =
                    args.iter().map(|a| self.emit_expr(a, locals)).collect();
                return format!("{owner}.{method}({})", emitted_args.join(", "));
            }
        }

        if let Some(emitted) = self.emit_external_harmony_call(callee, args, locals) {
            return emitted;
        }

        let callee_code = self.emit_expr(callee, locals);
        let emitted_args: Vec<String> = args.iter().map(|a| self.emit_expr(a, locals)).collect();
        format!("{callee_code}({})", emitted_args.join(", "))
    }
}

pub(super) fn arkts_string_literal(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 2);
    out.push('\'');
    for ch in s.chars() {
        match ch {
            '\\' => out.push_str("\\\\"),
            '\'' => out.push_str("\\'"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c => out.push(c),
        }
    }
    out.push('\'');
    out
}

fn op_precedence(op: BinOp) -> u8 {
    match op {
        BinOp::Or => 1,
        BinOp::And => 2,
        BinOp::Eq | BinOp::NotEq => 3,
        BinOp::Gt | BinOp::Ge | BinOp::Lt | BinOp::Le => 4,
        BinOp::Add | BinOp::Sub => 5,
        BinOp::Mul | BinOp::Div | BinOp::Mod => 6,
    }
}

fn needs_parens(child: &Expr, parent_op: BinOp, is_right: bool) -> bool {
    let Expr::Binary { op: child_op, .. } = child else {
        return false;
    };
    let p_prec = op_precedence(parent_op);
    let c_prec = op_precedence(*child_op);
    c_prec < p_prec
        || (is_right
            && c_prec == p_prec
            && matches!(parent_op, BinOp::Sub | BinOp::Div | BinOp::Mod))
}
