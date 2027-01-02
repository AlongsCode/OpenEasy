//! Kotlin state holder, module declarations, navigation stack, subroutine, and statement emission.

use std::collections::HashMap;
use std::fmt::Write as _;

use crate::ast::{
    attrs_enabled_for_target, CompoundOp, Expr, Stmt, Subroutine, TypeName,
};
use crate::span::Target;

use super::collect_static_locals;
use super::expr::{
    infer_literal_or_const_type, kotlin_array_default_value, kotlin_default_value,
    kotlin_string_literal,
};
use super::KotlinEmitter;

impl<'a> KotlinEmitter<'a> {
    pub(super) fn emit_state_holder_body(&mut self, uses_nav: bool) -> String {
        let mut out = String::new();
        let empty_locals = HashMap::new();
        let mut emitted_fields = false;

        // 1. Constants (`.常量`)
        for c in &self.program.constants {
            if !attrs_enabled_for_target(&c.attrs, Target::Android) {
                continue;
            }
            let c_ty = infer_literal_or_const_type(&c.value);
            self.track_type_import(&c_ty);
            let val_code = self.emit_expr_as(&c.value, Some(&c_ty), &empty_locals, false);
            let _ = writeln!(out, "    val {}: {} = {val_code}", c.name, c_ty.kotlin_type());
            emitted_fields = true;
        }

        // 2. Reactive `@状态` declarations
        for s in &self.program.states {
            if !attrs_enabled_for_target(&s.attrs, Target::Android) {
                continue;
            }
            self.emit_reactive_state_field(&mut out, &s.name, &s.ty, Some(&s.init), &empty_locals);
            emitted_fields = true;
        }

        // 3. `.全局变量` and `.程序集变量` (reactive if `.属性 状态` / `@状态`, else typed property)
        for v in self.program.globals.iter().chain(self.program.assembly_vars.iter()) {
            if !attrs_enabled_for_target(&v.attrs, Target::Android) {
                continue;
            }
            if v.is_reactive_state() && v.array_bounds.is_empty() {
                self.emit_reactive_state_field(
                    &mut out,
                    &v.name,
                    &v.ty,
                    v.init.as_ref(),
                    &empty_locals,
                );
            } else {
                self.track_type_import(&v.ty);
                let kt_ty = v.ty.kotlin_type_with_dims(v.array_bounds.len());
                let init_code = if let Some(ref expr) = v.init {
                    self.emit_expr_as(expr, Some(&v.ty), &empty_locals, false)
                } else if v.array_bounds.is_empty() {
                    kotlin_default_value(&v.ty)
                } else {
                    kotlin_array_default_value(&v.ty, &v.array_bounds)
                };
                let _ = writeln!(out, "    var {}: {kt_ty} = {init_code}", v.name);
            }
            emitted_fields = true;
        }

        // 4. Hoisted `静态` local variables from active subroutines
        for sub in &self.program.subroutines {
            if !attrs_enabled_for_target(&sub.attrs, Target::Android) {
                continue;
            }
            let mut static_vars = Vec::new();
            collect_static_locals(&sub.body, &mut static_vars);
            for (v_name, v_ty, bounds, init) in static_vars {
                self.track_type_import(v_ty);
                let backing = format!("_oe_static_{}_{}", sub.name, v_name);
                let kt_ty = v_ty.kotlin_type_with_dims(bounds.len());
                let init_code = if let Some(expr) = init {
                    self.emit_expr_as(expr, Some(v_ty), &empty_locals, false)
                } else if bounds.is_empty() {
                    kotlin_default_value(v_ty)
                } else {
                    kotlin_array_default_value(v_ty, bounds)
                };
                let _ = writeln!(out, "    private var {backing}: {kt_ty} = {init_code}");
                emitted_fields = true;
            }
        }

        if uses_nav {
            let entry_lit = kotlin_string_literal(self.program.entry_page_name());
            if emitted_fields {
                out.push('\n');
            }
            let _ = writeln!(out, "    val 页面栈 = mutableStateListOf({entry_lit})");
            let _ = writeln!(out);
            let _ = writeln!(out, "    fun 进入页面(页名: String) {{");
            let _ = writeln!(
                out,
                "        if (页名.isNotEmpty() && 页面栈.lastOrNull() != 页名) {{"
            );
            let _ = writeln!(out, "            页面栈.add(页名)");
            let _ = writeln!(out, "        }}");
            let _ = writeln!(out, "    }}");
            let _ = writeln!(out);
            let _ = writeln!(out, "    fun 返回上页(): Boolean {{");
            let _ = writeln!(out, "        if (页面栈.size > 1) {{");
            let _ = writeln!(out, "            页面栈.removeAt(页面栈.lastIndex)");
            let _ = writeln!(out, "            return true");
            let _ = writeln!(out, "        }}");
            let _ = writeln!(out, "        return false");
            let _ = writeln!(out, "    }}");
            let _ = writeln!(out);
            let _ = writeln!(out, "    fun 返回首页() {{");
            let _ = writeln!(out, "        while (页面栈.size > 1) {{");
            let _ = writeln!(out, "            页面栈.removeAt(页面栈.lastIndex)");
            let _ = writeln!(out, "        }}");
            let _ = writeln!(out, "    }}");
            let _ = writeln!(out);
            let _ = writeln!(
                out,
                "    fun 取当前页面(): String = 页面栈.lastOrNull() ?: {entry_lit}"
            );
            let _ = writeln!(out);
            let _ = writeln!(out, "    fun 取页面层数(): Int = 页面栈.size");
        }

        let active_subs: Vec<&Subroutine> = self
            .program
            .subroutines
            .iter()
            .filter(|s| attrs_enabled_for_target(&s.attrs, Target::Android))
            .collect();

        if (emitted_fields || uses_nav) && !active_subs.is_empty() {
            out.push('\n');
        }

        for (idx, sub) in active_subs.iter().enumerate() {
            if idx > 0 {
                out.push('\n');
            }
            self.emit_subroutine(&mut out, sub);
        }

        out
    }

