//! Kotlin + Jetpack Compose code generator (`GeneratedMobileApp.kt`).
//!
//! Targets `com.openeasy.mobile.core.*` and `com.openeasy.mobile.ui.*` with zero hardcoded colors,
//! zero unused imports, and safe Kotlin numeric coercions.

use std::collections::{BTreeSet, HashMap};
use std::fmt::Write as _;

use crate::ast::{
    is_nav_builtin, is_overlay_widget, BinOp, Expr, PageDecl, Program, Stmt, Subroutine, TypeName,
    UiNode, UnaryOp,
};
use crate::checker::CoreSpec;
use crate::ebind::{ExternalBindings, ResolvedBoundCall};
use crate::span::Target;

const DOCK_ICONS: [&str; 5] = [
    "Dashboard",
    "AccessibilityNew",
    "Memory",
    "Settings",
    "Favorite",
];

/// Emit a complete, warning-free Kotlin + Jetpack Compose source file (`GeneratedMobileApp.kt`).
pub fn emit_kotlin(program: &Program, spec: &CoreSpec, source_label: &str) -> String {
    let empty_bindings = ExternalBindings::new();
    emit_kotlin_with_bindings(program, spec, &empty_bindings, source_label)
}

/// Emit Kotlin + Jetpack Compose code with external AAR thin-binding resolution.
pub fn emit_kotlin_with_bindings(
    program: &Program,
    spec: &CoreSpec,
    bindings: &ExternalBindings,
    source_label: &str,
) -> String {
    let mut emitter = KotlinEmitter::new(program, spec, bindings);
    emitter.emit_file(source_label)
}

#[derive(Default)]
struct ImportFlags {
    context: bool,
    back_handler: bool,
    scope: bool,
    arrangement: bool,
    column: bool,
    fill_max_width: bool,
    padding: bool,
    status_bars_padding: bool,
    scroll: bool,
    scaffold: bool,
    text: bool,
    launched_effect: bool,
    state_delegates: bool,
    int_state: bool,
    long_state: bool,
    float_state: bool,
    double_state: bool,
    state_list: bool,
    generic_state: bool,
    remember: bool,
    alignment: bool,
    font_weight: bool,
    dp: bool,
    sp: bool,
    stdlib: bool,
    binding_packages: BTreeSet<String>,
    dock_icons: BTreeSet<&'static str>,
}

struct KotlinEmitter<'a> {
    program: &'a Program,
    spec: &'a CoreSpec,
    bindings: &'a ExternalBindings,
    imports: ImportFlags,
    state_types: HashMap<String, TypeName>,
    sub_return_types: HashMap<String, Option<TypeName>>,
    sub_param_types: HashMap<String, Vec<TypeName>>,
    async_subs: HashMap<String, bool>,
    ui_locals: HashMap<String, TypeName>,
    loop_counter: usize,
}

impl<'a> KotlinEmitter<'a> {
    fn new(program: &'a Program, spec: &'a CoreSpec, bindings: &'a ExternalBindings) -> Self {
        let mut state_types = HashMap::new();
        for s in &program.states {
            state_types.insert(s.name.clone(), s.ty.clone());
        }
        let mut sub_return_types = HashMap::new();
        let mut sub_param_types = HashMap::new();
        let mut async_subs = HashMap::new();
        for sub in &program.subroutines {
            sub_return_types.insert(sub.name.clone(), sub.return_type.clone());
            sub_param_types.insert(
                sub.name.clone(),
                sub.params.iter().map(|p| p.ty.clone()).collect(),
            );
            let is_async = sub.return_type.is_none() && stmts_use_delay(&sub.body);
            async_subs.insert(sub.name.clone(), is_async);
        }

        Self {
            program,
            spec,
            bindings,
            imports: ImportFlags::default(),
            state_types,
            sub_return_types,
            sub_param_types,
            async_subs,
            ui_locals: HashMap::new(),
            loop_counter: 0,
        }
    }

    fn emit_file(&mut self, source_label: &str) -> String {
        let uses_nav = self.program.needs_navigation_stack();
        let has_holder = !self.program.states.is_empty()
            || !self.program.subroutines.is_empty()
            || uses_nav;
        if has_holder {
            self.imports.remember = true;
        }
        if uses_nav {
            self.imports.back_handler = true;
            self.imports.state_list = true;
        }
        if self.program.has_init_subroutine() {
            self.imports.launched_effect = true;
        }
        if self.async_subs.values().any(|&v| v) {
            self.imports.scope = true;
        }

        // Pre-emit state holder & composable body so `self.imports` reflects exact usage.
        let holder_body = if has_holder {
            self.emit_state_holder_body(uses_nav)
        } else {
            String::new()
        };

        let composable_body = self.emit_root_composable(has_holder, uses_nav);

        let holder_full = if has_holder {
            let mut h = String::new();
            let mut ctor_params = Vec::new();
            if self.imports.context {
                ctor_params.push("private val context: Context");
            }
            if self.imports.scope {
                ctor_params.push("private val scope: CoroutineScope");
            }
            if ctor_params.is_empty() {
                let _ = writeln!(h, "private class GeneratedMobileAppState {{");
            } else {
                let _ = writeln!(
                    h,
                    "private class GeneratedMobileAppState(\n    {},\n) {{",
                    ctor_params.join(",\n    ")
                );
            }
            h.push_str(&holder_body);
            h.push_str("}\n\n");
            h
        } else {
            String::new()
        };

        let mut out = String::new();
        let _ = writeln!(
            out,
            "// Auto-generated by openeasy-mobilec from {source_label}"
        );
        let _ = writeln!(
            out,
            "// App: {} | Target: Android Jetpack Compose",
            self.program.app_name
        );
        let _ = writeln!(
            out,
            "@file:Suppress(\"NonAsciiCharacters\", \"LocalVariableName\", \"FunctionName\", \"PropertyName\", \"UNUSED_PARAMETER\")"
        );
        let _ = writeln!(out);
        let _ = writeln!(out, "package {}", self.program.package_name);
        let _ = writeln!(out);

        self.write_imports(&mut out);
        out.push('\n');
        out.push_str(&holder_full);
        out.push_str(&composable_body);
        out
    }

    fn write_imports(&self, out: &mut String) {
        let mut lines: Vec<String> = Vec::new();
        if self.imports.context {
            lines.push("import android.content.Context".to_string());
        }
        if self.imports.back_handler {
            lines.push("import androidx.activity.compose.BackHandler".to_string());
        }
        lines.push("import androidx.compose.foundation.background".to_string());
        if self.imports.arrangement {
            lines.push("import androidx.compose.foundation.layout.Arrangement".to_string());
        }
        lines.push("import androidx.compose.foundation.layout.Box".to_string());
        if self.imports.column {
            lines.push("import androidx.compose.foundation.layout.Column".to_string());
        }
        lines.push("import androidx.compose.foundation.layout.fillMaxSize".to_string());
        if self.imports.fill_max_width {
            lines.push("import androidx.compose.foundation.layout.fillMaxWidth".to_string());
        }
        if self.imports.padding {
            lines.push("import androidx.compose.foundation.layout.padding".to_string());
        }
        if self.imports.status_bars_padding {
            lines.push("import androidx.compose.foundation.layout.statusBarsPadding".to_string());
        }
        if self.imports.scroll {
            lines.push("import androidx.compose.foundation.rememberScrollState".to_string());
            lines.push("import androidx.compose.foundation.verticalScroll".to_string());
        }
        if !self.imports.dock_icons.is_empty() {
            lines.push("import androidx.compose.material.icons.Icons".to_string());
            for icon in &self.imports.dock_icons {
                lines.push(format!(
                    "import androidx.compose.material.icons.rounded.{icon}"
                ));
            }
        }
        if self.imports.scaffold {
            lines.push("import androidx.compose.material3.Scaffold".to_string());
        }
        if self.imports.text {
            lines.push("import androidx.compose.material3.Text".to_string());
        }
        lines.push("import androidx.compose.runtime.Composable".to_string());
        if self.imports.launched_effect {
            lines.push("import androidx.compose.runtime.LaunchedEffect".to_string());
        }
        if self.imports.state_delegates {
            lines.push("import androidx.compose.runtime.getValue".to_string());
        }
        if self.imports.double_state {
            lines.push("import androidx.compose.runtime.mutableDoubleStateOf".to_string());
        }
        if self.imports.float_state {
            lines.push("import androidx.compose.runtime.mutableFloatStateOf".to_string());
        }
        if self.imports.int_state {
            lines.push("import androidx.compose.runtime.mutableIntStateOf".to_string());
        }
        if self.imports.long_state {
            lines.push("import androidx.compose.runtime.mutableLongStateOf".to_string());
        }
        if self.imports.state_list {
            lines.push("import androidx.compose.runtime.mutableStateListOf".to_string());
        }
        if self.imports.generic_state {
            lines.push("import androidx.compose.runtime.mutableStateOf".to_string());
        }
        if self.imports.remember {
            lines.push("import androidx.compose.runtime.remember".to_string());
        }
        if self.imports.scope {
            lines.push("import androidx.compose.runtime.rememberCoroutineScope".to_string());
        }
        if self.imports.state_delegates {
            lines.push("import androidx.compose.runtime.setValue".to_string());
        }
        if self.imports.alignment {
            lines.push("import androidx.compose.ui.Alignment".to_string());
        }
        lines.push("import androidx.compose.ui.Modifier".to_string());
        if self.imports.context {
            lines.push("import androidx.compose.ui.platform.LocalContext".to_string());
        }
        if self.imports.font_weight {
            lines.push("import androidx.compose.ui.text.font.FontWeight".to_string());
        }
        if self.imports.dp {
            lines.push("import androidx.compose.ui.unit.dp".to_string());
        }
        if self.imports.sp {
            lines.push("import androidx.compose.ui.unit.sp".to_string());
        }
        lines.push("import com.openeasy.mobile.core.*".to_string());
        if self.imports.stdlib {
            lines.push("import com.openeasy.mobile.stdlib.*".to_string());
        }
        lines.push("import com.openeasy.mobile.ui.*".to_string());
        for pkg in &self.imports.binding_packages {
            lines.push(format!("import {pkg}.*"));
        }
        if self.imports.scope {
            lines.push("import kotlinx.coroutines.CoroutineScope".to_string());
            lines.push("import kotlinx.coroutines.launch".to_string());
        }

        for line in lines {
            let _ = writeln!(out, "{line}");
        }
    }

