//! Static semantic checker, declaration/attribute validator, and cross-platform target verifier.

mod flow;
pub mod spec;

pub use spec::{CommandSpec, CoreSpec};

use std::collections::{HashMap, HashSet};

use crate::ast::{
    attrs_enabled_for_target, is_builtin_or_runtime_type_name, Attribute, Expr, Program, TypeName,
};
use crate::ebind::ExternalBindings;
use crate::preprocess::eval_condition;
use crate::span::{Diagnostic, Span, Target};

/// Run static semantic & cross-platform checks on a parsed [`Program`] for a concrete [`Target`].
pub fn check_program(program: &Program, target: Target, spec: &CoreSpec) -> Vec<Diagnostic> {
    let empty_bindings = ExternalBindings::new();
    check_program_with_bindings(program, target, spec, &empty_bindings)
}

/// Run static semantic, cross-platform, and external AAR/HAR binding checks on a parsed [`Program`].
pub fn check_program_with_bindings(
    program: &Program,
    target: Target,
    spec: &CoreSpec,
    bindings: &ExternalBindings,
) -> Vec<Diagnostic> {
    let mut checker = Checker {
        program,
        target,
        spec,
        bindings,
        known_custom_types: HashSet::new(),
        data_type_members: HashMap::new(),
        state_names: HashSet::new(),
        const_names: HashSet::new(),
        module_var_types: HashMap::new(),
        sub_names: HashSet::new(),
        fallible_subs: HashSet::new(),
        page_names: HashSet::new(),
        diagnostics: Vec::new(),
    };
    checker.run();
    checker.diagnostics
}

pub fn is_builtin_conversion(name: &str) -> bool {
    matches!(name, "到文本" | "到整数" | "到小数" | "到双精度" | "取反")
}

pub fn is_callback_prop(name: &str) -> bool {
    matches!(
        name,
        "点击"
            | "刷新回调"
            | "确认回调"
            | "取消回调"
            | "关闭回调"
            | "切换回调"
            | "变更回调"
            | "左点击"
            | "右点击"
    )
}

pub(super) struct Checker<'a> {
    pub(super) program: &'a Program,
    pub(super) target: Target,
    pub(super) spec: &'a CoreSpec,
    pub(super) bindings: &'a ExternalBindings,
    pub(super) known_custom_types: HashSet<String>,
    pub(super) data_type_members: HashMap<String, HashMap<String, TypeName>>,
    pub(super) state_names: HashSet<String>,
    pub(super) const_names: HashSet<String>,
    pub(super) module_var_types: HashMap<String, TypeName>,
    pub(super) sub_names: HashSet<String>,
    pub(super) fallible_subs: HashSet<String>,
    pub(super) page_names: HashSet<String>,
    pub(super) diagnostics: Vec<Diagnostic>,
}

impl<'a> Checker<'a> {
    pub(super) fn tag_diagnostics_from(&mut self, start_idx: usize, source_file: &Option<String>) {
        if let Some(ref file) = source_file {
            for diag in &mut self.diagnostics[start_idx..] {
                if diag.file.is_none() {
                    diag.file = Some(file.clone());
                }
            }
        }
    }

    pub(super) fn validate_attrs(&mut self, attrs: &[Attribute]) {
        for attr in attrs {
            if attr.name == "启用条件" {
                match attr.value.as_deref().map(str::trim) {
                    None | Some("") => {
                        self.diagnostics.push(
                            Diagnostic::error("属性 '启用条件' 缺少条件表达式", Some(attr.span))
                                .with_code("E1018"),
                        );
                    }
                    Some(cond) => {
                        if let Err(err) = eval_condition(cond, self.target) {
                            self.diagnostics.push(
                                Diagnostic::error(
                                    format!("属性 '启用条件' 条件表达式无效: {err}"),
                                    Some(attr.span),
                                )
                                .with_code("E1018"),
                            );
                        }
                    }
                }
            } else if matches!(
                attr.name.as_str(),
                "状态" | "异步" | "可错误" | "忽略JSON" | "空值省略" | "必填" | "只读"
            ) {
                if attr.bool_enabled().is_none() {
                    self.diagnostics.push(Diagnostic::error(
                        format!(
                            "布尔属性 '{}' 的值无效（期望 真 / 假 或省略属性值）",
                            attr.name
                        ),
                        Some(attr.span),
                    ));
                }
            } else if attr.name == "对齐长度" {
                let valid = attr
                    .value
                    .as_deref()
                    .and_then(|v| v.trim().parse::<u32>().ok())
                    .is_some_and(|n| matches!(n, 1 | 2 | 4 | 8 | 16));
                if !valid {
                    self.diagnostics.push(Diagnostic::error(
                        "属性 '对齐长度' 的值必须是 1、2、4、8 或 16",
                        Some(attr.span),
                    ));
                }
            }
        }
    }

