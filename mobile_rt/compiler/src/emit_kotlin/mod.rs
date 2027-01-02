//! Kotlin + Jetpack Compose code generator (`GeneratedMobileApp.kt`).
//!
//! Targets `com.openeasy.mobile.core.*`, `com.openeasy.mobile.stdlib.*`, and
//! `com.openeasy.mobile.ui.*` with zero hardcoded colors, zero unused imports,
//! and safe Kotlin numeric coercions.

mod bindings;
mod expr;
mod stmt;
mod ui;
mod widgets;

use std::collections::{BTreeSet, HashMap};
use std::fmt::Write as _;

use crate::ast::{attrs_enabled_for_target, Program, Stmt, TypeName};
use crate::checker::CoreSpec;
use crate::ebind::ExternalBindings;
use crate::span::Target;

use self::bindings::is_stdlib_class;
use self::expr::{infer_literal_or_const_type, kotlin_array_default_value, kotlin_default_value};
use self::stmt::stmts_use_delay;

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
pub(super) struct ImportFlags {
    pub(super) context: bool,
    pub(super) back_handler: bool,
    pub(super) scope: bool,
    pub(super) arrangement: bool,
    pub(super) column: bool,
    pub(super) fill_max_width: bool,
    pub(super) padding: bool,
    pub(super) status_bars_padding: bool,
    pub(super) scroll: bool,
    pub(super) scaffold: bool,
    pub(super) text: bool,
    pub(super) launched_effect: bool,
    pub(super) state_delegates: bool,
    pub(super) int_state: bool,
    pub(super) long_state: bool,
    pub(super) float_state: bool,
    pub(super) double_state: bool,
    pub(super) state_list: bool,
    pub(super) generic_state: bool,
    pub(super) remember: bool,
    pub(super) alignment: bool,
    pub(super) font_weight: bool,
    pub(super) dp: bool,
    pub(super) sp: bool,
    pub(super) stdlib: bool,
    pub(super) binding_packages: BTreeSet<String>,
    pub(super) dock_icons: BTreeSet<&'static str>,
}

pub(super) struct KotlinEmitter<'a> {
    pub(super) program: &'a Program,
    pub(super) spec: &'a CoreSpec,
    pub(super) bindings: &'a ExternalBindings,
    pub(super) imports: ImportFlags,
    pub(super) state_types: HashMap<String, TypeName>,
    pub(super) data_type_members: HashMap<String, HashMap<String, TypeName>>,
    pub(super) sub_return_types: HashMap<String, Option<TypeName>>,
    pub(super) sub_param_types: HashMap<String, Vec<TypeName>>,
    /// Void subroutines wrapped in `scope.launch { ... }`.
    pub(super) async_subs: HashMap<String, bool>,
    /// Value-returning `@异步` subroutines emitted as `suspend fun`.
    pub(super) suspend_subs: HashMap<String, bool>,
    pub(super) current_static_locals: HashMap<String, String>,
    pub(super) ui_locals: HashMap<String, TypeName>,
    pub(super) loop_counter: usize,
}

impl<'a> KotlinEmitter<'a> {
    fn new(program: &'a Program, spec: &'a CoreSpec, bindings: &'a ExternalBindings) -> Self {
        let mut data_type_members = HashMap::new();
        for dt in &program.data_types {
            if attrs_enabled_for_target(&dt.attrs, Target::Android) {
                let mut map = HashMap::new();
                for m in &dt.members {
                    map.insert(m.name.clone(), m.ty.clone());
                }
                data_type_members.insert(dt.name.clone(), map);
            }
        }

        let mut state_types = HashMap::new();
        for s in &program.states {
            if attrs_enabled_for_target(&s.attrs, Target::Android) {
                state_types.insert(s.name.clone(), s.ty.clone());
            }
        }
        for c in &program.constants {
            if attrs_enabled_for_target(&c.attrs, Target::Android) {
                state_types.insert(c.name.clone(), infer_literal_or_const_type(&c.value));
            }
        }
        for v in program.globals.iter().chain(program.assembly_vars.iter()) {
            if attrs_enabled_for_target(&v.attrs, Target::Android) {
                state_types.insert(v.name.clone(), v.ty.clone());
            }
        }

        let mut sub_return_types = HashMap::new();
        let mut sub_param_types = HashMap::new();
        let mut async_subs = HashMap::new();
        let mut suspend_subs = HashMap::new();
        for sub in &program.subroutines {
            if !attrs_enabled_for_target(&sub.attrs, Target::Android) {
                continue;
            }
            sub_return_types.insert(sub.name.clone(), sub.return_type.clone());
            sub_param_types.insert(
                sub.name.clone(),
                sub.params.iter().map(|p| p.ty.clone()).collect(),
            );
            let explicit_async = sub.has_explicit_async_attr();
            let launch_async =
                sub.return_type.is_none() && (explicit_async || stmts_use_delay(&sub.body));
            let is_suspend = sub.return_type.is_some() && explicit_async;
            async_subs.insert(sub.name.clone(), launch_async);
            suspend_subs.insert(sub.name.clone(), is_suspend);
        }

        Self {
            program,
            spec,
            bindings,
            imports: ImportFlags::default(),
            state_types,
            data_type_members,
            sub_return_types,
            sub_param_types,
            async_subs,
            suspend_subs,
            current_static_locals: HashMap::new(),
            ui_locals: HashMap::new(),
            loop_counter: 0,
        }
    }

