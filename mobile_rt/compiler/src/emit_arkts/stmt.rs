//! Strict ArkTS subroutine and imperative statement emission.

use std::collections::HashSet;
use std::fmt::Write as _;

use crate::ast::{Expr, Stmt, Subroutine};

use super::expr::arkts_string_literal;
use super::ArkTsEmitter;

impl<'a> ArkTsEmitter<'a> {
    pub(super) fn emit_subroutine(&mut self, out: &mut String, sub: &Subroutine) {
        let mut params = Vec::new();
        let mut locals = HashSet::new();
        for p in &sub.params {
            self.track_custom_type_import(&p.ty);
            let p_ty = if p.is_array {
                p.ty.arkts_type_with_dims(1)
            } else {
                p.ty.arkts_type().to_string()
            };
            params.push(format!("{}: {p_ty}", p.name));
            locals.insert(p.name.clone());
        }

        let is_async = self.async_subs.get(&sub.name).copied().unwrap_or(false);
        let base_ret = match &sub.return_type {
            Some(ty) => {
                self.track_custom_type_import(ty);
                ty.arkts_type().to_string()
            }
            None => "void".to_string(),
        };
        let ret_type = if is_async {
            format!("Promise<{base_ret}>")
        } else {
            base_ret
        };

        let async_kw = if is_async { "async " } else { "" };
        let _ = writeln!(
            out,
            "  private {async_kw}{}({}): {ret_type} {{",
            sub.name,
            params.join(", ")
        );
        self.current_static_locals.clear();
        self.in_async_sub = is_async;
        self.emit_stmts(out, &sub.name, &sub.body, &mut locals, is_async, 2);
        self.in_async_sub = false;
        self.current_static_locals.clear();
        let _ = writeln!(out, "  }}");
    }