    fn emit_reactive_state_field(
        &mut self,
        out: &mut String,
        name: &str,
        ty: &TypeName,
        init: Option<&Expr>,
        empty_locals: &HashMap<String, TypeName>,
    ) {
        self.track_type_import(ty);
        match ty {
            TypeName::StringList | TypeName::IntList => {
                self.imports.state_list = true;
                let (elem_ty, elem_kt) = if *ty == TypeName::StringList {
                    (TypeName::String, "String")
                } else {
                    (TypeName::Int, "Int")
                };
                match init {
                    None => {
                        let _ = writeln!(out, "    val {name} = mutableStateListOf<{elem_kt}>()");
                    }
                    Some(Expr::ListLit(items, _)) => {
                        let rendered: Vec<String> = items
                            .iter()
                            .map(|item| self.emit_expr_as(item, Some(&elem_ty), empty_locals, false))
                            .collect();
                        let _ = writeln!(
                            out,
                            "    val {name} = mutableStateListOf<{elem_kt}>({})",
                            rendered.join(", ")
                        );
                    }
                    Some(other) => {
                        let init_expr = self.emit_expr_as(other, Some(ty), empty_locals, false);
                        let _ = writeln!(
                            out,
                            "    val {name} = mutableStateListOf<{elem_kt}>().apply {{ addAll({init_expr}) }}"
                        );
                    }
                }
            }
            _ => {
                self.imports.state_delegates = true;
                let init_expr = match init {
                    Some(e) => self.emit_expr_as(e, Some(ty), empty_locals, false),
                    None => kotlin_default_value(ty),
                };
                let delegate = match ty {
                    TypeName::Int => {
                        self.imports.int_state = true;
                        format!("mutableIntStateOf({init_expr})")
                    }
                    TypeName::Long => {
                        self.imports.long_state = true;
                        format!("mutableLongStateOf({init_expr})")
                    }
                    TypeName::Float => {
                        self.imports.float_state = true;
                        format!("mutableFloatStateOf({init_expr})")
                    }
                    TypeName::Double => {
                        self.imports.double_state = true;
                        format!("mutableDoubleStateOf({init_expr})")
                    }
                    TypeName::String
                    | TypeName::Bool
                    | TypeName::ErrorInfo
                    | TypeName::Custom(_)
                    | TypeName::StringList
                    | TypeName::IntList => {
                        self.imports.generic_state = true;
                        format!("mutableStateOf({init_expr})")
                    }
                };
                let _ = writeln!(out, "    var {name} by {delegate}");
            }
        }
    }