    fn emit_file(&mut self, source_label: &str) -> String {
        let uses_nav = self.program.needs_navigation_stack();
        let has_active_subs = !self.sub_return_types.is_empty();
        let has_holder = !self.state_types.is_empty() || has_active_subs || uses_nav;
        if has_holder {
            self.imports.remember = true;
        }
        if uses_nav {
            self.imports.back_handler = true;
            self.imports.state_list = true;
        }
        if self.program.has_init_subroutine_for(Target::Android) {
            self.imports.launched_effect = true;
        }
        if self.async_subs.values().any(|&v| v) {
            self.imports.scope = true;
        }

        let data_types_block = self.emit_data_types_block();
        let error_helper_block = if self.program.uses_error_handling_for(Target::Android) {
            emit_kotlin_error_helper()
        } else {
            String::new()
        };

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
        out.push_str(&error_helper_block);
        out.push_str(&data_types_block);
        out.push_str(&holder_full);
        out.push_str(&composable_body);
        out
    }

    fn emit_data_types_block(&mut self) -> String {
        let mut out = String::new();
        for dt in &self.program.data_types {
            if !attrs_enabled_for_target(&dt.attrs, Target::Android) {
                continue;
            }
            if dt.members.is_empty() {
                let _ = writeln!(out, "private class {}()\n", dt.name);
                continue;
            }
            let _ = writeln!(out, "private class {}(", dt.name);
            for m in &dt.members {
                self.track_type_import(&m.ty);
                let kt_ty = m.ty.kotlin_type_with_dims(m.array_bounds.len());
                let def_val = if m.array_bounds.is_empty() {
                    kotlin_default_value(&m.ty)
                } else {
                    kotlin_array_default_value(&m.ty, &m.array_bounds)
                };
                let _ = writeln!(out, "    var {}: {kt_ty} = {def_val},", m.name);
            }
            let _ = writeln!(out, ")\n");
        }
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

    pub(super) fn track_type_import(&mut self, ty: &TypeName) {
        if let TypeName::Custom(name) = ty {
            if is_stdlib_class(name) {
                self.imports.stdlib = true;
            }
        }
    }
}

pub(super) fn collect_static_locals<'a>(
    stmts: &'a [Stmt],
    out: &mut Vec<(&'a str, &'a TypeName, &'a [u32], &'a Option<crate::ast::Expr>)>,
) {
    for stmt in stmts {
        match stmt {
            Stmt::LocalVar {
                name,
                ty,
                is_static: true,
                array_bounds,
                init,
                ..
            } => {
                out.push((name.as_str(), ty, array_bounds.as_slice(), init));
            }
            Stmt::IfTrue { body, .. }
            | Stmt::CountLoop { body, .. }
            | Stmt::While { body, .. } => collect_static_locals(body, out),
            Stmt::IfElse {
                then_body,
                else_body,
                ..
            } => {
                collect_static_locals(then_body, out);
                collect_static_locals(else_body, out);
            }
            Stmt::TryCatch {
                try_body,
                catch_body,
                ..
            } => {
                collect_static_locals(try_body, out);
                collect_static_locals(catch_body, out);
            }
            _ => {}
        }
    }
}

fn emit_kotlin_error_helper() -> String {
    "\
private class E错误信息(
    val 代码: Int = -1,
    val 信息: String = \"\",
    val 来源: String = \"\",
    val 调用栈: String = \"\",
) : RuntimeException(信息) {
    fun 是否出错(): Boolean = 代码 != 0 || 信息.isNotEmpty()
    fun 到文本(): String = if (代码 != 0) \"[$代码] $信息\" else 信息

    companion object {
        fun 从异常(err: Throwable): E错误信息 = when (err) {
            is E错误信息 -> err
            else -> E错误信息(
                代码 = -1,
                信息 = err.message ?: err.toString(),
                来源 = err::class.simpleName ?: \"RuntimeException\",
                调用栈 = err.stackTraceToString(),
            )
        }
    }
}

"
    .to_string()
}