    fn emit_stmts(
        &mut self,
        out: &mut String,
        sub_name: &str,
        stmts: &[Stmt],
        locals: &mut HashSet<String>,
        in_async: bool,
        depth: usize,
    ) {
        let indent = "  ".repeat(depth);
        for stmt in stmts {
            match stmt {
                Stmt::LocalVar {
                    name,
                    ty,
                    is_static,
                    array_bounds,
                    init,
                    ..
                } => {
                    self.track_custom_type_import(ty);
                    locals.insert(name.clone());
                    if *is_static {
                        self.current_static_locals
                            .insert(name.clone(), format!("_oe_static_{sub_name}_{name}"));
                        continue;
                    }
                    let ts_ty = ty.arkts_type_with_dims(array_bounds.len());
                    let init_code = if let Some(expr) = init {
                        self.emit_expr(expr, locals)
                    } else if array_bounds.is_empty() {
                        self.arkts_default_value(ty)
                    } else {
                        self.arkts_array_default_value(ty, array_bounds)
                    };
                    let _ = writeln!(out, "{indent}let {name}: {ts_ty} = {init_code};");
                }
                Stmt::Assign {
                    target,
                    fields,
                    value,
                    ..
                } => {
                    let rhs = self.emit_expr(value, locals);
                    let lhs = self.resolve_arkts_lvalue(target, fields, locals);
                    let _ = writeln!(out, "{indent}{lhs} = {rhs};");
                }
                Stmt::CompoundAssign {
                    target,
                    fields,
                    op,
                    value,
                    ..
                } => {
                    let rhs = self.emit_expr(value, locals);
                    let lhs = self.resolve_arkts_lvalue(target, fields, locals);
                    let _ = writeln!(out, "{indent}{lhs} {} {rhs};", op.symbol());
                }
                Stmt::IfTrue { cond, body, .. } => {
                    let cond_code = self.emit_expr(cond, locals);
                    let _ = writeln!(out, "{indent}if ({cond_code}) {{");
                    self.emit_stmts(out, sub_name, body, locals, in_async, depth + 1);
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::IfElse {
                    cond,
                    then_body,
                    else_body,
                    ..
                } => {
                    let cond_code = self.emit_expr(cond, locals);
                    let _ = writeln!(out, "{indent}if ({cond_code}) {{");
                    self.emit_stmts(out, sub_name, then_body, locals, in_async, depth + 1);
                    let mut cur_else = else_body.as_slice();
                    while cur_else.len() == 1 {
                        if let Stmt::IfElse {
                            cond: e_cond,
                            then_body: e_then,
                            else_body: e_else,
                            ..
                        } = &cur_else[0]
                        {
                            let e_cond_code = self.emit_expr(e_cond, locals);
                            let _ = writeln!(out, "{indent}}} else if ({e_cond_code}) {{");
                            self.emit_stmts(out, sub_name, e_then, locals, in_async, depth + 1);
                            cur_else = e_else.as_slice();
                        } else {
                            break;
                        }
                    }
                    if !cur_else.is_empty() {
                        let _ = writeln!(out, "{indent}}} else {{");
                        self.emit_stmts(out, sub_name, cur_else, locals, in_async, depth + 1);
                    }
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::CountLoop {
                    count, var, body, ..
                } => {
                    self.loop_counter += 1;
                    let loop_id = self.loop_counter;
                    let count_code = self.emit_expr(count, locals);

                    if let Some(var_name) = var {
                        let is_local = locals.contains(var_name);
                        let is_state = self.state_names.contains(var_name);
                        if is_local || is_state {
                            let iter = format!("_oe_idx_{loop_id}");
                            let target = self.resolve_arkts_lvalue(var_name, &[], locals);
                            let _ = writeln!(
                                out,
                                "{indent}for (let {iter}: number = 1; {iter} <= Math.trunc({count_code}); {iter}++) {{"
                            );
                            let _ = writeln!(out, "{indent}  {target} = {iter};");
                            self.emit_stmts(out, sub_name, body, locals, in_async, depth + 1);
                            let _ = writeln!(out, "{indent}}}");
                        } else {
                            locals.insert(var_name.clone());
                            let _ = writeln!(
                                out,
                                "{indent}for (let {var_name}: number = 1; {var_name} <= Math.trunc({count_code}); {var_name}++) {{"
                            );
                            self.emit_stmts(out, sub_name, body, locals, in_async, depth + 1);
                            let _ = writeln!(out, "{indent}}}");
                            locals.remove(var_name);
                        }
                    } else {
                        let iter = format!("_oe_idx_{loop_id}");
                        let _ = writeln!(
                            out,
                            "{indent}for (let {iter}: number = 1; {iter} <= Math.trunc({count_code}); {iter}++) {{"
                        );
                        self.emit_stmts(out, sub_name, body, locals, in_async, depth + 1);
                        let _ = writeln!(out, "{indent}}}");
                    }
                }
                Stmt::While { cond, body, .. } => {
                    let cond_code = self.emit_expr(cond, locals);
                    let _ = writeln!(out, "{indent}while ({cond_code}) {{");
                    self.emit_stmts(out, sub_name, body, locals, in_async, depth + 1);
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::TryCatch {
                    try_body,
                    catch_var,
                    catch_body,
                    ..
                } => {
                    let _ = writeln!(out, "{indent}try {{");
                    self.emit_stmts(out, sub_name, try_body, locals, in_async, depth + 1);
                    let _ = writeln!(out, "{indent}}} catch (_oeRawErr) {{");
                    let had_prev = if let Some(ref var_name) = catch_var {
                        let _ = writeln!(
                            out,
                            "{indent}  const {var_name}: E错误信息 = E错误信息.从异常(_oeRawErr as Error);"
                        );
                        !locals.insert(var_name.clone())
                    } else {
                        false
                    };
                    self.emit_stmts(out, sub_name, catch_body, locals, in_async, depth + 1);
                    if let Some(ref var_name) = catch_var {
                        if !had_prev {
                            locals.remove(var_name);
                        }
                    }
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::ReturnError { message, code, .. } => {
                    let raw_msg = self.emit_expr(message, locals);
                    let msg_code = if matches!(message, Expr::StringLit(..)) {
                        raw_msg
                    } else {
                        format!("String({raw_msg})")
                    };
                    let err_code = code
                        .as_ref()
                        .map(|c| self.emit_expr(c, locals))
                        .unwrap_or_else(|| "-1".to_string());
                    let src_lit = arkts_string_literal(sub_name);
                    let _ = writeln!(
                        out,
                        "{indent}throw new E错误信息({err_code}, {msg_code}, {src_lit});"
                    );
                }
                Stmt::Break(_) => {
                    let _ = writeln!(out, "{indent}break;");
                }
                Stmt::Continue(_) => {
                    let _ = writeln!(out, "{indent}continue;");
                }
                Stmt::Return { value, .. } => match value {
                    Some(expr) => {
                        let val_code = self.emit_expr(expr, locals);
                        let _ = writeln!(out, "{indent}return {val_code};");
                    }
                    None => {
                        let _ = writeln!(out, "{indent}return;");
                    }
                },
                Stmt::ExprStmt { expr, .. } => {
                    let expr_code = self.emit_expr(expr, locals);
                    if in_async && is_delay_call(expr) {
                        let _ = writeln!(out, "{indent}await {expr_code};");
                    } else {
                        let _ = writeln!(out, "{indent}{expr_code};");
                    }
                }
            }
        }
    }

    fn resolve_arkts_lvalue(
        &self,
        target: &str,
        fields: &[String],
        locals: &HashSet<String>,
    ) -> String {
        let base = if let Some(backing) = self.current_static_locals.get(target) {
            format!("this.{backing}")
        } else if !locals.contains(target) && self.state_names.contains(target) {
            format!("this.{target}")
        } else {
            target.to_string()
        };
        if fields.is_empty() {
            base
        } else {
            format!("{base}.{}", fields.join("."))
        }
    }
}

pub(super) fn stmts_use_delay(stmts: &[Stmt]) -> bool {
    for stmt in stmts {
        match stmt {
            Stmt::LocalVar { init, .. } => {
                if let Some(e) = init {
                    if expr_uses_delay(e) {
                        return true;
                    }
                }
            }
            Stmt::Assign { value, .. }
            | Stmt::CompoundAssign { value, .. }
            | Stmt::ExprStmt { expr: value, .. } => {
                if expr_uses_delay(value) {
                    return true;
                }
            }
            Stmt::IfTrue { cond, body, .. } | Stmt::While { cond, body, .. } => {
                if expr_uses_delay(cond) || stmts_use_delay(body) {
                    return true;
                }
            }
            Stmt::IfElse {
                cond,
                then_body,
                else_body,
                ..
            } => {
                if expr_uses_delay(cond)
                    || stmts_use_delay(then_body)
                    || stmts_use_delay(else_body)
                {
                    return true;
                }
            }
            Stmt::CountLoop { count, body, .. } => {
                if expr_uses_delay(count) || stmts_use_delay(body) {
                    return true;
                }
            }
            Stmt::TryCatch {
                try_body,
                catch_body,
                ..
            } => {
                if stmts_use_delay(try_body) || stmts_use_delay(catch_body) {
                    return true;
                }
            }
            Stmt::ReturnError { message, code, .. } => {
                if expr_uses_delay(message) || code.as_ref().is_some_and(expr_uses_delay) {
                    return true;
                }
            }
            Stmt::Break(_) | Stmt::Continue(_) => {}
            Stmt::Return { value, .. } => {
                if let Some(e) = value {
                    if expr_uses_delay(e) {
                        return true;
                    }
                }
            }
        }
    }
    false
}

fn expr_uses_delay(expr: &Expr) -> bool {
    match expr {
        Expr::Call { callee, args, .. } => {
            is_delay_callee(callee) || args.iter().any(expr_uses_delay)
        }
        Expr::Unary { expr, .. } | Expr::FieldAccess { target: expr, .. } => expr_uses_delay(expr),
        Expr::Binary { left, right, .. } => expr_uses_delay(left) || expr_uses_delay(right),
        Expr::ListLit(items, _) => items.iter().any(expr_uses_delay),
        _ => false,
    }
}

fn is_delay_call(expr: &Expr) -> bool {
    matches!(expr, Expr::Call { callee, .. } if is_delay_callee(callee))
}

fn is_delay_callee(callee: &Expr) -> bool {
    match callee {
        Expr::Ident(n, _) => n == "延时",
        Expr::FieldAccess { target, field, .. } => {
            matches!(target.as_ref(), Expr::Ident(o, _) if o == "EAsync") && field == "延时"
        }
        _ => false,
    }
}
