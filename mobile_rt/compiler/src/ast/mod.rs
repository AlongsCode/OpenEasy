//! Typed Abstract Syntax Tree (AST) for unified Easy (`*.ez`, `*.ui.ez`, and legacy `.e.txt`) mobile programs.

mod format;
mod types;

pub use types::*;

use std::path::PathBuf;

use crate::preprocess::eval_condition;
use crate::span::{Span, Target};

/// Top-level compiled Easy mobile program.
#[derive(Debug, Clone)]
pub struct Program {
    pub version: Option<i64>,
    pub app_name: String,
    pub package_name: String,
    pub has_explicit_app_name: bool,
    pub has_explicit_package_name: bool,
    pub assembly_name: Option<String>,
    pub assemblies: Vec<AssemblyDecl>,
    pub imports: Vec<String>,
    pub external_bindings: Vec<ExternalBindingDecl>,
    pub globals: Vec<VarDecl>,
    pub assembly_vars: Vec<VarDecl>,
    pub constants: Vec<ConstDecl>,
    pub data_types: Vec<DataTypeDecl>,
    pub states: Vec<StateDecl>,
    pub subroutines: Vec<Subroutine>,
    pub pages: Vec<PageDecl>,
}

/// Standard `.程序集` or `.类` module header declaration.
#[derive(Debug, Clone)]
pub struct AssemblyDecl {
    pub name: String,
    pub is_class: bool,
    pub base_class: Option<String>,
    pub is_public: bool,
    pub attrs: Vec<Attribute>,
    pub span: Span,
    pub source_file: Option<String>,
}

/// General `.属性` / `@属性` metadata attached to a declaration.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Attribute {
    /// Canonical normalized attribute name without leading `@` (e.g. `启用条件`, `状态`, `异步`, `可错误`).
    pub name: String,
    pub value: Option<String>,
    pub span: Span,
}

impl Attribute {
    /// Interpret a boolean attribute value (`None` / `""` / `"真"` / `"true"` / `"1"` -> `Some(true)`,
    /// `"假"` / `"false"` / `"0"` -> `Some(false)`, anything else -> `None`).
    pub fn bool_enabled(&self) -> Option<bool> {
        match self.value.as_deref().map(str::trim) {
            None | Some("") => Some(true),
            Some(v) if v == "真" || v.eq_ignore_ascii_case("true") || v == "1" => Some(true),
            Some(v) if v == "假" || v.eq_ignore_ascii_case("false") || v == "0" => Some(false),
            Some(_) => None,
        }
    }
}

/// Normalize an attribute name (stripping optional leading `@` and mapping aliases to canonical Chinese names).
pub fn normalize_attr_name(raw: &str) -> String {
    let trimmed = raw.trim().trim_start_matches('@').trim();
    if trimmed.eq_ignore_ascii_case("cfg") || trimmed == "启用条件" || trimmed == "条件" {
        return "启用条件".to_string();
    }
    if trimmed.eq_ignore_ascii_case("state") || trimmed == "状态" {
        return "状态".to_string();
    }
    if trimmed.eq_ignore_ascii_case("async") || trimmed == "异步" {
        return "异步".to_string();
    }
    if trimmed.eq_ignore_ascii_case("fallible") || trimmed == "可错误" {
        return "可错误".to_string();
    }
    if trimmed.eq_ignore_ascii_case("pack") || trimmed == "对齐长度" {
        return "对齐长度".to_string();
    }
    if trimmed.eq_ignore_ascii_case("package") || trimmed == "易包" {
        return "易包".to_string();
    }
    if trimmed.eq_ignore_ascii_case("json_name") || trimmed == "JSON名" {
        return "JSON名".to_string();
    }
    if trimmed.eq_ignore_ascii_case("json_ignore") || trimmed == "忽略JSON" {
        return "忽略JSON".to_string();
    }
    if trimmed.eq_ignore_ascii_case("json_omitempty") || trimmed == "空值省略" {
        return "空值省略".to_string();
    }
    if trimmed.eq_ignore_ascii_case("required") || trimmed == "必填" {
        return "必填".to_string();
    }
    if trimmed.eq_ignore_ascii_case("readonly") || trimmed == "只读" {
        return "只读".to_string();
    }
    if trimmed.eq_ignore_ascii_case("range") || trimmed == "范围" {
        return "范围".to_string();
    }
    if trimmed.eq_ignore_ascii_case("timeout") || trimmed == "超时" {
        return "超时".to_string();
    }
    if trimmed.eq_ignore_ascii_case("interval")
        || trimmed.eq_ignore_ascii_case("scheduled")
        || trimmed == "定时执行"
    {
        return "定时执行".to_string();
    }
    if trimmed.eq_ignore_ascii_case("boundary_encoding")
        || trimmed.eq_ignore_ascii_case("encoding")
        || trimmed == "边界编码"
        || trimmed == "编码"
    {
        return "边界编码".to_string();
    }
    if trimmed.eq_ignore_ascii_case("deprecated") || trimmed == "废弃" {
        return "废弃".to_string();
    }
    trimmed.to_string()
}

