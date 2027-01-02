//! Readable AST tree dump formatting (used by `openeasy-mobilec ast`).

use std::fmt::Write as _;

use super::{Attribute, Expr, Program, Stmt, UiNode};

impl Program {
    /// Render a readable tree dump of the parsed AST (used by `openeasy-mobilec ast`).
    pub fn format_ast(&self) -> String {
        let mut out = String::new();
        let _ = writeln!(
            out,
            "Program(version={:?}, app={:?}, package={:?})",
            self.version, self.app_name, self.package_name
        );
        if !self.assemblies.is_empty() {
            let _ = writeln!(out, "  Assemblies ({}):", self.assemblies.len());
            for a in &self.assemblies {
                let kind = if a.is_class { ".类" } else { ".程序集" };
                let attrs = format_attrs_inline(&a.attrs);
                let _ = writeln!(out, "    {kind} {}{attrs}", a.name);
            }
        }
        if !self.imports.is_empty() {
            let _ = writeln!(out, "  Imports: [{}]", self.imports.join(", "));
        }
        if !self.external_bindings.is_empty() {
            let _ = writeln!(out, "  ExternalBindings ({}):", self.external_bindings.len());
            for eb in &self.external_bindings {
                let _ = writeln!(out, "    .引用外部库 {}, {:?}", eb.alias, eb.manifest_path);
            }
        }
        if !self.data_types.is_empty() {
            let _ = writeln!(out, "  DataTypes ({}):", self.data_types.len());
            for dt in &self.data_types {
                let attrs = format_attrs_inline(&dt.attrs);
                let _ = writeln!(out, "    .数据类型 {}{attrs}", dt.name);
                for m in &dt.members {
                    let m_attrs = format_attrs_inline(&m.attrs);
                    let _ = writeln!(
                        out,
                        "      .成员 {}: {}{m_attrs}",
                        m.name,
                        m.ty.zh_name()
                    );
                }
            }
        }
        if !self.constants.is_empty() {
            let _ = writeln!(out, "  Constants ({}):", self.constants.len());
            for c in &self.constants {
                let _ = writeln!(out, "    .常量 {} = {}", c.name, c.value.format_inline());
            }
        }
        if !self.globals.is_empty() {
            let _ = writeln!(out, "  Globals ({}):", self.globals.len());
            for g in &self.globals {
                let attrs = format_attrs_inline(&g.attrs);
                let _ = writeln!(out, "    .全局变量 {}: {}{attrs}", g.name, g.ty.zh_name());
            }
        }
        if !self.assembly_vars.is_empty() {
            let _ = writeln!(out, "  AssemblyVars ({}):", self.assembly_vars.len());
            for v in &self.assembly_vars {
                let attrs = format_attrs_inline(&v.attrs);
                let _ = writeln!(
                    out,
                    "    .程序集变量 {}: {}{attrs}",
                    v.name,
                    v.ty.zh_name()
                );
            }
        }
        if !self.states.is_empty() {
            let _ = writeln!(out, "  States ({}):", self.states.len());
            for s in &self.states {
                let _ = writeln!(
                    out,
                    "    @状态 {}: {} = {}",
                    s.name,
                    s.ty.zh_name(),
                    s.init.format_inline()
                );
            }
        }
        if !self.subroutines.is_empty() {
            let _ = writeln!(out, "  Subroutines ({}):", self.subroutines.len());
            for sub in &self.subroutines {
                let params: Vec<String> = sub
                    .params
                    .iter()
                    .map(|p| format!("{}: {}", p.name, p.ty.zh_name()))
                    .collect();
                let ret = sub
                    .return_type
                    .as_ref()
                    .map(|t| format!(" -> {}", t.zh_name()))
                    .unwrap_or_default();
                let attrs = format_attrs_inline(&sub.attrs);
                let _ = writeln!(
                    out,
                    "    .子程序 {}({}){ret}{attrs}",
                    sub.name,
                    params.join(", ")
                );
                for stmt in &sub.body {
                    stmt.format_tree(&mut out, 3);
                }
            }
        }
        if !self.pages.is_empty() {
            let _ = writeln!(out, "  Pages ({}):", self.pages.len());
            for page in &self.pages {
                let _ = writeln!(out, "    @页面 {}", page.name);
                for child in &page.children {
                    child.format_tree(&mut out, 3);
                }
            }
        }
        out
    }
}

fn format_attrs_inline(attrs: &[Attribute]) -> String {
    if attrs.is_empty() {
        return String::new();
    }
    let items: Vec<String> = attrs
        .iter()
        .map(|a| match &a.value {
            Some(v) => format!("@{}={v}", a.name),
            None => format!("@{}", a.name),
        })
        .collect();
    format!(" [{}]", items.join(", "))
}

fn format_target_chain(target: &str, fields: &[String]) -> String {
    if fields.is_empty() {
        target.to_string()
    } else {
        format!("{target}.{}", fields.join("."))
    }
}