    fn emit_subroutine(&mut self, out: &mut String, sub: &Subroutine) {
        let mut params = Vec::new();
        for p in &sub.params {
            self.track_type_import(&p.ty);
            let p_ty = if p.is_array {
                p.ty.kotlin_type_with_dims(1)
            } else {
                p.ty.kotlin_type().to_string()
            };
            params.push(format!("{}: {p_ty}", p.name));
        }
        let ret_suffix = match &sub.return_type {
            Some(ty) => {
                self.track_type_import(ty);
                format!(": {}", ty.kotlin_type())
            }
            None => String::new(),
        };
        let is_suspend = self.suspend_subs.get(&sub.name).copied().unwrap_or(false);
        let suspend_kw = if is_suspend { "suspend " } else { "" };
        let _ = writeln!(
            out,
            "    {suspend_kw}fun {}({}){} {{",
            sub.name,
            params.join(", "),
            ret_suffix
        );

        let mut locals: HashMap<String, TypeName> = HashMap::new();
        for p in &sub.params {
            locals.insert(p.name.clone(), p.ty.clone());
        }
        self.current_static_locals.clear();

        let is_async = self.async_subs.get(&sub.name).copied().unwrap_or(false);
        if is_async {
            let _ = writeln!(out, "        scope.launch {{");
            self.emit_stmts(
                out,
                &sub.name,
                &sub.body,
                &mut locals,
                sub.return_type.as_ref(),
                3,
            );
            let _ = writeln!(out, "        }}");
        } else {
            self.emit_stmts(
                out,
                &sub.name,
                &sub.body,
                &mut locals,
                sub.return_type.as_ref(),
                2,
            );
        }
        self.current_static_locals.clear();
        let _ = writeln!(out, "    }}");
    }