/// Evaluate all `启用条件` attributes attached to a declaration for `target` (logical AND).
pub fn attrs_enabled_for_target(attrs: &[Attribute], target: Target) -> bool {
    for attr in attrs {
        if attr.name == "启用条件" {
            let Some(ref cond) = attr.value else {
                return false;
            };
            match eval_condition(cond, target) {
                Ok(true) => {}
                Ok(false) | Err(_) => return false,
            }
        }
    }
    true
}

/// Standard `.全局变量` or `.程序集变量` variable declaration.
#[derive(Debug, Clone)]
pub struct VarDecl {
    pub name: String,
    pub ty: TypeName,
    pub is_public: bool,
    pub array_bounds: Vec<u32>,
    pub init: Option<Expr>,
    pub attrs: Vec<Attribute>,
    pub span: Span,
    pub source_file: Option<String>,
}

impl VarDecl {
    /// Returns true if `.属性 状态` / `@状态` is enabled on this variable declaration.
    pub fn is_reactive_state(&self) -> bool {
        let mut enabled = false;
        for attr in &self.attrs {
            if attr.name == "状态" {
                enabled = attr.bool_enabled().unwrap_or(true);
            }
        }
        enabled
    }
}

/// Standard `.常量` constant declaration.
#[derive(Debug, Clone)]
pub struct ConstDecl {
    pub name: String,
    pub value: Expr,
    pub is_public: bool,
    pub attrs: Vec<Attribute>,
    pub span: Span,
    pub source_file: Option<String>,
}

/// Standard `.数据类型` struct declaration.
#[derive(Debug, Clone)]
pub struct DataTypeDecl {
    pub name: String,
    pub is_public: bool,
    pub attrs: Vec<Attribute>,
    pub members: Vec<DataTypeMember>,
    pub span: Span,
    pub source_file: Option<String>,
}

/// Member field (`.成员`) inside a `.数据类型`.
#[derive(Debug, Clone)]
pub struct DataTypeMember {
    pub name: String,
    pub ty: TypeName,
    pub is_by_ref: bool,
    pub array_bounds: Vec<u32>,
    pub attrs: Vec<Attribute>,
    pub span: Span,
}

/// External AAR/HAR thin-binding directive (`.引用外部库 <别名>, “<manifest.ebind.json>”`).
#[derive(Debug, Clone)]
pub struct ExternalBindingDecl {
    pub alias: String,
    pub manifest_path: String,
    pub span: Span,
    pub source_file: Option<String>,
    pub base_dir: Option<PathBuf>,
}

impl Program {
    /// Whether the program declares a reactive `深色模式` state (via `@状态` or `.属性 状态`).
    pub fn has_dark_mode_state(&self) -> bool {
        self.states.iter().any(|s| s.name == "深色模式")
            || self
                .globals
                .iter()
                .chain(self.assembly_vars.iter())
                .any(|v| v.name == "深色模式" && v.is_reactive_state())
    }