    pub(super) fn validate_type_name(&mut self, ty: &TypeName, span: Span) {
        if let TypeName::Custom(ref name) = ty {
            if !is_builtin_or_runtime_type_name(name) && !self.known_custom_types.contains(name) {
                self.diagnostics.push(
                    Diagnostic::error(format!("未知的数据类型 '{name}'"), Some(span))
                        .with_code("E2001"),
                );
            }
        }
    }

    fn run(&mut self) {
        for page in &self.program.pages {
            self.page_names.insert(page.name.clone());
        }

        // Pre-register external binding aliases and exported class names as valid custom types.
        for b in self.bindings.iter() {
            self.known_custom_types.insert(b.alias.clone());
            for cls in &b.classes {
                self.known_custom_types.insert(cls.simple_name.clone());
                self.known_custom_types.insert(cls.name.clone());
            }
        }

        // 0. Validate `.程序集` / `.类` module headers.
        for asm in &self.program.assemblies {
            let start_idx = self.diagnostics.len();
            self.validate_attrs(&asm.attrs);
            if asm.is_class && attrs_enabled_for_target(&asm.attrs, self.target) {
                self.known_custom_types.insert(asm.name.clone());
            }
            self.tag_diagnostics_from(start_idx, &asm.source_file);
        }

        // 1. Validate `.数据类型` declarations & member uniqueness (`E2003`, `E2004`).
        let mut seen_data_types = HashSet::new();
        for dt in &self.program.data_types {
            let start_idx = self.diagnostics.len();
            self.validate_attrs(&dt.attrs);
            let active = attrs_enabled_for_target(&dt.attrs, self.target);
            if active && !seen_data_types.insert(dt.name.clone()) {
                self.diagnostics.push(
                    Diagnostic::error(format!("重复定义的数据类型 '{}'", dt.name), Some(dt.span))
                        .with_code("E2003"),
                );
            } else {
                self.known_custom_types.insert(dt.name.clone());
            }

            let mut members_map = HashMap::new();
            for m in &dt.members {
                self.validate_attrs(&m.attrs);
                if members_map.contains_key(&m.name) {
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!("数据类型 '{}' 中重复定义成员 '{}'", dt.name, m.name),
                            Some(m.span),
                        )
                        .with_code("E2004"),
                    );
                } else {
                    members_map.insert(m.name.clone(), m.ty.clone());
                }
            }
            if active {
                self.data_type_members
                    .entry(dt.name.clone())
                    .or_insert(members_map);
            }
            self.tag_diagnostics_from(start_idx, &dt.source_file);
        }

        // Second pass over `.数据类型` members so forward type references resolve cleanly (`E2001`).
        for dt in &self.program.data_types {
            let start_idx = self.diagnostics.len();
            for m in &dt.members {
                self.validate_type_name(&m.ty, m.span);
            }
            self.tag_diagnostics_from(start_idx, &dt.source_file);
        }

        // 2. Check platform support for `nativeEdkDelegated` libraries in `.引用支持库`.
        for lib in &self.program.imports {
            if let Some(platforms) = self.spec.native_edk_platforms(lib) {
                if !platforms.is_empty() && !platforms.contains(&self.target) {
                    let supported: Vec<&str> = platforms.iter().map(|t| t.display_name()).collect();
                    let guard_kw = platforms.first().map(|t| t.zh_keyword()).unwrap_or("安卓");
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "原生支持库 '{lib}' 仅支持 {} 平台，不能用于当前目标平台 {}",
                                supported.join("/"),
                                self.target.display_name()
                            ),
                            None,
                        )
                        .with_hint(format!(
                            "请将 '.引用支持库 {lib}' 放入 '.条件判断开始 ({guard_kw}) ... .条件判断结束' 或 '#如果 平台 ＝ {guard_kw} ... #结束如果' 条件编译块中"
                        )),
                    );
                }
            }
        }

        // 3. Validate `@状态`, `.常量`, `.全局变量`, and `.程序集变量` declarations.
        for state in &self.program.states {
            let start_idx = self.diagnostics.len();
            self.validate_attrs(&state.attrs);
            self.validate_type_name(&state.ty, state.span);
            if attrs_enabled_for_target(&state.attrs, self.target) {
                if !self.state_names.insert(state.name.clone())
                    || self.module_var_types.contains_key(&state.name)
                {
                    self.diagnostics.push(Diagnostic::error(
                        format!("重复定义的状态变量 '{}'", state.name),
                        Some(state.span),
                    ));
                } else {
                    self.module_var_types
                        .insert(state.name.clone(), state.ty.clone());
                }
            }
            self.tag_diagnostics_from(start_idx, &state.source_file);
        }

        for c in &self.program.constants {
            let start_idx = self.diagnostics.len();
            self.validate_attrs(&c.attrs);
            if attrs_enabled_for_target(&c.attrs, self.target) {
                if !self.const_names.insert(c.name.clone())
                    || self.module_var_types.contains_key(&c.name)
                {
                    self.diagnostics.push(Diagnostic::error(
                        format!("重复定义的常量或模块级标识符 '{}'", c.name),
                        Some(c.span),
                    ));
                } else {
                    self.module_var_types
                        .insert(c.name.clone(), infer_const_type(&c.value));
                }
            }
            self.tag_diagnostics_from(start_idx, &c.source_file);
        }

        for var in self.program.globals.iter().chain(self.program.assembly_vars.iter()) {
            let start_idx = self.diagnostics.len();
            self.validate_attrs(&var.attrs);
            self.validate_type_name(&var.ty, var.span);
            if attrs_enabled_for_target(&var.attrs, self.target) {
                if self.module_var_types.contains_key(&var.name) {
                    self.diagnostics.push(Diagnostic::error(
                        format!("重复定义的全局/程序集变量 '{}'", var.name),
                        Some(var.span),
                    ));
                } else {
                    if var.is_reactive_state() {
                        self.state_names.insert(var.name.clone());
                    }
                    self.module_var_types
                        .insert(var.name.clone(), var.ty.clone());
                }
            }
            self.tag_diagnostics_from(start_idx, &var.source_file);
        }

        // 4. Pre-index `.子程序` headers, attributes, parameter types, and `@可错误` status.
        for sub in &self.program.subroutines {
            let start_idx = self.diagnostics.len();
            self.validate_attrs(&sub.attrs);
            if let Some(ref ret_ty) = sub.return_type {
                self.validate_type_name(ret_ty, sub.span);
            }
            for param in &sub.params {
                self.validate_attrs(&param.attrs);
                self.validate_type_name(&param.ty, param.span);
            }
            if attrs_enabled_for_target(&sub.attrs, self.target) {
                if !self.sub_names.insert(sub.name.clone()) {
                    self.diagnostics.push(Diagnostic::error(
                        format!("重复定义的子程序 '{}'", sub.name),
                        Some(sub.span),
                    ));
                }
                if self.state_names.contains(&sub.name) {
                    self.diagnostics.push(Diagnostic::error(
                        format!("子程序 '{}' 与已声明的 @状态 重名", sub.name),
                        Some(sub.span),
                    ));
                } else if self.module_var_types.contains_key(&sub.name) {
                    self.diagnostics.push(Diagnostic::error(
                        format!("子程序 '{}' 与已声明的变量或常量重名", sub.name),
                        Some(sub.span),
                    ));
                }
                if sub.is_fallible() {
                    self.fallible_subs.insert(sub.name.clone());
                }
            }
            self.tag_diagnostics_from(start_idx, &sub.source_file);
        }

        // 5. Check active `@状态`, `.常量`, and `.全局变量` / `.程序集变量` initializers.
        let empty_locals = HashMap::new();
        for state in &self.program.states {
            if !attrs_enabled_for_target(&state.attrs, self.target) {
                continue;
            }
            let start_idx = self.diagnostics.len();
            self.check_expr(&state.init, &empty_locals, false);
            self.tag_diagnostics_from(start_idx, &state.source_file);
        }
        for c in &self.program.constants {
            if !attrs_enabled_for_target(&c.attrs, self.target) {
                continue;
            }
            let start_idx = self.diagnostics.len();
            self.check_expr(&c.value, &empty_locals, false);
            self.tag_diagnostics_from(start_idx, &c.source_file);
        }
        for var in self.program.globals.iter().chain(self.program.assembly_vars.iter()) {
            if !attrs_enabled_for_target(&var.attrs, self.target) {
                continue;
            }
            if let Some(ref init) = var.init {
                let start_idx = self.diagnostics.len();
                self.check_expr(init, &empty_locals, false);
                self.tag_diagnostics_from(start_idx, &var.source_file);
            }
        }

        // 6. Check each active `.子程序` body.
        for sub in &self.program.subroutines {
            if !attrs_enabled_for_target(&sub.attrs, self.target) {
                continue;
            }
            let start_idx = self.diagnostics.len();
            let mut local_types: HashMap<String, TypeName> = HashMap::new();
            for param in &sub.params {
                if local_types.contains_key(&param.name) {
                    self.diagnostics.push(Diagnostic::error(
                        format!("子程序 '{}' 中重复定义参数 '{}'", sub.name, param.name),
                        Some(param.span),
                    ));
                } else {
                    local_types.insert(param.name.clone(), param.ty.clone());
                }
            }
            let mut readonly_locals = HashSet::new();
            self.check_stmts(
                &sub.name,
                &sub.body,
                &mut local_types,
                &mut readonly_locals,
                0,
                sub.is_fallible(),
            );
            self.tag_diagnostics_from(start_idx, &sub.source_file);
        }

        // 7. Check `@页面` / `*.ui.ez` declarations and declarative UI trees.
        let mut seen_pages = HashSet::new();
        let empty_ui_locals = HashMap::new();
        for page in &self.program.pages {
            let start_idx = self.diagnostics.len();
            if !seen_pages.insert(page.name.clone()) {
                self.diagnostics.push(Diagnostic::error(
                    format!("重复定义的页面 '{}'", page.name),
                    Some(page.span),
                ));
            }
            for child in &page.children {
                self.check_ui_node(child, &empty_ui_locals);
            }
            self.tag_diagnostics_from(start_idx, &page.source_file);
        }
    }
}