    fn emit_state_holder_body(&mut self, uses_nav: bool) -> String {
        let mut out = String::new();
        let empty_locals = HashMap::new();

        for s in &self.program.states {
            self.track_type_import(&s.ty);
            match s.ty {
                TypeName::StringList | TypeName::IntList => {
                    self.imports.state_list = true;
                    let (elem_ty, elem_kt) = if s.ty == TypeName::StringList {
                        (TypeName::String, "String")
                    } else {
                        (TypeName::Int, "Int")
                    };
                    match &s.init {
                        Expr::ListLit(items, _) => {
                            let rendered: Vec<String> = items
                                .iter()
                                .map(|item| {
                                    self.emit_expr_as(item, Some(&elem_ty), &empty_locals, false)
                                })
                                .collect();
                            let _ = writeln!(
                                out,
                                "    val {} = mutableStateListOf<{elem_kt}>({})",
                                s.name,
                                rendered.join(", ")
                            );
                        }
                        other => {
                            let init_expr =
                                self.emit_expr_as(other, Some(&s.ty), &empty_locals, false);
                            let _ = writeln!(
                                out,
                                "    val {} = mutableStateListOf<{elem_kt}>().apply {{ addAll({init_expr}) }}",
                                s.name
                            );
                        }
                    }
                }
                _ => {
                    self.imports.state_delegates = true;
                    let init_expr = self.emit_expr_as(&s.init, Some(&s.ty), &empty_locals, false);
                    let delegate = match s.ty {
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
                        | TypeName::Custom(_)
                        | TypeName::StringList
                        | TypeName::IntList => {
                            self.imports.generic_state = true;
                            format!("mutableStateOf({init_expr})")
                        }
                    };
                    let _ = writeln!(out, "    var {} by {delegate}", s.name);
                }
            }
        }

        if uses_nav {
            let entry_lit = kotlin_string_literal(self.program.entry_page_name());
            if !self.program.states.is_empty() {
                out.push('\n');
            }
            let _ = writeln!(out, "    val 页面栈 = mutableStateListOf({entry_lit})");
            let _ = writeln!(out);
            let _ = writeln!(out, "    fun 进入页面(页名: String) {{");
            let _ = writeln!(out, "        if (页名.isNotEmpty() && 页面栈.lastOrNull() != 页名) {{");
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
            let _ = writeln!(out, "    fun 取当前页面(): String = 页面栈.lastOrNull() ?: {entry_lit}");
            let _ = writeln!(out);
            let _ = writeln!(out, "    fun 取页面层数(): Int = 页面栈.size");
        }

        if (!self.program.states.is_empty() || uses_nav) && !self.program.subroutines.is_empty() {
            out.push('\n');
        }

        for (idx, sub) in self.program.subroutines.iter().enumerate() {
            if idx > 0 {
                out.push('\n');
            }
            self.emit_subroutine(&mut out, sub);
        }

        out
    }

    fn emit_subroutine(&mut self, out: &mut String, sub: &Subroutine) {
        let mut params = Vec::new();
        for p in &sub.params {
            self.track_type_import(&p.ty);
            params.push(format!("{}: {}", p.name, p.ty.kotlin_type()));
        }
        let ret_suffix = match &sub.return_type {
            Some(ty) => {
                self.track_type_import(ty);
                format!(": {}", ty.kotlin_type())
            }
            None => String::new(),
        };
        let _ = writeln!(
            out,
            "    fun {}({}){} {{",
            sub.name,
            params.join(", "),
            ret_suffix
        );

        let mut locals: HashMap<String, TypeName> = HashMap::new();
        for p in &sub.params {
            locals.insert(p.name.clone(), p.ty.clone());
        }

        let is_async = self.async_subs.get(&sub.name).copied().unwrap_or(false);
        if is_async {
            let _ = writeln!(out, "        scope.launch {{");
            self.emit_stmts(out, &sub.body, &mut locals, sub.return_type.as_ref(), 3);
            let _ = writeln!(out, "        }}");
        } else {
            self.emit_stmts(out, &sub.body, &mut locals, sub.return_type.as_ref(), 2);
        }
        let _ = writeln!(out, "    }}");
    }