    /// Whether the program defines an active `初始化` lifecycle subroutine for `target`.
    pub fn has_init_subroutine_for(&self, target: Target) -> bool {
        self.subroutines
            .iter()
            .any(|s| s.name == "初始化" && attrs_enabled_for_target(&s.attrs, target))
    }

    /// Whether the program defines an `初始化` lifecycle subroutine.
    pub fn has_init_subroutine(&self) -> bool {
        self.subroutines.iter().any(|s| s.name == "初始化")
    }

    /// Name of the initial entry page pushed onto the navigation stack.
    pub fn entry_page_name(&self) -> &str {
        self.pages
            .first()
            .map(|p| p.name.as_str())
            .unwrap_or("主页面")
    }

    /// Whether this program needs the reactive multi-page navigation stack.
    pub fn needs_navigation_stack(&self) -> bool {
        if self.pages.len() > 1 {
            return true;
        }
        if self.states.iter().any(|s| expr_uses_nav(&s.init)) {
            return true;
        }
        if self
            .globals
            .iter()
            .chain(self.assembly_vars.iter())
            .any(|v| v.init.as_ref().is_some_and(expr_uses_nav))
        {
            return true;
        }
        if self
            .subroutines
            .iter()
            .any(|sub| stmts_use_nav(&sub.body))
        {
            return true;
        }
        self.pages
            .iter()
            .any(|p| p.children.iter().any(ui_node_uses_nav))
    }

    /// Whether any active declaration or statement for `target` uses structured error handling
    /// (`@可错误`, `.尝试 ... .出错`, `返回错误`, or `错误信息`).
    pub fn uses_error_handling_for(&self, target: Target) -> bool {
        for dt in &self.data_types {
            if attrs_enabled_for_target(&dt.attrs, target)
                && dt.members.iter().any(|m| m.ty == TypeName::ErrorInfo)
            {
                return true;
            }
        }
        for v in self.globals.iter().chain(self.assembly_vars.iter()) {
            if attrs_enabled_for_target(&v.attrs, target) && v.ty == TypeName::ErrorInfo {
                return true;
            }
        }
        for s in &self.states {
            if attrs_enabled_for_target(&s.attrs, target) && s.ty == TypeName::ErrorInfo {
                return true;
            }
        }
        for sub in &self.subroutines {
            if !attrs_enabled_for_target(&sub.attrs, target) {
                continue;
            }
            if sub.is_fallible()
                || sub.return_type == Some(TypeName::ErrorInfo)
                || sub.params.iter().any(|p| p.ty == TypeName::ErrorInfo)
                || stmts_use_error_handling(&sub.body)
            {
                return true;
            }
        }
        false
    }

    /// Total count of `.属性` / `@属性` entries across all declarations in this [`Program`].
    pub fn total_attribute_count(&self) -> usize {
        let asm_attrs: usize = self.assemblies.iter().map(|a| a.attrs.len()).sum();
        let global_attrs: usize = self.globals.iter().map(|g| g.attrs.len()).sum();
        let asm_var_attrs: usize = self.assembly_vars.iter().map(|v| v.attrs.len()).sum();
        let const_attrs: usize = self.constants.iter().map(|c| c.attrs.len()).sum();
        let state_attrs: usize = self.states.iter().map(|s| s.attrs.len()).sum();
        let dt_attrs: usize = self
            .data_types
            .iter()
            .map(|dt| dt.attrs.len() + dt.members.iter().map(|m| m.attrs.len()).sum::<usize>())
            .sum();
        let sub_attrs: usize = self
            .subroutines
            .iter()
            .map(|sub| {
                sub.attrs.len()
                    + sub.params.iter().map(|p| p.attrs.len()).sum::<usize>()
                    + stmts_attr_count(&sub.body)
            })
            .sum();
        asm_attrs + global_attrs + asm_var_attrs + const_attrs + state_attrs + dt_attrs + sub_attrs
    }

    /// Find a declared subroutine by name.
    pub fn find_subroutine(&self, name: &str) -> Option<&Subroutine> {
        self.subroutines.iter().find(|s| s.name == name)
    }