    fn emit_stmts(
        &mut self,
        out: &mut String,
        sub_name: &str,
        stmts: &[Stmt],
        locals: &mut HashMap<String, TypeName>,
        ret_ty: Option<&TypeName>,
        depth: usize,
    ) {
        let indent = "    ".repeat(depth);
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
                    self.track_type_import(ty);
                    locals.insert(name.clone(), ty.clone());
                    if *is_static {
                        self.current_static_locals
                            .insert(name.clone(), format!("_oe_static_{sub_name}_{name}"));
                        continue;
                    }
                    let kt_ty = ty.kotlin_type_with_dims(array_bounds.len());
                    let init_code = if let Some(expr) = init {
                        self.emit_expr_as(expr, Some(ty), locals, false)
                    } else if array_bounds.is_empty() {
                        kotlin_default_value(ty)
                    } else {
                        kotlin_array_default_value(ty, array_bounds)
                    };
                    let _ = writeln!(out, "{indent}var {name}: {kt_ty} = {init_code}");
                }
                Stmt::Assign {
                    target,
                    fields,
                    value,
                    ..
                } => {
                    let is_state_list = fields.is_empty()
                        && !locals.contains_key(target)
                        && matches!(
                            self.state_types.get(target),
                            Some(TypeName::StringList | TypeName::IntList)
                        );
                    if is_state_list {
                        let list_ty = self.state_types.get(target).cloned();
                        let elem_ty = match list_ty {
                            Some(TypeName::IntList) => TypeName::Int,
                            _ => TypeName::String,
                        };
                        let _ = writeln!(out, "{indent}{target}.clear()");
                        match value {
                            Expr::ListLit(items, _) if items.is_empty() => {}
                            Expr::ListLit(items, _) => {
                                let rendered: Vec<String> = items
                                    .iter()
                                    .map(|it| self.emit_expr_as(it, Some(&elem_ty), locals, false))
                                    .collect();
                                let _ = writeln!(
                                    out,
                                    "{indent}{target}.addAll(listOf({}))",
                                    rendered.join(", ")
                                );
                            }
                            other => {
                                let rhs =
                                    self.emit_expr_as(other, list_ty.as_ref(), locals, false);
                                let _ = writeln!(out, "{indent}{target}.addAll({rhs})");
                            }
                        }
                    } else {
                        let (lhs, expected_ty) = self.resolve_kotlin_lvalue(target, fields, locals);
                        let rhs = self.emit_expr_as(value, expected_ty.as_ref(), locals, false);
                        let _ = writeln!(out, "{indent}{lhs} = {rhs}");
                    }
                }
                Stmt::CompoundAssign {
                    target,
                    fields,
                    op,
                    value,
                    ..
                } => {
                    let (lhs, expected_ty) = self.resolve_kotlin_lvalue(target, fields, locals);
                    let rhs_expected = if *op == CompoundOp::AddAssign
                        && expected_ty == Some(TypeName::String)
                    {
                        Some(TypeName::String)
                    } else {
                        expected_ty
                    };
                    let rhs = self.emit_expr_as(value, rhs_expected.as_ref(), locals, false);
                    let _ = writeln!(out, "{indent}{lhs} {} {rhs}", op.symbol());
                }
                Stmt::IfTrue { cond, body, .. } => {
                    let cond_code = self.emit_expr_as(cond, Some(&TypeName::Bool), locals, false);
                    let _ = writeln!(out, "{indent}if ({cond_code}) {{");
                    self.emit_stmts(out, sub_name, body, locals, ret_ty, depth + 1);
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::IfElse {
                    cond,
                    then_body,
                    else_body,
                    ..
                } => {
                    let cond_code = self.emit_expr_as(cond, Some(&TypeName::Bool), locals, false);
                    let _ = writeln!(out, "{indent}if ({cond_code}) {{");
                    self.emit_stmts(out, sub_name, then_body, locals, ret_ty, depth + 1);
                    let mut cur_else = else_body.as_slice();
                    while cur_else.len() == 1 {
                        if let Stmt::IfElse {
                            cond: e_cond,
                            then_body: e_then,
                            else_body: e_else,
                            ..
                        } = &cur_else[0]
                        {
                            let e_cond_code =
                                self.emit_expr_as(e_cond, Some(&TypeName::Bool), locals, false);
                            let _ = writeln!(out, "{indent}}} else if ({e_cond_code}) {{");
                            self.emit_stmts(out, sub_name, e_then, locals, ret_ty, depth + 1);
                            cur_else = e_else.as_slice();
                        } else {
                            break;
                        }
                    }
                    if !cur_else.is_empty() {
                        let _ = writeln!(out, "{indent}}} else {{");
                        self.emit_stmts(out, sub_name, cur_else, locals, ret_ty, depth + 1);
                    }
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::CountLoop {
                    count, var, body, ..
                } => {
                    self.loop_counter += 1;
                    let loop_id = self.loop_counter;
                    let count_code = self.emit_expr_as(count, Some(&TypeName::Int), locals, false);

                    if let Some(var_name) = var {
                        let already_declared = locals.contains_key(var_name)
                            || self.state_types.contains_key(var_name);
                        if already_declared {
                            let iter_name = format!("_oe_idx_{loop_id}");
                            let (lhs_var, target_ty) =
                                self.resolve_kotlin_lvalue(var_name, &[], locals);
                            let assign_rhs = match target_ty {
                                Some(TypeName::Long) => format!("{iter_name}.toLong()"),
                                Some(TypeName::Float) => format!("{iter_name}.toFloat()"),
                                Some(TypeName::Double) => format!("{iter_name}.toDouble()"),
                                _ => iter_name.clone(),
                            };
                            let _ =
                                writeln!(out, "{indent}for ({iter_name} in 1..{count_code}) {{");
                            let _ = writeln!(out, "{indent}    {lhs_var} = {assign_rhs}");
                            self.emit_stmts(out, sub_name, body, locals, ret_ty, depth + 1);
                            let _ = writeln!(out, "{indent}}}");
                        } else {
                            locals.insert(var_name.clone(), TypeName::Int);
                            let _ =
                                writeln!(out, "{indent}for ({var_name} in 1..{count_code}) {{");
                            self.emit_stmts(out, sub_name, body, locals, ret_ty, depth + 1);
                            let _ = writeln!(out, "{indent}}}");
                            locals.remove(var_name);
                        }
                    } else {
                        let iter_name = format!("_oe_idx_{loop_id}");
                        let _ = writeln!(out, "{indent}for ({iter_name} in 1..{count_code}) {{");
                        self.emit_stmts(out, sub_name, body, locals, ret_ty, depth + 1);
                        let _ = writeln!(out, "{indent}}}");
                    }
                }
                Stmt::While { cond, body, .. } => {
                    let cond_code = self.emit_expr_as(cond, Some(&TypeName::Bool), locals, false);
                    let _ = writeln!(out, "{indent}while ({cond_code}) {{");
                    self.emit_stmts(out, sub_name, body, locals, ret_ty, depth + 1);
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::TryCatch {
                    try_body,
                    catch_var,
                    catch_body,
                    ..
                } => {
                    let _ = writeln!(out, "{indent}try {{");
                    self.emit_stmts(out, sub_name, try_body, locals, ret_ty, depth + 1);
                    let _ = writeln!(out, "{indent}}} catch (_oeRawErr: Throwable) {{");
                    let prev_ty = if let Some(ref var_name) = catch_var {
                        let _ = writeln!(
                            out,
                            "{indent}    val {var_name}: E错误信息 = E错误信息.从异常(_oeRawErr)"
                        );
                        locals.insert(var_name.clone(), TypeName::ErrorInfo)
                    } else {
                        None
                    };
                    self.emit_stmts(out, sub_name, catch_body, locals, ret_ty, depth + 1);
                    if let Some(ref var_name) = catch_var {
                        if let Some(prev) = prev_ty {
                            locals.insert(var_name.clone(), prev);
                        } else {
                            locals.remove(var_name);
                        }
                    }
                    let _ = writeln!(out, "{indent}}}");
                }
                Stmt::ReturnError { message, code, .. } => {
                    let msg_code =
                        self.emit_expr_as(message, Some(&TypeName::String), locals, false);
                    let err_code = code
                        .as_ref()
                        .map(|c| self.emit_expr_as(c, Some(&TypeName::Int), locals, false))
                        .unwrap_or_else(|| "-1".to_string());
                    let src_lit = kotlin_string_literal(sub_name);
                    let _ = writeln!(
                        out,
                        "{indent}throw E错误信息(代码 = {err_code}, 信息 = {msg_code}, 来源 = {src_lit})"
                    );
                }
                Stmt::Break(_) => {
                    let _ = writeln!(out, "{indent}break");
                }
                Stmt::Continue(_) => {
                    let _ = writeln!(out, "{indent}continue");
                }
                Stmt::Return { value, .. } => match value {
                    Some(expr) => {
                        let val_code = self.emit_expr_as(expr, ret_ty, locals, false);
                        let _ = writeln!(out, "{indent}return {val_code}");
                    }
                    None => {
                        let _ = writeln!(out, "{indent}return");
                    }
                },
                Stmt::ExprStmt { expr, .. } => {
                    let expr_code = self.emit_expr(expr, locals, false);
                    let _ = writeln!(out, "{indent}{expr_code}");
                }
            }
        }
    }