    fn emit_stmts(
        &mut self,
        out: &mut String,
        stmts: &[Stmt],
        locals: &mut HashMap<String, TypeName>,
        ret_ty: Option<&TypeName>,
        depth: usize,
    ) {
        let indent = "    ".repeat(depth);
        for stmt in stmts {
            match stmt {
                Stmt::LocalVar { name, ty, init, .. } => {
                    self.track_type_import(ty);
                    let init_code = match init {
                        Some(expr) => self.emit_expr_as(expr, Some(ty), locals, false),
                        None => kotlin_default_value(ty),
                    };
                    locals.insert(name.clone(), ty.clone());
                    let _ = writeln!(
                        out,
                        "{indent}var {name}: {} = {init_code}",
                        ty.kotlin_type()
                    );
                }
                Stmt::Assign { target, value, .. } => {
                    let is_state_list = !locals.contains_key(target)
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
                                let rhs = self.emit_expr_as(other, list_ty.as_ref(), locals, false);
                                let _ = writeln!(out, "{indent}{target}.addAll({rhs})");
                            }
                        }
                    } else {
                        let expected_ty = locals
                            .get(target)
                            .or_else(|| self.state_types.get(target))
                            .cloned();
                        let rhs = self.emit_expr_as(value, expected_ty.as_ref(), locals, false);
                        let _ = writeln!(out, "{indent}{target} = {rhs}");
                    }
                }
                Stmt::IfTrue { cond, body, .. } => {
                    let cond_code = self.emit_expr_as(cond, Some(&TypeName::Bool), locals, false);
                    let _ = writeln!(out, "{indent}if ({cond_code}) {{");
                    self.emit_stmts(out, body, locals, ret_ty, depth + 1);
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
                    self.emit_stmts(out, then_body, locals, ret_ty, depth + 1);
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
                            self.emit_stmts(out, e_then, locals, ret_ty, depth + 1);
                            cur_else = e_else.as_slice();
                        } else {
                            break;
                        }
                    }
                    if !cur_else.is_empty() {
                        let _ = writeln!(out, "{indent}}} else {{");
                        self.emit_stmts(out, cur_else, locals, ret_ty, depth + 1);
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
                            let target_ty = locals
                                .get(var_name)
                                .or_else(|| self.state_types.get(var_name))
                                .cloned();
                            let assign_rhs = match target_ty {
                                Some(TypeName::Long) => format!("{iter_name}.toLong()"),
                                Some(TypeName::Float) => format!("{iter_name}.toFloat()"),
                                Some(TypeName::Double) => format!("{iter_name}.toDouble()"),
                                _ => iter_name.clone(),
                            };
                            let _ = writeln!(out, "{indent}for ({iter_name} in 1..{count_code}) {{");
                            let _ = writeln!(out, "{indent}    {var_name} = {assign_rhs}");
                            self.emit_stmts(out, body, locals, ret_ty, depth + 1);
                            let _ = writeln!(out, "{indent}}}");
                        } else {
                            locals.insert(var_name.clone(), TypeName::Int);
                            let _ = writeln!(out, "{indent}for ({var_name} in 1..{count_code}) {{");
                            self.emit_stmts(out, body, locals, ret_ty, depth + 1);
                            let _ = writeln!(out, "{indent}}}");
                            locals.remove(var_name);
                        }
                    } else {
                        let iter_name = format!("_oe_idx_{loop_id}");
                        let _ = writeln!(out, "{indent}for ({iter_name} in 1..{count_code}) {{");
                        self.emit_stmts(out, body, locals, ret_ty, depth + 1);
                        let _ = writeln!(out, "{indent}}}");
                    }
                }
                Stmt::While { cond, body, .. } => {
                    let cond_code = self.emit_expr_as(cond, Some(&TypeName::Bool), locals, false);
                    let _ = writeln!(out, "{indent}while ({cond_code}) {{");
                    self.emit_stmts(out, body, locals, ret_ty, depth + 1);
                    let _ = writeln!(out, "{indent}}}");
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

    fn emit_root_composable(&mut self, has_holder: bool, uses_nav: bool) -> String {
        let mut out = String::new();
        let _ = writeln!(out, "@Composable");
        let _ = writeln!(out, "fun GeneratedMobileApp() {{");

        let mut page_body = String::new();
        if self.program.pages.len() > 1 {
            let _ = writeln!(page_body, "        when (state.取当前页面()) {{");
            for page in &self.program.pages {
                let page_lit = kotlin_string_literal(&page.name);
                let _ = writeln!(page_body, "            {page_lit} -> {{");
                self.emit_page(&mut page_body, page, 4);
                let _ = writeln!(page_body, "            }}");
            }
            let _ = writeln!(page_body, "        }}");
        } else if let Some(page) = self.program.pages.first() {
            self.emit_page(&mut page_body, page, 2);
        } else {
            self.imports.status_bars_padding = true;
            let _ = writeln!(
                page_body,
                "        Box(\n            modifier = Modifier\n                .fillMaxSize()\n                .background(eCanvasBrush(E当前主题))\n                .statusBarsPadding()\n        )"
            );
        }

        if has_holder {
            let mut args = Vec::new();
            let mut keys = Vec::new();
            if self.imports.context {
                let _ = writeln!(out, "    val context = LocalContext.current");
                args.push("context");
                keys.push("context");
            }
            if self.imports.scope {
                let _ = writeln!(out, "    val scope = rememberCoroutineScope()");
                args.push("scope");
                keys.push("scope");
            }
            if keys.is_empty() {
                let _ = writeln!(out, "    val state = remember {{ GeneratedMobileAppState() }}");
            } else {
                let _ = writeln!(
                    out,
                    "    val state = remember({}) {{ GeneratedMobileAppState({}) }}",
                    keys.join(", "),
                    args.join(", ")
                );
            }
        } else if self.imports.context {
            let _ = writeln!(out, "    val context = LocalContext.current");
        }

        if uses_nav {
            let _ = writeln!(out);
            let _ = writeln!(out, "    BackHandler(enabled = state.页面栈.size > 1) {{");
            let _ = writeln!(out, "        state.返回上页()");
            let _ = writeln!(out, "    }}");
        }

        if self.program.has_init_subroutine() {
            let _ = writeln!(out);
            let _ = writeln!(out, "    LaunchedEffect(Unit) {{");
            let _ = writeln!(out, "        state.初始化()");
            let _ = writeln!(out, "    }}");
        }

        let dark_expr = if self.program.has_dark_mode_state() {
            "state.深色模式"
        } else {
            "false"
        };

        let _ = writeln!(out);
        let _ = writeln!(out, "    E易镜主题(深色模式 = {dark_expr}) {{");
        out.push_str(&page_body);
        let _ = writeln!(out, "    }}");
        let _ = writeln!(out, "}}");

        // Emit page-named Composable alias if page name differs from `GeneratedMobileApp`.
        if let Some(page) = self.program.pages.first() {
            if page.name != "GeneratedMobileApp" {
                let _ = writeln!(out);
                let _ = writeln!(out, "@Composable");
                let _ = writeln!(out, "fun {}() {{", page.name);
                let _ = writeln!(out, "    GeneratedMobileApp()");
                let _ = writeln!(out, "}}");
            }
        }

        out
    }

    fn emit_page(&mut self, out: &mut String, page: &PageDecl, outer_depth: usize) {
        let mut dock_node: Option<&UiNode> = None;
        let mut overlay_nodes: Vec<&UiNode> = Vec::new();
        let mut content_nodes: Vec<&UiNode> = Vec::new();
        for child in &page.children {
            if child.widget == "底部悬浮玻璃导航栏" && dock_node.is_none() {
                dock_node = Some(child);
            } else if is_overlay_widget(&child.widget) {
                overlay_nodes.push(child);
            } else {
                content_nodes.push(child);
            }
        }

        let has_overlays = !overlay_nodes.is_empty();
        let outer_indent = "    ".repeat(outer_depth);
        let base_depth = if has_overlays {
            outer_depth + 1
        } else {
            outer_depth
        };
        let base_indent = "    ".repeat(base_depth);

        if has_overlays {
            let _ = writeln!(out, "{outer_indent}Box(modifier = Modifier.fillMaxSize()) {{");
        }

        if let Some(dock) = dock_node {
            self.imports.scaffold = true;
            self.imports.padding = true;
            let _ = writeln!(out, "{base_indent}Scaffold(");
            let _ = writeln!(out, "{base_indent}    containerColor = E当前主题.BgCanvas,");
            let _ = writeln!(out, "{base_indent}    bottomBar = {{");
            self.emit_ui_node(out, dock, base_depth + 2, false);
            let _ = writeln!(out, "{base_indent}    }}");
            let _ = writeln!(out, "{base_indent}) {{ innerPadding ->");
            let _ = writeln!(out, "{base_indent}    Box(");
            let _ = writeln!(out, "{base_indent}        modifier = Modifier");
            let _ = writeln!(out, "{base_indent}            .fillMaxSize()");
            let _ = writeln!(out, "{base_indent}            .background(eCanvasBrush(E当前主题))");
            let _ = writeln!(out, "{base_indent}            .padding(innerPadding)");
            let _ = writeln!(out, "{base_indent}    ) {{");
            self.emit_page_content_nodes(out, &content_nodes, base_depth + 2);
            let _ = writeln!(out, "{base_indent}    }}");
            let _ = writeln!(out, "{base_indent}}}");
        } else {
            self.imports.status_bars_padding = true;
            let _ = writeln!(out, "{base_indent}Box(");
            let _ = writeln!(out, "{base_indent}    modifier = Modifier");
            let _ = writeln!(out, "{base_indent}        .fillMaxSize()");
            let _ = writeln!(out, "{base_indent}        .background(eCanvasBrush(E当前主题))");
            let _ = writeln!(out, "{base_indent}        .statusBarsPadding()");
            let _ = writeln!(out, "{base_indent}) {{");
            self.emit_page_content_nodes(out, &content_nodes, base_depth + 1);
            let _ = writeln!(out, "{base_indent}}}");
        }

        if has_overlays {
            for overlay in &overlay_nodes {
                self.emit_ui_node(out, overlay, base_depth, false);
            }
            let _ = writeln!(out, "{outer_indent}}}");
        }
    }

    fn emit_page_content_nodes(&mut self, out: &mut String, nodes: &[&UiNode], depth: usize) {
        if nodes.len() <= 1 {
            for node in nodes {
                self.emit_ui_node(out, node, depth, false);
            }
        } else {
            self.imports.column = true;
            let indent = "    ".repeat(depth);
            let _ = writeln!(out, "{indent}Column(modifier = Modifier.fillMaxSize()) {{");
            for node in nodes {
                self.emit_ui_node(out, node, depth + 1, false);
            }
            let _ = writeln!(out, "{indent}}}");
        }
    }

    fn emit_ui_node(&mut self, out: &mut String, node: &UiNode, depth: usize, in_row: bool) {
        let indent = "    ".repeat(depth);
        let empty = self.ui_locals.clone();

        match node.widget.as_str() {
            "弹性下拉刷新" => {
                let refreshing = node
                    .get_prop("正在刷新")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let on_refresh = self.emit_callback_lambda(node.get_prop("刷新回调"));

                let mut args = vec![
                    format!("正在刷新 = {refreshing}"),
                    format!("刷新回调 = {on_refresh}"),
                ];
                if let Some(e) = node.get_prop("下拉提示") {
                    args.push(format!(
                        "下拉提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("松手提示") {
                    args.push(format!(
                        "松手提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("刷新中提示") {
                    args.push(format!(
                        "刷新中提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E弹性下拉刷新(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "滚动区域" => {
                self.imports.column = true;
                self.imports.scroll = true;
                self.imports.padding = true;
                self.imports.arrangement = true;
                self.imports.dp = true;

                let pad = self.emit_dp_expr(node.get_prop("内边距"), 16);
                let space = self.emit_dp_expr(node.get_prop("间距"), 14);
                let _ = writeln!(out, "{indent}Column(");
                let _ = writeln!(out, "{indent}    modifier = Modifier");
                let _ = writeln!(out, "{indent}        .fillMaxSize()");
                let _ = writeln!(out, "{indent}        .verticalScroll(rememberScrollState())");
                let _ = writeln!(
                    out,
                    "{indent}        .padding(horizontal = {pad}, vertical = 14.dp),"
                );
                let _ = writeln!(
                    out,
                    "{indent}    verticalArrangement = Arrangement.spacedBy({space}),"
                );
                let _ = writeln!(out, "{indent}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "纵向布局" => {
                self.imports.dp = true;
                let base_mod = if in_row {
                    "Modifier.weight(1f)"
                } else {
                    self.imports.fill_max_width = true;
                    "Modifier.fillMaxWidth()"
                };

                let space = self.emit_dp_expr(node.get_prop("间距"), 12);
                let modifier = if let Some(pad_expr) = node.get_prop("内边距") {
                    if matches!(pad_expr, Expr::IntLit(0, _)) {
                        base_mod.to_string()
                    } else {
                        self.imports.padding = true;
                        let pad = self.emit_dp_expr(Some(pad_expr), 0);
                        format!("{base_mod}.padding({pad})")
                    }
                } else {
                    base_mod.to_string()
                };

                let center_arg = if let Some(c_expr) = node.get_prop("居中") {
                    self.imports.alignment = true;
                    match c_expr {
                        Expr::BoolLit(true, _) => Some("横向对齐 = Alignment.CenterHorizontally".to_string()),
                        Expr::BoolLit(false, _) => None,
                        other => {
                            let c = self.emit_expr_as(other, Some(&TypeName::Bool), &empty, true);
                            Some(format!(
                                "横向对齐 = if ({c}) Alignment.CenterHorizontally else Alignment.Start"
                            ))
                        }
                    }
                } else {
                    None
                };

                if let Some(align) = center_arg {
                    let _ = writeln!(
                        out,
                        "{indent}E纵向布局(modifier = {modifier}, 间距 = {space}, {align}) {{"
                    );
                } else {
                    let _ = writeln!(
                        out,
                        "{indent}E纵向布局(modifier = {modifier}, 间距 = {space}) {{"
                    );
                }
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "横向布局" => {
                self.imports.fill_max_width = true;
                self.imports.arrangement = true;
                self.imports.dp = true;

                let space = self.emit_dp_expr(node.get_prop("间距"), 10);
                let modifier = if let Some(pad_expr) = node.get_prop("内边距") {
                    if matches!(pad_expr, Expr::IntLit(0, _)) {
                        "Modifier.fillMaxWidth()".to_string()
                    } else {
                        self.imports.padding = true;
                        let pad = self.emit_dp_expr(Some(pad_expr), 0);
                        format!("Modifier.fillMaxWidth().padding({pad})")
                    }
                } else {
                    "Modifier.fillMaxWidth()".to_string()
                };

                let centered_arrangement = |imports: &mut ImportFlags, sp: &str| -> String {
                    imports.alignment = true;
                    format!("Arrangement.spacedBy({sp}, Alignment.CenterHorizontally)")
                };

                let arrangement = match (node.get_prop("两端对齐"), node.get_prop("居中")) {
                    (Some(Expr::BoolLit(true, _)), _) => "Arrangement.SpaceBetween".to_string(),
                    (_, Some(Expr::BoolLit(true, _))) => {
                        centered_arrangement(&mut self.imports, &space)
                    }
                    (Some(sb), Some(ct)) => {
                        let sb_c = self.emit_expr_as(sb, Some(&TypeName::Bool), &empty, true);
                        let ct_c = self.emit_expr_as(ct, Some(&TypeName::Bool), &empty, true);
                        let center_arr = centered_arrangement(&mut self.imports, &space);
                        format!(
                            "if ({sb_c}) Arrangement.SpaceBetween else if ({ct_c}) {center_arr} else Arrangement.spacedBy({space})"
                        )
                    }
                    (Some(sb), None) => {
                        if matches!(sb, Expr::BoolLit(false, _)) {
                            format!("Arrangement.spacedBy({space})")
                        } else {
                            let sb_c = self.emit_expr_as(sb, Some(&TypeName::Bool), &empty, true);
                            format!(
                                "if ({sb_c}) Arrangement.SpaceBetween else Arrangement.spacedBy({space})"
                            )
                        }
                    }
                    (None, Some(ct)) => {
                        if matches!(ct, Expr::BoolLit(false, _)) {
                            format!("Arrangement.spacedBy({space})")
                        } else {
                            let ct_c = self.emit_expr_as(ct, Some(&TypeName::Bool), &empty, true);
                            let center_arr = centered_arrangement(&mut self.imports, &space);
                            format!(
                                "if ({ct_c}) {center_arr} else Arrangement.spacedBy({space})"
                            )
                        }
                    }
                    (None, None) => format!("Arrangement.spacedBy({space})"),
                };

                let _ = writeln!(
                    out,
                    "{indent}E横向布局(modifier = {modifier}, 间距 = {space}, 横向排列 = {arrangement}) {{"
                );
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, true);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "层叠布局" => {
                self.imports.fill_max_width = true;
                let _ = writeln!(out, "{indent}E层叠布局(modifier = Modifier.fillMaxWidth()) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "液态玻璃卡片" => {
                self.imports.fill_max_width = true;
                self.imports.column = true;
                self.imports.padding = true;
                self.imports.arrangement = true;
                self.imports.dp = true;

                let radius = self.emit_dp_expr(node.get_prop("圆角"), 24);
                let pad = self.emit_dp_expr(node.get_prop("内边距"), 16);
                let inner_space = self.emit_dp_expr(node.get_prop("间距"), 10);

                let click_arg = node
                    .get_prop("点击")
                    .map(|e| format!(", onClick = {}", self.emit_callback_lambda(Some(e))))
                    .unwrap_or_default();

                let _ = writeln!(
                    out,
                    "{indent}E液态玻璃卡片(modifier = Modifier.fillMaxWidth(), 圆角 = {radius}{click_arg}) {{"
                );
                let _ = writeln!(
                    out,
                    "{indent}    Column(modifier = Modifier.fillMaxWidth().padding({pad}), verticalArrangement = Arrangement.spacedBy({inner_space})) {{"
                );
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 2, false);
                }
                let _ = writeln!(out, "{indent}    }}");
                let _ = writeln!(out, "{indent}}}");
            }
            "条件渲染" => {
                let cond = node
                    .get_prop("条件")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "true".to_string());
                let _ = writeln!(out, "{indent}if ({cond}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, in_row);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "循环渲染" => {
                let item_name = match node.get_prop("项名") {
                    Some(Expr::StringLit(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                    Some(Expr::Ident(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                    _ => "项".to_string(),
                };
                let (list_code, item_ty) = match node.get_prop("列表") {
                    Some(list_expr) => {
                        let ty = match self.infer_expr_type(list_expr, &empty) {
                            Some(TypeName::IntList) => TypeName::Int,
                            _ => TypeName::String,
                        };
                        let code = self.emit_expr(list_expr, &empty, true);
                        (code, ty)
                    }
                    None => ("emptyList<String>()".to_string(), TypeName::String),
                };
                let _ = writeln!(out, "{indent}for ({item_name} in {list_code}) {{");
                let prev = self.ui_locals.insert(item_name.clone(), item_ty);
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, in_row);
                }
                match prev {
                    Some(old) => {
                        self.ui_locals.insert(item_name, old);
                    }
                    None => {
                        self.ui_locals.remove(&item_name);
                    }
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "呼吸光晕评分" => {
                let mut args = Vec::new();
                let score = node
                    .get_prop("总分")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Int), &empty, true))
                    .unwrap_or_else(|| "0".to_string());
                args.push(format!("总分 = {score}"));

                for str_prop in [
                    "标签",
                    "等级",
                    "左指标名",
                    "左副标题",
                    "右指标名",
                    "右副标题",
                    "单位",
                ] {
                    if let Some(e) = node.get_prop(str_prop) {
                        args.push(format!(
                            "{str_prop} = {}",
                            self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                        ));
                    }
                }
                for int_prop in ["左指标值", "右指标值", "刷新键", "变化值"] {
                    if let Some(e) = node.get_prop(int_prop) {
                        args.push(format!(
                            "{int_prop} = {}",
                            self.emit_expr_as(e, Some(&TypeName::Int), &empty, true)
                        ));
                    }
                }
                for cb_prop in ["左点击", "右点击"] {
                    if let Some(e) = node.get_prop(cb_prop) {
                        args.push(format!(
                            "{cb_prop} = {}",
                            self.emit_callback_lambda(Some(e))
                        ));
                    }
                }
                let _ = writeln!(out, "{indent}E呼吸光晕评分(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "临床三色条" => {
                let mut args = Vec::new();
                for (prop_name, default_val) in [
                    ("当前值", "0f"),
                    ("最小值", "0f"),
                    ("最大值", "100f"),
                    ("正常阈值", "40f"),
                    ("严重阈值", "75f"),
                ] {
                    let val = node
                        .get_prop(prop_name)
                        .map(|e| self.emit_expr_as(e, Some(&TypeName::Float), &empty, true))
                        .unwrap_or_else(|| default_val.to_string());
                    args.push(format!("{prop_name} = {val}"));
                }
                if let Some(e) = node.get_prop("越高越好") {
                    args.push(format!(
                        "越高越好 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                for str_prop in ["左标签", "中标签", "右标签"] {
                    if let Some(e) = node.get_prop(str_prop) {
                        args.push(format!(
                            "{str_prop} = {}",
                            self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                        ));
                    }
                }
                let _ = writeln!(out, "{indent}E临床三色条(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "香槟洞察卡" => {
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let body = node
                    .get_prop("正文")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let mut args = vec![format!("标题 = {title}"), format!("正文 = {body}")];
                if let Some(e) = node.get_prop("操作文字") {
                    args.push(format!(
                        "操作文字 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("点击") {
                    args.push(format!("onClick = {}", self.emit_callback_lambda(Some(e))));
                }
                let _ = writeln!(out, "{indent}E香槟洞察卡(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "主操作按钮" => {
                self.imports.fill_max_width = true;
                let text = node
                    .get_prop("文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let on_click = self.emit_callback_lambda(node.get_prop("点击"));
                let mut args = vec![
                    format!("文字 = {text}"),
                    format!("onClick = {on_click}"),
                    "modifier = Modifier.fillMaxWidth()".to_string(),
                ];
                if let Some(e) = node.get_prop("副标题") {
                    args.push(format!(
                        "副标题 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("眉标") {
                    args.push(format!(
                        "眉标 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E主操作按钮(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "胶囊标签" => {
                let text = node
                    .get_prop("文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let mut args = vec![format!("文字 = {text}")];
                if let Some(hl) = node.get_prop("高亮") {
                    match hl {
                        Expr::BoolLit(true, _) => {
                            args.push("前景色 = E当前主题.ActionPrimaryFg".to_string());
                            args.push("背景色 = E当前主题.ActionPrimaryBg".to_string());
                        }
                        Expr::BoolLit(false, _) => {
                            args.push("前景色 = E当前主题.TextSecondary".to_string());
                            args.push("背景色 = E当前主题.BgSurfaceElevated".to_string());
                        }
                        other => {
                            let hl_code =
                                self.emit_expr_as(other, Some(&TypeName::Bool), &empty, true);
                            args.push(format!(
                                "前景色 = if ({hl_code}) E当前主题.ActionPrimaryFg else E当前主题.TextSecondary"
                            ));
                            args.push(format!(
                                "背景色 = if ({hl_code}) E当前主题.ActionPrimaryBg else E当前主题.BgSurfaceElevated"
                            ));
                        }
                    }
                }
                if let Some(e) = node.get_prop("点击") {
                    args.push(format!("onClick = {}", self.emit_callback_lambda(Some(e))));
                }
                let _ = writeln!(out, "{indent}E胶囊标签(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "长按确认表盘" => {
                let on_confirm = self.emit_callback_lambda(node.get_prop("确认回调"));
                let mut args = vec![format!("确认回调 = {on_confirm}")];
                if let Some(e) = node.get_prop("标签") {
                    args.push(format!(
                        "标签 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("已确认标签") {
                    args.push(format!(
                        "已确认标签 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("长按毫秒") {
                    args.push(format!(
                        "长按毫秒 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Int), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E长按确认表盘(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "评分环" => {
                let score = node
                    .get_prop("分数")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Int), &empty, true))
                    .unwrap_or_else(|| "0".to_string());
                let label = node
                    .get_prop("标签")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let mut args = vec![format!("score = {score}"), format!("label = {label}")];
                if let Some(e) = node.get_prop("单位") {
                    args.push(format!(
                        "unit = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("副标题") {
                    args.push(format!(
                        "subtitle = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("刷新键") {
                    args.push(format!(
                        "refreshKey = {}",
                        self.emit_expr_as(e, Some(&TypeName::Int), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E评分环(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "文本" => {
                self.imports.text = true;
                self.imports.sp = true;
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let style = match node.get_prop("样式") {
                    Some(Expr::StringLit(s, _)) => s.as_str(),
                    _ => "正文",
                };
                match style {
                    "标题" => {
                        self.imports.font_weight = true;
                        let _ = writeln!(
                            out,
                            "{indent}Text(text = {content}, fontSize = 22.sp, fontWeight = FontWeight.Bold, color = E当前主题.TextPrimary)"
                        );
                    }
                    "副标题" => {
                        self.imports.font_weight = true;
                        let _ = writeln!(
                            out,
                            "{indent}Text(text = {content}, fontSize = 15.sp, fontWeight = FontWeight.SemiBold, color = E当前主题.TextPrimary)"
                        );
                    }
                    "说明" => {
                        let _ = writeln!(
                            out,
                            "{indent}Text(text = {content}, fontSize = 12.sp, lineHeight = 18.sp, color = E当前主题.TextSecondary)"
                        );
                    }
                    "强调" => {
                        self.imports.font_weight = true;
                        let _ = writeln!(
                            out,
                            "{indent}Text(text = {content}, fontSize = 13.sp, fontWeight = FontWeight.SemiBold, color = E当前主题.Emerald)"
                        );
                    }
                    "数字" => {
                        self.imports.font_weight = true;
                        let _ = writeln!(
                            out,
                            "{indent}Text(text = {content}, fontSize = 26.sp, fontWeight = FontWeight.Light, color = E当前主题.TextPrimary)"
                        );
                    }
                    _ => {
                        let _ = writeln!(
                            out,
                            "{indent}Text(text = {content}, fontSize = 14.sp, lineHeight = 20.sp, color = E当前主题.TextPrimary)"
                        );
                    }
                }
            }
            "间距" => {
                self.imports.dp = true;
                let h = self.emit_dp_expr(node.get_prop("高度"), 12);
                let w = self.emit_dp_expr(node.get_prop("宽度"), 0);
                let _ = writeln!(out, "{indent}E间距(高度 = {h}, 宽度 = {w})");
            }
            "底部悬浮玻璃导航栏" => {
                let current_idx = node
                    .get_prop("当前索引")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Int), &empty, true))
                    .unwrap_or_else(|| "0".to_string());
                let on_select = self.emit_index_callback_lambda(node.get_prop("切换回调"));

                let items_code = match node.get_prop("项目") {
                    Some(Expr::StringLit(raw, _)) => {
                        let parts: Vec<&str> =
                            raw.split('|').map(str::trim).filter(|s| !s.is_empty()).collect();
                        let mut entries = Vec::new();
                        for (idx, title) in parts.iter().enumerate() {
                            let icon = DOCK_ICONS[idx % DOCK_ICONS.len()];
                            self.imports.dock_icons.insert(icon);
                            entries.push(format!(
                                "EDockItem({}, Icons.Rounded.{icon})",
                                kotlin_string_literal(title)
                            ));
                        }
                        format!("listOf({})", entries.join(", "))
                    }
                    Some(expr) => {
                        for icon in DOCK_ICONS {
                            self.imports.dock_icons.insert(icon);
                        }
                        let raw_expr =
                            self.emit_expr_as(expr, Some(&TypeName::String), &empty, true);
                        format!(
                            "({raw_expr}).split(\"|\").mapIndexed {{ idx, title -> EDockItem(title, listOf(Icons.Rounded.Dashboard, Icons.Rounded.AccessibilityNew, Icons.Rounded.Memory, Icons.Rounded.Settings, Icons.Rounded.Favorite)[idx % 5]) }}"
                        )
                    }
                    None => "emptyList()".to_string(),
                };

                let _ = writeln!(out, "{indent}E底部悬浮玻璃导航栏(");
                let _ = writeln!(out, "{indent}    项目列表 = {items_code},");
                let _ = writeln!(out, "{indent}    当前索引 = {current_idx},");
                let _ = writeln!(out, "{indent}    选中回调 = {on_select},");
                let _ = writeln!(out, "{indent})");
            }
            "确认弹窗" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let body = node
                    .get_prop("正文")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let confirm_text = node
                    .get_prop("确认文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"确认\"".to_string());
                let cancel_text = node
                    .get_prop("取消文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"取消\"".to_string());
                let on_confirm = self.emit_callback_lambda(node.get_prop("确认回调"));
                let on_cancel = self.emit_callback_lambda(node.get_prop("取消回调"));

                let _ = writeln!(out, "{indent}E确认弹窗(");
                let _ = writeln!(out, "{indent}    显示 = {show},");
                let _ = writeln!(out, "{indent}    标题 = {title},");
                let _ = writeln!(out, "{indent}    正文 = {body},");
                let _ = writeln!(out, "{indent}    确认文字 = {confirm_text},");
                let _ = writeln!(out, "{indent}    取消文字 = {cancel_text},");
                let _ = writeln!(out, "{indent}    确认回调 = {on_confirm},");
                let _ = writeln!(out, "{indent}    取消回调 = {on_cancel},");
                let _ = writeln!(out, "{indent})");
            }
            "底部玻璃弹窗" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let on_close = self.emit_callback_lambda(node.get_prop("关闭回调"));

                let _ = writeln!(out, "{indent}E底部玻璃弹窗(");
                let _ = writeln!(out, "{indent}    显示 = {show},");
                let _ = writeln!(out, "{indent}    标题 = {title},");
                let _ = writeln!(out, "{indent}    关闭回调 = {on_close},");
                let _ = writeln!(out, "{indent}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "顶部轻提示" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let kind = node
                    .get_prop("类型")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"info\"".to_string());

                let _ = writeln!(out, "{indent}E顶部轻提示(");
                let _ = writeln!(out, "{indent}    显示 = {show},");
                let _ = writeln!(out, "{indent}    内容 = {content},");
                let _ = writeln!(out, "{indent}    类型 = {kind},");
                if let Some(close_cb) = node.get_prop("关闭回调") {
                    let on_close = self.emit_callback_lambda(Some(close_cb));
                    let _ = writeln!(out, "{indent}    关闭回调 = {on_close},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "进度条" => {
                self.imports.stdlib = true;
                let progress = node
                    .get_prop("进度")
                    .map(|e| {
                        let raw = self.emit_expr(e, &empty, true);
                        format!("({raw}).toFloat()")
                    })
                    .unwrap_or_else(|| "0f".to_string());
                let _ = writeln!(out, "{indent}E进度条(");
                let _ = writeln!(out, "{indent}    进度 = {progress},");
                if let Some(e) = node.get_prop("标签") {
                    let label = self.emit_expr_as(e, Some(&TypeName::String), &empty, true);
                    let _ = writeln!(out, "{indent}    标签 = {label},");
                }
                if let Some(e) = node.get_prop("右侧文字") {
                    let right_text = self.emit_expr_as(e, Some(&TypeName::String), &empty, true);
                    let _ = writeln!(out, "{indent}    右侧文字 = {right_text},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "加载等待遮罩" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let hint = node
                    .get_prop("提示文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"正在处理...\"".to_string());

                let _ = writeln!(out, "{indent}E加载等待遮罩(");
                let _ = writeln!(out, "{indent}    显示 = {show},");
                let _ = writeln!(out, "{indent}    提示文字 = {hint},");
                let _ = writeln!(out, "{indent})");
            }
            "输入框" => {
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let on_change =
                    self.emit_value_callback_lambda(node.get_prop("变更回调"), TypeName::String);
                let mut args = vec![
                    format!("内容 = {content}"),
                    format!("变更回调 = {on_change}"),
                ];
                if let Some(e) = node.get_prop("标签") {
                    args.push(format!(
                        "标签 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("占位提示") {
                    args.push(format!(
                        "占位提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("密码模式") {
                    args.push(format!(
                        "密码模式 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("单行") {
                    args.push(format!(
                        "单行 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E输入框(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "开关" => {
                let checked = node
                    .get_prop("已开启")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let on_toggle =
                    self.emit_value_callback_lambda(node.get_prop("切换回调"), TypeName::Bool);
                let mut args = vec![
                    format!("已开启 = {checked}"),
                    format!("切换回调 = {on_toggle}"),
                ];
                if let Some(e) = node.get_prop("标签") {
                    args.push(format!(
                        "标签 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("副标题") {
                    args.push(format!(
                        "副标题 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E开关(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "滑块" => {
                let current_val = node
                    .get_prop("当前值")
                    .map(|e| format!("({}).toFloat()", self.emit_expr(e, &empty, true)))
                    .unwrap_or_else(|| "(0.0).toFloat()".to_string());
                let on_change =
                    self.emit_value_callback_lambda(node.get_prop("变更回调"), TypeName::Float);
                let min_val = node
                    .get_prop("最小值")
                    .map(|e| format!("({}).toFloat()", self.emit_expr(e, &empty, true)))
                    .unwrap_or_else(|| "(0.0).toFloat()".to_string());
                let max_val = node
                    .get_prop("最大值")
                    .map(|e| format!("({}).toFloat()", self.emit_expr(e, &empty, true)))
                    .unwrap_or_else(|| "(100.0).toFloat()".to_string());
                let mut args = vec![
                    format!("当前值 = {current_val}"),
                    format!("变更回调 = {on_change}"),
                    format!("最小值 = {min_val}"),
                    format!("最大值 = {max_val}"),
                ];
                if let Some(e) = node.get_prop("标签") {
                    args.push(format!(
                        "标签 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("单位") {
                    args.push(format!(
                        "单位 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E滑块(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent})");
            }
            unknown => {
                let _ = writeln!(out, "{indent}// Unsupported widget: {unknown}");
            }
        }
    }

    fn emit_dp_expr(&mut self, expr: Option<&Expr>, default_dp: i64) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::IntLit(v, _)) => format!("{v}.dp"),
            Some(Expr::FloatLit(_, lex, _)) => format!("{lex}.dp"),
            Some(other) => {
                let code = self.emit_expr_as(other, Some(&TypeName::Int), &empty, true);
                format!("({code}).dp")
            }
            None => format!("{default_dp}.dp"),
        }
    }

    fn emit_callback_lambda(&mut self, expr: Option<&Expr>) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::Ident(sub_name, _)) => format!("{{ state.{sub_name}() }}"),
            Some(other) => {
                let code = self.emit_expr(other, &empty, true);
                format!("{{ {code} }}")
            }
            None => "{}".to_string(),
        }
    }

    fn emit_index_callback_lambda(&mut self, expr: Option<&Expr>) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                if let Some(sub) = self.program.find_subroutine(sub_name) {
                    if let Some(first_param) = sub.params.first() {
                        let arg = match first_param.ty {
                            TypeName::Long => "idx.toLong()",
                            TypeName::Float => "idx.toFloat()",
                            TypeName::Double => "idx.toDouble()",
                            TypeName::String => "idx.toString()",
                            _ => "idx",
                        };
                        return format!("{{ idx -> state.{sub_name}({arg}) }}");
                    }
                }
                format!("{{ _ -> state.{sub_name}() }}")
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty, true);
                format!("{{ _ -> {code} }}")
            }
            None => "{ _ -> }".to_string(),
        }
    }

    fn emit_value_callback_lambda(
        &mut self,
        expr: Option<&Expr>,
        source_ty: TypeName,
    ) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                if let Some(sub) = self.program.find_subroutine(sub_name) {
                    if let Some(first_param) = sub.params.first() {
                        let arg = match (&source_ty, &first_param.ty) {
                            (TypeName::Float, TypeName::Double) => "v.toDouble()",
                            (TypeName::Float, TypeName::Int) => "v.toInt()",
                            (TypeName::Float, TypeName::Long) => "v.toLong()",
                            _ => "v",
                        };
                        return format!("{{ v -> state.{sub_name}({arg}) }}");
                    }
                    return format!("{{ _ -> state.{sub_name}() }}");
                }
                format!("{{ v -> state.{sub_name}(v) }}")
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty, true);
                format!("{{ _ -> {code} }}")
            }
            None => "{ _ -> }".to_string(),
        }
    }

    // ==================== Expression Emission & Coercion ====================

    fn emit_expr_as(
        &mut self,
        expr: &Expr,
        expected: Option<&TypeName>,
        locals: &HashMap<String, TypeName>,
        in_ui: bool,
    ) -> String {
        let Some(exp_ty) = expected else {
            return self.emit_expr(expr, locals, in_ui);
        };

        // Fast-path clean literals for Kotlin numeric types.
        match (exp_ty, expr) {
            (TypeName::Float, Expr::IntLit(v, _)) => return format!("{v}f"),
            (TypeName::Float, Expr::FloatLit(_, lex, _)) => return format!("{lex}f"),
            (
                TypeName::Float,
                Expr::Unary {
                    op: UnaryOp::Neg,
                    expr: inner,
                    ..
                },
            ) => match inner.as_ref() {
                Expr::IntLit(v, _) => return format!("-{v}f"),
                Expr::FloatLit(_, lex, _) => return format!("-{lex}f"),
                _ => {}
            },
            (TypeName::Double, Expr::IntLit(v, _)) => return format!("{v}.0"),
            (TypeName::Double, Expr::FloatLit(_, lex, _)) => return lex.clone(),
            (
                TypeName::Double,
                Expr::Unary {
                    op: UnaryOp::Neg,
                    expr: inner,
                    ..
                },
            ) => match inner.as_ref() {
                Expr::IntLit(v, _) => return format!("-{v}.0"),
                Expr::FloatLit(_, lex, _) => return format!("-{lex}"),
                _ => {}
            },
            (TypeName::Long, Expr::IntLit(v, _)) => return format!("{v}L"),
            (
                TypeName::Long,
                Expr::Unary {
                    op: UnaryOp::Neg,
                    expr: inner,
                    ..
                },
            ) => {
                if let Expr::IntLit(v, _) = inner.as_ref() {
                    return format!("-{v}L");
                }
            }
            (TypeName::Int, Expr::IntLit(v, _)) => return v.to_string(),
            (TypeName::StringList, Expr::ListLit(items, _)) => {
                if items.is_empty() {
                    return "mutableListOf<String>()".to_string();
                }
                let rendered: Vec<String> = items
                    .iter()
                    .map(|it| self.emit_expr_as(it, Some(&TypeName::String), locals, in_ui))
                    .collect();
                return format!("mutableListOf({})", rendered.join(", "));
            }
            (TypeName::IntList, Expr::ListLit(items, _)) => {
                if items.is_empty() {
                    return "mutableListOf<Int>()".to_string();
                }
                let rendered: Vec<String> = items
                    .iter()
                    .map(|it| self.emit_expr_as(it, Some(&TypeName::Int), locals, in_ui))
                    .collect();
                return format!("mutableListOf({})", rendered.join(", "));
            }
            _ => {}
        }

        let inferred = self.infer_expr_type(expr, locals);
        let raw = self.emit_expr(expr, locals, in_ui);
        if inferred.as_ref() == Some(exp_ty) {
            return raw;
        }

        match exp_ty {
            TypeName::Int => format!("({raw}).toInt()"),
            TypeName::Long => format!("({raw}).toLong()"),
            TypeName::Float => format!("({raw}).toFloat()"),
            TypeName::Double => format!("({raw}).toDouble()"),
            TypeName::String => {
                if matches!(expr, Expr::StringLit(..)) {
                    raw
                } else {
                    format!("({raw}).toString()")
                }
            }
            TypeName::Bool
            | TypeName::StringList
            | TypeName::IntList
            | TypeName::Custom(_) => raw,
        }
    }

    fn emit_expr(
        &mut self,
        expr: &Expr,
        locals: &HashMap<String, TypeName>,
        in_ui: bool,
    ) -> String {
        match expr {
            Expr::IntLit(v, _) => v.to_string(),
            Expr::FloatLit(_, lex, _) => lex.clone(),
            Expr::StringLit(s, _) => kotlin_string_literal(s),
            Expr::BoolLit(b, _) => if *b { "true" } else { "false" }.to_string(),
            Expr::ListLit(items, _) => {
                if items.is_empty() {
                    "mutableListOf<String>()".to_string()
                } else {
                    let rendered: Vec<String> = items
                        .iter()
                        .map(|it| self.emit_expr(it, locals, in_ui))
                        .collect();
                    format!("mutableListOf({})", rendered.join(", "))
                }
            }
            Expr::Ident(name, _) => {
                if in_ui && self.state_types.contains_key(name) && !locals.contains_key(name) {
                    format!("state.{name}")
                } else {
                    name.clone()
                }
            }
            Expr::Unary { op, expr: inner, .. } => {
                let inner_code = self.emit_expr(inner, locals, in_ui);
                let wrap = matches!(inner.as_ref(), Expr::Binary { .. });
                if wrap {
                    format!("{}({inner_code})", op.symbol())
                } else {
                    format!("{}{inner_code}", op.symbol())
                }
            }
            Expr::Binary {
                op, left, right, ..
            } => self.emit_binary(*op, left, right, locals, in_ui),
            Expr::FieldAccess { target, field, .. } => {
                if let Expr::Ident(owner, _) = target.as_ref() {
                    if !locals.contains_key(owner)
                        && !self.state_types.contains_key(owner)
                        && is_stdlib_class(owner)
                    {
                        self.imports.stdlib = true;
                    }
                }
                let recv = self.emit_expr(target, locals, in_ui);
                let mapped_recv = if recv == "MiniErtNapi" {
                    "MiniErtNative".to_string()
                } else {
                    recv
                };
                format!("{mapped_recv}.{field}")
            }
            Expr::Call { callee, args, .. } => self.emit_call(callee, args, locals, in_ui),
        }
    }

    fn emit_binary(
        &mut self,
        op: BinOp,
        left: &Expr,
        right: &Expr,
        locals: &HashMap<String, TypeName>,
        in_ui: bool,
    ) -> String {
        let lt = self.infer_expr_type(left, locals);
        let rt = self.infer_expr_type(right, locals);

        // String concatenation: Kotlin `Int + String` does not compile; coerce left to String.
        if op == BinOp::Add {
            let right_is_str = rt == Some(TypeName::String);
            let left_is_str = lt == Some(TypeName::String);
            if right_is_str && !left_is_str {
                let l = self.emit_expr(left, locals, in_ui);
                let r = self.emit_expr(right, locals, in_ui);
                return format!("({l}).toString() + {r}");
            }
        }

        // Kotlin forbids `==` / `!=` across mismatched numeric types (e.g. Float == Double, Int == Double).
        if matches!(op, BinOp::Eq | BinOp::NotEq) {
            if let (Some(l_ty), Some(r_ty)) = (&lt, &rt) {
                if l_ty != r_ty && is_numeric_type(l_ty) && is_numeric_type(r_ty) {
                    let common = wider_numeric_type(l_ty, r_ty);
                    let l = self.emit_expr_as(left, Some(&common), locals, in_ui);
                    let r = self.emit_expr_as(right, Some(&common), locals, in_ui);
                    return format!("{l} {} {r}", op.symbol());
                }
            }
        }

        let l_raw = self.emit_expr(left, locals, in_ui);
        let r_raw = self.emit_expr(right, locals, in_ui);
        let l = if needs_parens(left, op, false) {
            format!("({l_raw})")
        } else {
            l_raw
        };
        let r = if needs_parens(right, op, true) {
            format!("({r_raw})")
        } else {
            r_raw
        };
        format!("{l} {} {r}", op.symbol())
    }

    fn emit_call(
        &mut self,
        callee: &Expr,
        args: &[Expr],
        locals: &HashMap<String, TypeName>,
        in_ui: bool,
    ) -> String {
        // 1. Built-in conversion functions & unqualified calls
        if let Expr::Ident(name, _) = callee {
            match name.as_str() {
                "到文本" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals, in_ui);
                    return format!("({a}).toString()");
                }
                "到整数" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals, in_ui);
                    return format!("({a}).toInt()");
                }
                "到小数" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals, in_ui);
                    return format!("({a}).toFloat()");
                }
                "到双精度" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals, in_ui);
                    return format!("({a}).toDouble()");
                }
                "取反" if args.len() == 1 => {
                    let a = self.emit_expr(&args[0], locals, in_ui);
                    return format!("!({a})");
                }
                _ => {}
            }

            // Built-in multi-page navigation stack commands
            if is_nav_builtin(name) {
                let prefix = if in_ui { "state." } else { "" };
                if name == "进入页面" {
                    let arg = args
                        .first()
                        .map(|a| self.emit_expr_as(a, Some(&TypeName::String), locals, in_ui))
                        .unwrap_or_else(|| "\"\"".to_string());
                    return format!("{prefix}进入页面({arg})");
                }
                return format!("{prefix}{name}()");
            }

            // User-defined subroutine call
            if let Some(param_tys) = self.sub_param_types.get(name).cloned() {
                let emitted_args: Vec<String> = args
                    .iter()
                    .enumerate()
                    .map(|(idx, a)| self.emit_expr_as(a, param_tys.get(idx), locals, in_ui))
                    .collect();
                let prefix = if in_ui { "state." } else { "" };
                return format!("{prefix}{name}({})", emitted_args.join(", "));
            }

            // Unqualified core runtime command (e.g. `四舍五入`, `原生体态评分`, `轻提示`)
            if let Some((owner, method)) = self.spec.resolve_unqualified(name, Target::Android) {
                let owner = owner.to_string();
                let method = method.to_string();
                return self.emit_runtime_call(&owner, &method, args, locals, in_ui);
            }
        }

        // 2. External Android `.aar` thin-binding call (`<alias>.<Class>.<method>` or `<alias>.<method>`)
        if let Some(resolved) = self.resolve_external_android_call(callee, locals) {
            let pkg = resolved.binding.kotlin_binding_package();
            let kotlin_callee = resolved.kotlin_callee();
            let param_types: Vec<Option<TypeName>> = resolved
                .select_overload_for_arity(args.len())
                .map(|m| {
                    let mut tys = Vec::new();
                    if !m.is_static && !m.is_constructor {
                        tys.push(None); // instance receiver
                    }
                    for p in &m.params {
                        tys.push(p.to_type_name());
                    }
                    tys
                })
                .unwrap_or_default();
            self.imports.binding_packages.insert(pkg);
            let emitted_args: Vec<String> = args
                .iter()
                .enumerate()
                .map(|(idx, a)| {
                    let expected = param_types.get(idx).and_then(|t| t.as_ref());
                    self.emit_expr_as(a, expected, locals, in_ui)
                })
                .collect();
            return format!("{kotlin_callee}({})", emitted_args.join(", "));
        }

        // 3. Qualified module call (e.g. `EMath.四舍五入`, `ESystem.轻提示`, `E权限.是否已授权`, `MiniErtNative.原生体态评分`)
        if let Expr::FieldAccess { target, field, .. } = callee {
            if let Expr::Ident(owner, _) = target.as_ref() {
                let canonical_owner = if owner == "MiniErtNapi" {
                    "MiniErtNative"
                } else {
                    owner.as_str()
                };
                if is_runtime_module(canonical_owner) {
                    return self.emit_runtime_call(canonical_owner, field, args, locals, in_ui);
                }
            }
        }

        // 4. Generic method or expression call (e.g. `parsed.取整数("overall", 88)`)
        let callee_code = self.emit_expr(callee, locals, in_ui);
        let emitted_args: Vec<String> = args
            .iter()
            .map(|a| self.emit_expr(a, locals, in_ui))
            .collect();
        format!("{callee_code}({})", emitted_args.join(", "))
    }

    fn resolve_external_android_call(
        &self,
        callee: &Expr,
        locals: &HashMap<String, TypeName>,
    ) -> Option<ResolvedBoundCall<'a>> {
        let Expr::FieldAccess { target, field, .. } = callee else {
            return None;
        };
        if let Expr::FieldAccess {
            target: root,
            field: class_name,
            ..
        } = target.as_ref()
        {
            if let Expr::Ident(alias, _) = root.as_ref() {
                if !locals.contains_key(alias) && !self.state_types.contains_key(alias) {
                    if let Some(binding) = self.bindings.get(alias) {
                        if binding.platform == Target::Android {
                            return binding.resolve_method(Some(class_name), field).ok();
                        }
                    }
                }
            }
        }
        if let Expr::Ident(alias, _) = target.as_ref() {
            if !locals.contains_key(alias) && !self.state_types.contains_key(alias) {
                if let Some(binding) = self.bindings.get(alias) {
                    if binding.platform == Target::Android {
                        return binding.resolve_method(None, field).ok();
                    }
                }
            }
        }
        None
    }

    fn track_type_import(&mut self, ty: &TypeName) {
        if let TypeName::Custom(name) = ty {
            if is_stdlib_class(name) {
                self.imports.stdlib = true;
            }
        }
    }

    fn emit_runtime_call(
        &mut self,
        owner: &str,
        method: &str,
        args: &[Expr],
        locals: &HashMap<String, TypeName>,
        in_ui: bool,
    ) -> String {
        if is_stdlib_class(owner) {
            self.imports.stdlib = true;
        }
        let mut emitted: Vec<String> = Vec::new();

        // Android ESystem / E文件 / E权限 / E蓝牙 methods that require `Context` as first argument
        let needs_ctx = matches!(
            (owner, method),
            (
                "ESystem",
                "轻提示" | "震动反馈" | "复制剪贴板" | "读剪贴板" | "分享文本" | "取应用版本名" | "取屏幕宽高Dp"
            ) | ("E文件", "取沙盒目录" | "取缓存目录")
                | ("E权限", "是否已授权" | "取权限状态摘要")
                | ("E蓝牙", "是否支持BLE" | "是否已开启")
        );
        if needs_ctx {
            self.imports.context = true;
            emitted.push("context".to_string());
        }

        match (owner, method) {
            ("MiniErtNative", "原生体态评分") => {
                for arg in args {
                    emitted.push(self.emit_expr_as(arg, Some(&TypeName::Double), locals, in_ui));
                }
            }
            ("EMath", "四舍五入") => {
                if let Some(a0) = args.first() {
                    emitted.push(self.emit_expr_as(a0, Some(&TypeName::Double), locals, in_ui));
                }
                if let Some(a1) = args.get(1) {
                    emitted.push(self.emit_expr_as(a1, Some(&TypeName::Int), locals, in_ui));
                }
            }
            ("EMath", "求次方" | "求平方根" | "取整" | "绝对取整") => {
                for arg in args {
                    emitted.push(self.emit_expr_as(arg, Some(&TypeName::Double), locals, in_ui));
                }
            }
            ("EMath", "数值到金额") => {
                if let Some(a0) = args.first() {
                    emitted.push(self.emit_expr_as(a0, Some(&TypeName::Double), locals, in_ui));
                }
                if let Some(a1) = args.get(1) {
                    emitted.push(self.emit_expr_as(a1, Some(&TypeName::Bool), locals, in_ui));
                }
            }
            ("EMath", "夹紧") => {
                let any_float = args.iter().any(|a| {
                    matches!(
                        self.infer_expr_type(a, locals),
                        Some(TypeName::Float | TypeName::Double)
                    )
                });
                let target_ty = if any_float {
                    TypeName::Double
                } else {
                    TypeName::Int
                };
                for arg in args {
                    emitted.push(self.emit_expr_as(arg, Some(&target_ty), locals, in_ui));
                }
            }
            ("ESystem", "震动反馈") => {
                if let Some(a0) = args.first() {
                    emitted.push(self.emit_expr_as(a0, Some(&TypeName::Long), locals, in_ui));
                }
                if let Some(a1) = args.get(1) {
                    emitted.push(self.emit_expr_as(a1, Some(&TypeName::Int), locals, in_ui));
                }
            }
            ("EAsync", "延时") => {
                if let Some(a0) = args.first() {
                    emitted.push(self.emit_expr_as(a0, Some(&TypeName::Long), locals, in_ui));
                }
            }
            ("EDateTime", "时间到文本") => {
                if let Some(a0) = args.first() {
                    emitted.push(self.emit_expr_as(a0, Some(&TypeName::Long), locals, in_ui));
                }
                if let Some(a1) = args.get(1) {
                    emitted.push(self.emit_expr_as(a1, Some(&TypeName::String), locals, in_ui));
                }
            }
            ("EDateTime", "增减天数" | "增减小时") => {
                if let Some(a0) = args.first() {
                    emitted.push(self.emit_expr_as(a0, Some(&TypeName::Long), locals, in_ui));
                }
                if let Some(a1) = args.get(1) {
                    emitted.push(self.emit_expr_as(a1, Some(&TypeName::Int), locals, in_ui));
                }
            }
            ("EDateTime", "取时间间隔秒" | "是否同一天" | "取星期几") => {
                for arg in args {
                    emitted.push(self.emit_expr_as(arg, Some(&TypeName::Long), locals, in_ui));
                }
            }
            _ => {
                for arg in args {
                    emitted.push(self.emit_expr(arg, locals, in_ui));
                }
            }
        }

        format!("{owner}.{method}({})", emitted.join(", "))
    }

    fn infer_expr_type(
        &self,
        expr: &Expr,
        locals: &HashMap<String, TypeName>,
    ) -> Option<TypeName> {
        match expr {
            Expr::IntLit(..) => Some(TypeName::Int),
            Expr::FloatLit(..) => Some(TypeName::Double),
            Expr::StringLit(..) => Some(TypeName::String),
            Expr::BoolLit(..) => Some(TypeName::Bool),
            Expr::ListLit(items, _) => match items.first().and_then(|e| self.infer_expr_type(e, locals)) {
                Some(TypeName::Int) => Some(TypeName::IntList),
                Some(TypeName::String) => Some(TypeName::StringList),
                _ => None,
            },
            Expr::Ident(name, _) => locals
                .get(name)
                .or_else(|| self.state_types.get(name))
                .cloned(),
            Expr::Unary { op, expr: inner, .. } => match op {
                UnaryOp::Not => Some(TypeName::Bool),
                UnaryOp::Neg => self.infer_expr_type(inner, locals),
            },
            Expr::Binary {
                op, left, right, ..
            } => match op {
                BinOp::Eq
                | BinOp::NotEq
                | BinOp::Gt
                | BinOp::Ge
                | BinOp::Lt
                | BinOp::Le
                | BinOp::And
                | BinOp::Or => Some(TypeName::Bool),
                BinOp::Add => {
                    let lt = self.infer_expr_type(left, locals);
                    let rt = self.infer_expr_type(right, locals);
                    if lt == Some(TypeName::String) || rt == Some(TypeName::String) {
                        Some(TypeName::String)
                    } else if let (Some(l), Some(r)) = (lt, rt) {
                        if is_numeric_type(&l) && is_numeric_type(&r) {
                            Some(wider_numeric_type(&l, &r))
                        } else {
                            None
                        }
                    } else {
                        None
                    }
                }
                BinOp::Sub | BinOp::Mul | BinOp::Div | BinOp::Mod => {
                    let lt = self.infer_expr_type(left, locals)?;
                    let rt = self.infer_expr_type(right, locals)?;
                    if is_numeric_type(&lt) && is_numeric_type(&rt) {
                        Some(wider_numeric_type(&lt, &rt))
                    } else {
                        None
                    }
                }
            },
            Expr::Call { callee, args, .. } => {
                if let Some(resolved) = self.resolve_external_android_call(callee, locals) {
                    return resolved.inferred_return_type(args.len());
                }
                match callee.as_ref() {
                    Expr::Ident(name, _) => match name.as_str() {
                        "到文本" | "取当前页面" | "取内核版本" | "运行ABI自检" | "取内存统计"
                        | "原生SHA256" | "原生体态评分" | "取SHA256" | "取MD5" | "数值到金额"
                        | "时间到文本" | "取文本左边" | "取文本右边" | "取文本中间" | "删首尾空"
                        | "子文本替换" | "Base64编码" | "Hex编码" => Some(TypeName::String),
                        "到整数" | "取页面层数" | "取整" | "绝对取整" | "取随机数" | "取文本长度"
                        | "寻找文本" | "倒找文本" | "取星期几" => Some(TypeName::Int),
                        "取现行时间戳" | "取现行毫秒时间戳" | "文本到时间" | "增减天数"
                        | "增减小时" | "取时间间隔秒" => Some(TypeName::Long),
                        "到小数" => Some(TypeName::Float),
                        "到双精度" | "四舍五入" | "求次方" | "求平方根" => Some(TypeName::Double),
                        "取反" | "返回上页" | "是否包含" | "是否前缀" | "是否后缀" | "正则匹配"
                        | "是否同一天" => Some(TypeName::Bool),
                        other => self.sub_return_types.get(other).cloned().flatten(),
                    },
                    Expr::FieldAccess { field, .. } => match field.as_str() {
                        "取文本" | "到文本" | "到美化文本" | "取内核版本" | "运行ABI自检"
                        | "取内存统计" | "原生SHA256" | "原生体态评分" | "读文本"
                        | "取设备型号" | "取应用版本名" | "时间到文本" | "数值到金额"
                        | "取文本左边" | "取文本右边" | "取文本中间" | "删首空" | "删尾空"
                        | "删首尾空" | "删全部空" | "子文本替换" | "到大写" | "到小写"
                        | "取SHA256" | "取MD5" | "Base64编码" | "Hex编码" | "取权限状态摘要"
                        | "取信号等级文本" => {
                            Some(TypeName::String)
                        }
                        "取整数" | "读整数" | "取成员数" | "取文本长度" | "寻找文本"
                        | "倒找文本" | "取整" | "绝对取整" | "取随机数" | "取星期几"
                        | "计算缩放采样率" => {
                            Some(TypeName::Int)
                        }
                        "取长整数" | "读长整数" | "取现行时间戳" | "取现行毫秒时间戳"
                        | "增减天数" | "增减小时" | "取时间间隔秒" => Some(TypeName::Long),
                        "取小数" | "四舍五入" | "求次方" | "求平方根" => Some(TypeName::Double),
                        "读小数" => Some(TypeName::Float),
                        "取逻辑" | "读逻辑" | "是否存在" | "是否同一天" | "是否包含"
                        | "是否前缀" | "是否后缀" | "正则匹配" | "是否已授权" | "是否支持BLE"
                        | "是否已开启" => Some(TypeName::Bool),
                        "解析" | "新建对象" => Some(TypeName::Custom("EJson".to_string())),
                        _ => None,
                    },
                    _ => None,
                }
            }
            Expr::FieldAccess { .. } => None,
        }
    }
}

fn is_stdlib_class(name: &str) -> bool {
    matches!(
        name,
        "E权限" | "E权限类型" | "E图片工具" | "E图片信息" | "E蓝牙" | "E蓝牙设备"
    )
}

fn is_runtime_module(name: &str) -> bool {
    is_stdlib_class(name)
        || matches!(
            name,
            "EMath"
                | "EText"
                | "EBytes"
                | "EDateTime"
                | "EAsync"
                | "ESystem"
                | "E文件"
                | "EJson"
                | "E列表"
                | "E字典"
                | "E事件总线"
                | "MiniErtNative"
        )
}

fn is_numeric_type(ty: &TypeName) -> bool {
    matches!(
        ty,
        TypeName::Int | TypeName::Long | TypeName::Float | TypeName::Double
    )
}

fn wider_numeric_type(a: &TypeName, b: &TypeName) -> TypeName {
    let rank = |t: &TypeName| match t {
        TypeName::Int => 0,
        TypeName::Long => 1,
        TypeName::Float => 2,
        TypeName::Double => 3,
        _ => 0,
    };
    if rank(a) >= rank(b) {
        a.clone()
    } else {
        b.clone()
    }
}

fn kotlin_default_value(ty: &TypeName) -> String {
    match ty {
        TypeName::Int => "0".to_string(),
        TypeName::Long => "0L".to_string(),
        TypeName::Float => "0f".to_string(),
        TypeName::Double => "0.0".to_string(),
        TypeName::String => "\"\"".to_string(),
        TypeName::Bool => "false".to_string(),
        TypeName::StringList => "mutableListOf<String>()".to_string(),
        TypeName::IntList => "mutableListOf<Int>()".to_string(),
        TypeName::Custom(name) => match name.as_str() {
            "EJson" => "EJson.新建对象()".to_string(),
            "字节集" => "ByteArray(0)".to_string(),
            other => format!("{other}()"),
        },
    }
}

fn kotlin_string_literal(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 2);
    out.push('"');
    for ch in s.chars() {
        match ch {
            '\\' => out.push_str("\\\\"),
            '"' => out.push_str("\\\""),
            '$' => out.push_str("\\$"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c => out.push(c),
        }
    }
    out.push('"');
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
    c_prec < p_prec || (is_right && c_prec == p_prec && matches!(parent_op, BinOp::Sub | BinOp::Div | BinOp::Mod))
}

fn stmts_use_delay(stmts: &[Stmt]) -> bool {
    for stmt in stmts {
        match stmt {
            Stmt::LocalVar { init, .. } => {
                if let Some(e) = init {
                    if expr_uses_delay(e) {
                        return true;
                    }
                }
            }
            Stmt::Assign { value, .. } | Stmt::ExprStmt { expr: value, .. } => {
                if expr_uses_delay(value) {
                    return true;
                }
            }
            Stmt::IfTrue { cond, body, .. } => {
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
            Stmt::While { cond, body, .. } => {
                if expr_uses_delay(cond) || stmts_use_delay(body) {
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