    /// Find a declared state variable by name.
    pub fn find_state(&self, name: &str) -> Option<&StateDecl> {
        self.states.iter().find(|s| s.name == name)
    }

    /// Find a declared custom `.数据类型` by name.
    pub fn find_data_type(&self, name: &str) -> Option<&DataTypeDecl> {
        self.data_types.iter().find(|dt| dt.name == name)
    }
}

/// Reactive state declaration (`@状态 名称, 类型, 初值`).
#[derive(Debug, Clone)]
pub struct StateDecl {
    pub name: String,
    pub ty: TypeName,
    pub init: Expr,
    pub attrs: Vec<Attribute>,
    pub span: Span,
    pub source_file: Option<String>,
}

/// Subroutine declaration (`.子程序 名称 [, 返回类型] [, 公开] [, 备注]`).
#[derive(Debug, Clone)]
pub struct Subroutine {
    pub name: String,
    pub return_type: Option<TypeName>,
    pub is_public: bool,
    pub attrs: Vec<Attribute>,
    pub params: Vec<Param>,
    pub body: Vec<Stmt>,
    pub span: Span,
    pub source_file: Option<String>,
}

impl Subroutine {
    /// Whether `@异步` / `.属性 异步` is enabled on this subroutine.
    pub fn has_explicit_async_attr(&self) -> bool {
        let mut enabled = false;
        for attr in &self.attrs {
            if attr.name == "异步" {
                enabled = attr.bool_enabled().unwrap_or(true);
            }
        }
        enabled
    }

    /// Whether `@可错误` / `.属性 可错误` is enabled on this subroutine.
    pub fn is_fallible(&self) -> bool {
        let mut enabled = false;
        for attr in &self.attrs {
            if attr.name == "可错误" {
                enabled = attr.bool_enabled().unwrap_or(true);
            }
        }
        enabled
    }
}

/// Subroutine parameter (`.参数 名称, 类型 [, 参考 可空 数组] [, 备注]`).
#[derive(Debug, Clone)]
pub struct Param {
    pub name: String,
    pub ty: TypeName,
    pub is_by_ref: bool,
    pub is_nullable: bool,
    pub is_array: bool,
    pub attrs: Vec<Attribute>,
    pub span: Span,
}

/// Compound assignment operator (`+=`, `-=`, `*=`, `/=`, `%=`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CompoundOp {
    AddAssign,
    SubAssign,
    MulAssign,
    DivAssign,
    ModAssign,
}

impl CompoundOp {
    pub fn symbol(self) -> &'static str {
        match self {
            CompoundOp::AddAssign => "+=",
            CompoundOp::SubAssign => "-=",
            CompoundOp::MulAssign => "*=",
            CompoundOp::DivAssign => "/=",
            CompoundOp::ModAssign => "%=",
        }
    }

    pub fn bin_op(self) -> BinOp {
        match self {
            CompoundOp::AddAssign => BinOp::Add,
            CompoundOp::SubAssign => BinOp::Sub,
            CompoundOp::MulAssign => BinOp::Mul,
            CompoundOp::DivAssign => BinOp::Div,
            CompoundOp::ModAssign => BinOp::Mod,
        }
    }
}

/// Imperative statement inside a `.子程序`.
#[derive(Debug, Clone)]
pub enum Stmt {
    LocalVar {
        name: String,
        ty: TypeName,
        is_static: bool,
        array_bounds: Vec<u32>,
        init: Option<Expr>,
        attrs: Vec<Attribute>,
        span: Span,
    },
    Assign {
        target: String,
        fields: Vec<String>,
        value: Expr,
        span: Span,
    },
    CompoundAssign {
        target: String,
        fields: Vec<String>,
        op: CompoundOp,
        value: Expr,
        span: Span,
    },
    IfTrue {
        cond: Expr,
        body: Vec<Stmt>,
        span: Span,
    },
    IfElse {
        cond: Expr,
        then_body: Vec<Stmt>,
        else_body: Vec<Stmt>,
        span: Span,
    },
    CountLoop {
        count: Expr,
        var: Option<String>,
        body: Vec<Stmt>,
        span: Span,
    },
    While {
        cond: Expr,
        body: Vec<Stmt>,
        span: Span,
    },
    TryCatch {
        try_body: Vec<Stmt>,
        catch_var: Option<String>,
        catch_span: Span,
        catch_body: Vec<Stmt>,
        span: Span,
    },
    ReturnError {
        message: Expr,
        code: Option<Expr>,
        span: Span,
    },
    Break(Span),
    Continue(Span),
    Return {
        value: Option<Expr>,
        span: Span,
    },
    ExprStmt {
        expr: Expr,
        span: Span,
    },
}