impl Stmt {
    pub(super) fn format_tree(&self, out: &mut String, depth: usize) {
        let indent = "  ".repeat(depth);
        match self {
            Stmt::LocalVar {
                name,
                ty,
                is_static,
                array_bounds,
                init,
                ..
            } => {
                let static_tag = if *is_static { " [静态]" } else { "" };
                let arr_tag = if array_bounds.is_empty() {
                    String::new()
                } else {
                    format!(" [dims={array_bounds:?}]")
                };
                if let Some(expr) = init {
                    let _ = writeln!(
                        out,
                        "{indent}LocalVar({name}: {}{static_tag}{arr_tag} = {})",
                        ty.zh_name(),
                        expr.format_inline()
                    );
                } else {
                    let _ = writeln!(
                        out,
                        "{indent}LocalVar({name}: {}{static_tag}{arr_tag})",
                        ty.zh_name()
                    );
                }
            }
            Stmt::Assign {
                target,
                fields,
                value,
                ..
            } => {
                let lhs = format_target_chain(target, fields);
                let _ = writeln!(out, "{indent}Assign({lhs} = {})", value.format_inline());
            }
            Stmt::CompoundAssign {
                target,
                fields,
                op,
                value,
                ..
            } => {
                let lhs = format_target_chain(target, fields);
                let _ = writeln!(
                    out,
                    "{indent}CompoundAssign({lhs} {} {})",
                    op.symbol(),
                    value.format_inline()
                );
            }
            Stmt::IfTrue { cond, body, .. } => {
                let _ = writeln!(out, "{indent}IfTrue ({})", cond.format_inline());
                for s in body {
                    s.format_tree(out, depth + 1);
                }
            }
            Stmt::IfElse {
                cond,
                then_body,
                else_body,
                ..
            } => {
                let _ = writeln!(out, "{indent}If ({})", cond.format_inline());
                for s in then_body {
                    s.format_tree(out, depth + 1);
                }
                let mut cur_else = else_body.as_slice();
                while cur_else.len() == 1 {
                    if let Stmt::IfElse {
                        cond: e_cond,
                        then_body: e_then,
                        else_body: e_else,
                        ..
                    } = &cur_else[0]
                    {
                        let _ = writeln!(out, "{indent}ElseIf ({})", e_cond.format_inline());
                        for s in e_then {
                            s.format_tree(out, depth + 1);
                        }
                        cur_else = e_else.as_slice();
                    } else {
                        break;
                    }
                }
                if !cur_else.is_empty() {
                    let _ = writeln!(out, "{indent}Else");
                    for s in cur_else {
                        s.format_tree(out, depth + 1);
                    }
                }
            }
            Stmt::CountLoop {
                count, var, body, ..
            } => {
                let var_label = var.as_deref().unwrap_or("_");
                let _ = writeln!(
                    out,
                    "{indent}CountLoop(count={}, var={var_label})",
                    count.format_inline()
                );
                for s in body {
                    s.format_tree(out, depth + 1);
                }
            }
            Stmt::While { cond, body, .. } => {
                let _ = writeln!(out, "{indent}While ({})", cond.format_inline());
                for s in body {
                    s.format_tree(out, depth + 1);
                }
            }
            Stmt::TryCatch {
                try_body,
                catch_var,
                catch_body,
                ..
            } => {
                let _ = writeln!(out, "{indent}Try");
                for s in try_body {
                    s.format_tree(out, depth + 1);
                }
                let var_label = catch_var.as_deref().unwrap_or("_");
                let _ = writeln!(out, "{indent}Catch ({var_label})");
                for s in catch_body {
                    s.format_tree(out, depth + 1);
                }
            }
            Stmt::ReturnError { message, code, .. } => match code {
                Some(c) => {
                    let _ = writeln!(
                        out,
                        "{indent}ReturnError({}, {})",
                        message.format_inline(),
                        c.format_inline()
                    );
                }
                None => {
                    let _ = writeln!(out, "{indent}ReturnError({})", message.format_inline());
                }
            },
            Stmt::Break(_) => {
                let _ = writeln!(out, "{indent}Break");
            }
            Stmt::Continue(_) => {
                let _ = writeln!(out, "{indent}Continue");
            }
            Stmt::Return { value, .. } => {
                if let Some(expr) = value {
                    let _ = writeln!(out, "{indent}Return({})", expr.format_inline());
                } else {
                    let _ = writeln!(out, "{indent}Return()");
                }
            }
            Stmt::ExprStmt { expr, .. } => {
                let _ = writeln!(out, "{indent}Expr({})", expr.format_inline());
            }
        }
    }
}

impl Expr {
    pub fn format_inline(&self) -> String {
        match self {
            Expr::IntLit(v, _) => v.to_string(),
            Expr::FloatLit(_, lex, _) => lex.clone(),
            Expr::StringLit(s, _) => format!("{s:?}"),
            Expr::BoolLit(b, _) => if *b { "真" } else { "假" }.to_string(),
            Expr::ListLit(items, _) => {
                let rendered: Vec<String> = items.iter().map(Expr::format_inline).collect();
                format!("[{}]", rendered.join(", "))
            }
            Expr::Ident(name, _) => name.clone(),
            Expr::Unary { op, expr, .. } => format!("({}{})", op.symbol(), expr.format_inline()),
            Expr::Binary {
                op, left, right, ..
            } => format!(
                "({} {} {})",
                left.format_inline(),
                op.symbol(),
                right.format_inline()
            ),
            Expr::FieldAccess { target, field, .. } => {
                format!("{}.{}", target.format_inline(), field)
            }
            Expr::Call { callee, args, .. } => {
                let rendered: Vec<String> = args.iter().map(Expr::format_inline).collect();
                format!("{}({})", callee.format_inline(), rendered.join(", "))
            }
        }
    }
}

impl UiNode {
    pub(super) fn format_tree(&self, out: &mut String, depth: usize) {
        let indent = "  ".repeat(depth);
        let props: Vec<String> = self
            .props
            .iter()
            .map(|p| format!("{}={}", p.name, p.value.format_inline()))
            .collect();
        let _ = writeln!(out, "{indent}{}({})", self.widget, props.join(", "));
        for child in &self.children {
            child.format_tree(out, depth + 1);
        }
    }
}