fn infer_const_type(expr: &Expr) -> TypeName {
    match expr {
        Expr::IntLit(..) => TypeName::Int,
        Expr::FloatLit(..) => TypeName::Double,
        Expr::BoolLit(..) => TypeName::Bool,
        Expr::StringLit(..) => TypeName::String,
        Expr::Unary { expr: inner, .. } => infer_const_type(inner),
        _ => TypeName::String,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;
    use crate::lexer::tokenize;
    use crate::parser::parse;
    use crate::preprocess::preprocess;

    #[test]
    fn loads_real_mobile_core_json_and_rejects_android_only_on_harmony() {
        let spec_path = Path::new(env!("CARGO_MANIFEST_DIR")).join("../spec/mobile_core.json");
        let spec = CoreSpec::load_from_file(&spec_path).expect("load mobile_core.json");
        assert!(spec.commands.len() >= 60);

        let src = "\
.版本 2
.移动程序 测试应用, com.openeasy.test
@状态 摘要, 文本型, “”
.子程序 计算摘要
    摘要 ＝ 取MD5 (“hello”)
";
        let pp_h = preprocess(src, Target::Harmony).expect("pp harmony");
        let prog_h = parse(&tokenize(&pp_h).expect("lex")).expect("parse");
        let errs = check_program(&prog_h, Target::Harmony, &spec);
        assert_eq!(errs.len(), 1);
        assert!(errs[0].message.contains("取MD5"));
        assert!(errs[0].message.contains("Android"));

        let pp_a = preprocess(src, Target::Android).expect("pp android");
        let prog_a = parse(&tokenize(&pp_a).expect("lex")).expect("parse");
        let errs_a = check_program(&prog_a, Target::Android, &spec);
        assert!(errs_a.is_empty());
    }

    #[test]
    fn rejects_unknown_widget_and_duplicate_state() {
        let spec = CoreSpec::builtin_fallback();
        let src = "\
.版本 2
@状态 计数, 整数型, 0
@状态 计数, 整数型, 1
@页面 主页面
    神秘未知组件 (文字 ＝ “hi”)
@结束页面
";
        let prog = parse(&tokenize(src).expect("lex")).expect("parse");
        let errs = check_program(&prog, Target::Android, &spec);
        assert_eq!(errs.len(), 2);
        assert!(errs[0].message.contains("重复定义的状态变量"));
        assert!(errs[1].message.contains("未知的声明式界面组件"));
    }

    #[test]
    fn checks_unknown_types_duplicate_datatypes_and_fallible_rules() {
        let spec = CoreSpec::builtin_fallback();
        let bad_type = ".版本 2\n.全局变量 坏变量, 未定义类型\n";
        let prog = parse(&tokenize(bad_type).expect("lex")).expect("parse");
        let errs = check_program(&prog, Target::Android, &spec);
        assert_eq!(errs.len(), 1);
        assert_eq!(errs[0].code.as_deref(), Some("E2001"));

        let bad_err = "\
.版本 2
.子程序 普通函数
    返回错误 (“禁止”, 400)
";
        let prog2 = parse(&tokenize(bad_err).expect("lex")).expect("parse");
        let errs2 = check_program(&prog2, Target::Android, &spec);
        assert_eq!(errs2.len(), 1);
        assert!(errs2[0].message.contains("返回错误"));
    }
}