/// Expression AST node.
#[derive(Debug, Clone)]
pub enum Expr {
    IntLit(i64, Span),
    FloatLit(f64, String, Span),
    StringLit(String, Span),
    BoolLit(bool, Span),
    ListLit(Vec<Expr>, Span),
    Ident(String, Span),
    Unary {
        op: UnaryOp,
        expr: Box<Expr>,
        span: Span,
    },
    Binary {
        op: BinOp,
        left: Box<Expr>,
        right: Box<Expr>,
        span: Span,
    },
    FieldAccess {
        target: Box<Expr>,
        field: String,
        span: Span,
    },
    Call {
        callee: Box<Expr>,
        args: Vec<Expr>,
        span: Span,
    },
}

impl Expr {
    pub fn span(&self) -> Span {
        match self {
            Expr::IntLit(_, s)
            | Expr::FloatLit(_, _, s)
            | Expr::StringLit(_, s)
            | Expr::BoolLit(_, s)
            | Expr::ListLit(_, s)
            | Expr::Ident(_, s)
            | Expr::Unary { span: s, .. }
            | Expr::Binary { span: s, .. }
            | Expr::FieldAccess { span: s, .. }
            | Expr::Call { span: s, .. } => *s,
        }
    }
}

/// Unary prefix operators.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum UnaryOp {
    Neg,
    Not,
}

impl UnaryOp {
    pub fn symbol(self) -> &'static str {
        match self {
            UnaryOp::Neg => "-",
            UnaryOp::Not => "!",
        }
    }
}

/// Binary infix operators.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BinOp {
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Eq,
    NotEq,
    Gt,
    Ge,
    Lt,
    Le,
    And,
    Or,
}

impl BinOp {
    pub fn symbol(self) -> &'static str {
        match self {
            BinOp::Add => "+",
            BinOp::Sub => "-",
            BinOp::Mul => "*",
            BinOp::Div => "/",
            BinOp::Mod => "%",
            BinOp::Eq => "==",
            BinOp::NotEq => "!=",
            BinOp::Gt => ">",
            BinOp::Ge => ">=",
            BinOp::Lt => "<",
            BinOp::Le => "<=",
            BinOp::And => "&&",
            BinOp::Or => "||",
        }
    }
}

/// Declarative UI page (`@页面 <名称> ... @结束页面` or paired `*.ui.ez` `页面 <名称> { ... }`).
#[derive(Debug, Clone)]
pub struct PageDecl {
    pub name: String,
    pub children: Vec<UiNode>,
    pub span: Span,
    pub source_file: Option<String>,
}

/// Declarative UI node inside a UI page.
#[derive(Debug, Clone)]
pub struct UiNode {
    pub widget: String,
    pub props: Vec<UiProp>,
    pub children: Vec<UiNode>,
    pub span: Span,
}

impl UiNode {
    pub fn get_prop(&self, name: &str) -> Option<&Expr> {
        self.props.iter().find(|p| p.name == name).map(|p| &p.value)
    }
}

/// Named property passed to a declarative UI widget (`属性名 ＝ 表达式` or `属性名: 表达式`).
#[derive(Debug, Clone)]
pub struct UiProp {
    pub name: String,
    pub value: Expr,
    pub span: Span,
}