    fn resolve_kotlin_lvalue(
        &self,
        target: &str,
        fields: &[String],
        locals: &HashMap<String, TypeName>,
    ) -> (String, Option<TypeName>) {
        let base_ident = self
            .current_static_locals
            .get(target)
            .cloned()
            .unwrap_or_else(|| target.to_string());
        let mut cur_ty = locals
            .get(target)
            .or_else(|| self.state_types.get(target))
            .cloned();
        for f in fields {
            cur_ty = match cur_ty {
                Some(TypeName::Custom(ref dt_name)) => self
                    .data_type_members
                    .get(dt_name)
                    .and_then(|m| m.get(f))
                    .cloned(),
                _ => None,
            };
        }
        let lhs = if fields.is_empty() {
            base_ident
        } else {
            format!("{base_ident}.{}", fields.join("."))
        };
        (lhs, cur_ty)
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
            let is_delay = match callee.as_ref() {
                Expr::Ident(n, _) => n == "延时",
                Expr::FieldAccess { target, field, .. } => {
                    matches!(target.as_ref(), Expr::Ident(o, _) if o == "EAsync") && field == "延时"
                }
                _ => false,
            };
            is_delay || args.iter().any(expr_uses_delay)
        }
        Expr::Unary { expr, .. } | Expr::FieldAccess { target: expr, .. } => expr_uses_delay(expr),
        Expr::Binary { left, right, .. } => expr_uses_delay(left) || expr_uses_delay(right),
        Expr::ListLit(items, _) => items.iter().any(expr_uses_delay),
        _ => false,
    }
}
