//! Typed Abstract Syntax Tree (AST) for OpenEasy Mobile `.e.txt` programs.

use std::fmt::Write as _;
use std::path::PathBuf;

use crate::span::Span;

/// Top-level compiled OpenEasy Mobile program.
#[derive(Debug, Clone)]
pub struct Program {
    pub version: Option<i64>,
    pub app_name: String,
    pub package_name: String,
    pub has_explicit_app_name: bool,
    pub has_explicit_package_name: bool,
    pub assembly_name: Option<String>,
    pub imports: Vec<String>,
    pub external_bindings: Vec<ExternalBindingDecl>,
    pub states: Vec<StateDecl>,
    pub subroutines: Vec<Subroutine>,
    pub pages: Vec<PageDecl>,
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
    /// Whether the program declares a `@状态 深色模式` reactive dark-theme state.
    pub fn has_dark_mode_state(&self) -> bool {
        self.states.iter().any(|s| s.name == "深色模式")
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

    /// Whether this program needs the reactive multi-page navigation stack
    /// (either declares multiple pages or invokes any navigation builtin).
    pub fn needs_navigation_stack(&self) -> bool {
        if self.pages.len() > 1 {
            return true;
        }
        if self.states.iter().any(|s| expr_uses_nav(&s.init)) {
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

    /// Find a declared subroutine by name.
    pub fn find_subroutine(&self, name: &str) -> Option<&Subroutine> {
        self.subroutines.iter().find(|s| s.name == name)
    }

    /// Find a declared state variable by name.
    pub fn find_state(&self, name: &str) -> Option<&StateDecl> {
        self.states.iter().find(|s| s.name == name)
    }

    /// Render a readable tree dump of the parsed AST (used by `openeasy-mobilec ast`).
    pub fn format_ast(&self) -> String {
        let mut out = String::new();
        let _ = writeln!(
            out,
            "Program(version={:?}, app={:?}, package={:?})",
            self.version, self.app_name, self.package_name
        );
        if !self.imports.is_empty() {
            let _ = writeln!(out, "  Imports: [{}]", self.imports.join(", "));
        }
        if !self.external_bindings.is_empty() {
            let _ = writeln!(out, "  ExternalBindings ({}):", self.external_bindings.len());
            for eb in &self.external_bindings {
                let _ = writeln!(out, "    .引用外部库 {}, {:?}", eb.alias, eb.manifest_path);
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
                let _ = writeln!(
                    out,
                    "    .子程序 {}({}){}",
                    sub.name,
                    params.join(", "),
                    ret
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

/// OpenEasy Mobile static type names.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum TypeName {
    Int,
    Long,
    Float,
    Double,
    String,
    Bool,
    StringList,
    IntList,
    Custom(String),
}

impl TypeName {
    pub fn from_zh(name: &str) -> Self {
        match name {
            "整数型" | "Int" => TypeName::Int,
            "长整数型" | "Long" => TypeName::Long,
            "小数型" | "Float" => TypeName::Float,
            "双精度小数型" | "Double" => TypeName::Double,
            "文本型" | "String" => TypeName::String,
            "逻辑型" | "Boolean" => TypeName::Bool,
            "文本列表" | "List<String>" | "MutableList<String>" => TypeName::StringList,
            "整数列表" | "List<Int>" | "MutableList<Int>" => TypeName::IntList,
            other => TypeName::Custom(other.to_string()),
        }
    }

    pub fn zh_name(&self) -> &str {
        match self {
            TypeName::Int => "整数型",
            TypeName::Long => "长整数型",
            TypeName::Float => "小数型",
            TypeName::Double => "双精度小数型",
            TypeName::String => "文本型",
            TypeName::Bool => "逻辑型",
            TypeName::StringList => "文本列表",
            TypeName::IntList => "整数列表",
            TypeName::Custom(name) => name.as_str(),
        }
    }

    pub fn kotlin_type(&self) -> &str {
        match self {
            TypeName::Int => "Int",
            TypeName::Long => "Long",
            TypeName::Float => "Float",
            TypeName::Double => "Double",
            TypeName::String => "String",
            TypeName::Bool => "Boolean",
            TypeName::StringList => "MutableList<String>",
            TypeName::IntList => "MutableList<Int>",
            TypeName::Custom(name) => match name.as_str() {
                "字节集" => "ByteArray",
                other => other,
            },
        }
    }

    pub fn arkts_type(&self) -> &str {
        match self {
            TypeName::Int | TypeName::Long | TypeName::Float | TypeName::Double => "number",
            TypeName::String => "string",
            TypeName::Bool => "boolean",
            TypeName::StringList => "string[]",
            TypeName::IntList => "number[]",
            TypeName::Custom(name) => match name.as_str() {
                "字节集" => "Uint8Array",
                other => other,
            },
        }
    }
}

/// Reactive state declaration (`@状态 名称, 类型, 初值`).
#[derive(Debug, Clone)]
pub struct StateDecl {
    pub name: String,
    pub ty: TypeName,
    pub init: Expr,
    pub span: Span,
    pub source_file: Option<String>,
}

/// Subroutine declaration (`.子程序 名称 [, 返回类型]`).
#[derive(Debug, Clone)]
pub struct Subroutine {
    pub name: String,
    pub return_type: Option<TypeName>,
    pub params: Vec<Param>,
    pub body: Vec<Stmt>,
    pub span: Span,
    pub source_file: Option<String>,
}

/// Subroutine parameter (`.参数 名称, 类型`).
#[derive(Debug, Clone)]
pub struct Param {
    pub name: String,
    pub ty: TypeName,
    pub span: Span,
}

/// Imperative statement inside a `.子程序`.
#[derive(Debug, Clone)]
pub enum Stmt {
    LocalVar {
        name: String,
        ty: TypeName,
        init: Option<Expr>,
        span: Span,
    },
    Assign {
        target: String,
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

impl Stmt {
    fn format_tree(&self, out: &mut String, depth: usize) {
        let indent = "  ".repeat(depth);
        match self {
            Stmt::LocalVar { name, ty, init, .. } => {
                if let Some(expr) = init {
                    let _ = writeln!(
                        out,
                        "{indent}LocalVar({name}: {} = {})",
                        ty.zh_name(),
                        expr.format_inline()
                    );
                } else {
                    let _ = writeln!(out, "{indent}LocalVar({name}: {})", ty.zh_name());
                }
            }
            Stmt::Assign { target, value, .. } => {
                let _ = writeln!(out, "{indent}Assign({target} = {})", value.format_inline());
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

/// Declarative UI node inside `@页面`.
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

    fn format_tree(&self, out: &mut String, depth: usize) {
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

/// Named property passed to a declarative UI widget (`属性名 ＝ 表达式`).
#[derive(Debug, Clone)]
pub struct UiProp {
    pub name: String,
    pub value: Expr,
    pub span: Span,
}

/// Returns true if `widget` is a built-in declarative container widget requiring a closing tag.
pub fn is_container_widget(widget: &str) -> bool {
    matches!(
        widget,
        "弹性下拉刷新"
            | "滚动区域"
            | "纵向布局"
            | "横向布局"
            | "液态玻璃卡片"
            | "条件渲染"
            | "循环渲染"
            | "层叠布局"
            | "底部玻璃弹窗"
    )
}

/// Returns true if `widget` is a built-in declarative leaf widget.
pub fn is_leaf_widget(widget: &str) -> bool {
    matches!(
        widget,
        "呼吸光晕评分"
            | "临床三色条"
            | "香槟洞察卡"
            | "主操作按钮"
            | "胶囊标签"
            | "长按确认表盘"
            | "评分环"
            | "文本"
            | "间距"
            | "底部悬浮玻璃导航栏"
            | "确认弹窗"
            | "顶部轻提示"
            | "进度条"
            | "加载等待遮罩"
            | "输入框"
            | "开关"
            | "滑块"
    )
}

/// Returns true if `widget` is an overlay widget hoisted above the root page scaffold.
pub fn is_overlay_widget(widget: &str) -> bool {
    matches!(widget, "确认弹窗" | "底部玻璃弹窗" | "顶部轻提示" | "加载等待遮罩")
}

/// Returns true if `widget` is recognized by the OpenEasy Mobile UI DSL.
pub fn is_known_widget(widget: &str) -> bool {
    is_container_widget(widget) || is_leaf_widget(widget)
}

/// Returns true if `name` is a built-in multi-page navigation command.
pub fn is_nav_builtin(name: &str) -> bool {
    matches!(
        name,
        "进入页面" | "返回上页" | "返回首页" | "取当前页面" | "取页面层数"
    )
}

/// Returns true if `name` is a 0-argument navigation builtin usable directly as a UI callback.
pub fn is_nav_callback_builtin(name: &str) -> bool {
    matches!(name, "返回上页" | "返回首页")
}

fn stmts_use_nav(stmts: &[Stmt]) -> bool {
    for stmt in stmts {
        match stmt {
            Stmt::LocalVar { init, .. } => {
                if init.as_ref().is_some_and(expr_uses_nav) {
                    return true;
                }
            }
            Stmt::Assign { value, .. } | Stmt::ExprStmt { expr: value, .. } => {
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