fn stmts_attr_count(stmts: &[Stmt]) -> usize {
    let mut total = 0;
    for stmt in stmts {
        match stmt {
            Stmt::LocalVar { attrs, .. } => total += attrs.len(),
            Stmt::IfTrue { body, .. }
            | Stmt::CountLoop { body, .. }
            | Stmt::While { body, .. } => total += stmts_attr_count(body),
            Stmt::IfElse {
                then_body,
                else_body,
                ..
            } => total += stmts_attr_count(then_body) + stmts_attr_count(else_body),
            Stmt::TryCatch {
                try_body,
                catch_body,
                ..
            } => total += stmts_attr_count(try_body) + stmts_attr_count(catch_body),
            _ => {}
        }
    }
    total
}

fn stmts_use_error_handling(stmts: &[Stmt]) -> bool {
    for stmt in stmts {
        match stmt {
            Stmt::TryCatch { .. } | Stmt::ReturnError { .. } => return true,
            Stmt::LocalVar { ty, .. } if *ty == TypeName::ErrorInfo => return true,
            Stmt::IfTrue { body, .. }
            | Stmt::CountLoop { body, .. }
            | Stmt::While { body, .. } => {
                if stmts_use_error_handling(body) {
                    return true;
                }
            }
            Stmt::IfElse {
                then_body,
                else_body,
                ..
            } => {
                if stmts_use_error_handling(then_body) || stmts_use_error_handling(else_body) {
                    return true;
                }
            }
            _ => {}
        }
    }
    false
}

fn stmts_use_nav(stmts: &[Stmt]) -> bool {
    for stmt in stmts {
        match stmt {
            Stmt::LocalVar { init, .. } => {
                if init.as_ref().is_some_and(expr_uses_nav) {
                    return true;
                }
            }
            Stmt::Assign { value, .. }
            | Stmt::CompoundAssign { value, .. }
            | Stmt::ExprStmt { expr: value, .. } => {
                if expr_uses_nav(value) {
                    return true;
                }
            }
            Stmt::IfTrue { cond, body, .. } | Stmt::While { cond, body, .. } => {
                if expr_uses_nav(cond) || stmts_use_nav(body) {
                    return true;
                }
            }
            Stmt::IfElse {
                cond,
                then_body,
                else_body,
                ..
            } => {
                if expr_uses_nav(cond) || stmts_use_nav(then_body) || stmts_use_nav(else_body) {
                    return true;
                }
            }
            Stmt::CountLoop { count, body, .. } => {
                if expr_uses_nav(count) || stmts_use_nav(body) {
                    return true;
                }
            }
            Stmt::TryCatch {
                try_body,
                catch_body,
                ..
            } => {
                if stmts_use_nav(try_body) || stmts_use_nav(catch_body) {
                    return true;
                }
            }
            Stmt::ReturnError { message, code, .. } => {
                if expr_uses_nav(message) || code.as_ref().is_some_and(expr_uses_nav) {
                    return true;
                }
            }
            Stmt::Return { value, .. } => {
                if value.as_ref().is_some_and(expr_uses_nav) {
                    return true;
                }
            }
            Stmt::Break(_) | Stmt::Continue(_) => {}
        }
    }
    false
}

fn expr_uses_nav(expr: &Expr) -> bool {
    match expr {
        Expr::Call { callee, args, .. } => {
            let is_nav = matches!(callee.as_ref(), Expr::Ident(n, _) if is_nav_builtin(n));
            is_nav || expr_uses_nav(callee) || args.iter().any(expr_uses_nav)
        }
        Expr::Unary { expr, .. } | Expr::FieldAccess { target: expr, .. } => expr_uses_nav(expr),
        Expr::Binary { left, right, .. } => expr_uses_nav(left) || expr_uses_nav(right),
        Expr::ListLit(items, _) => items.iter().any(expr_uses_nav),
        _ => false,
    }
}

fn ui_node_uses_nav(node: &UiNode) -> bool {
    for prop in &node.props {
        if let Expr::Ident(ref name, _) = prop.value {
            if is_nav_callback_builtin(name) {
                return true;
            }
        }
        if expr_uses_nav(&prop.value) {
            return true;
        }
    }
    node.children.iter().any(ui_node_uses_nav)
}
