//! Kotlin expression emission, numeric coercion, type inference, and string formatting.

use std::collections::HashMap;

use crate::ast::{is_nav_builtin, BinOp, Expr, TypeName, UnaryOp};
use crate::span::Target;

use super::bindings::{is_runtime_module, is_stdlib_class};
use super::KotlinEmitter;

impl<'a> KotlinEmitter<'a> {
    pub(super) fn emit_expr_as(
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
            | TypeName::ErrorInfo
            | TypeName::Custom(_) => raw,
        }
    }

    pub(super) fn emit_expr(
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
                if let Some(static_backing) = self.current_static_locals.get(name) {
                    static_backing.clone()
                } else if in_ui && self.state_types.contains_key(name) && !locals.contains_key(name)
                {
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

        if op == BinOp::Add {
            let right_is_str = rt == Some(TypeName::String);
            let left_is_str = lt == Some(TypeName::String);
            if right_is_str && !left_is_str {
                let l = self.emit_expr(left, locals, in_ui);
                let r = self.emit_expr(right, locals, in_ui);
                return format!("({l}).toString() + {r}");
            }
        }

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

            if let Some(param_tys) = self.sub_param_types.get(name).cloned() {
                let emitted_args: Vec<String> = args
                    .iter()
                    .enumerate()
                    .map(|(idx, a)| self.emit_expr_as(a, param_tys.get(idx), locals, in_ui))
                    .collect();
                let prefix = if in_ui { "state." } else { "" };
                return format!("{prefix}{name}({})", emitted_args.join(", "));
            }

            if let Some((owner, method)) = self.spec.resolve_unqualified(name, Target::Android) {
                let owner = owner.to_string();
                let method = method.to_string();
                return self.emit_runtime_call(&owner, &method, args, locals, in_ui);
            }
        }

        if let Some(emitted) = self.emit_external_android_call(callee, args, locals, in_ui) {
            return emitted;
        }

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

        let callee_code = self.emit_expr(callee, locals, in_ui);
        let emitted_args: Vec<String> = args
            .iter()
            .map(|a| self.emit_expr(a, locals, in_ui))
            .collect();
        format!("{callee_code}({})", emitted_args.join(", "))
    }

    pub(super) fn infer_expr_type(
        &self,
        expr: &Expr,
        locals: &HashMap<String, TypeName>,
    ) -> Option<TypeName> {
        match expr {
            Expr::IntLit(..) => Some(TypeName::Int),
            Expr::FloatLit(..) => Some(TypeName::Double),
            Expr::StringLit(..) => Some(TypeName::String),
            Expr::BoolLit(..) => Some(TypeName::Bool),
            Expr::ListLit(items, _) => match items
                .first()
                .and_then(|e| self.infer_expr_type(e, locals))
            {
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
                        | "取信号等级文本" => Some(TypeName::String),
                        "取整数" | "读整数" | "取成员数" | "取文本长度" | "寻找文本"
                        | "倒找文本" | "取整" | "绝对取整" | "取随机数" | "取星期几"
                        | "计算缩放采样率" => Some(TypeName::Int),
                        "取长整数" | "读长整数" | "取现行时间戳" | "取现行毫秒时间戳"
                        | "增减天数" | "增减小时" | "取时间间隔秒" => Some(TypeName::Long),
                        "取小数" | "四舍五入" | "求次方" | "求平方根" => Some(TypeName::Double),
                        "读小数" => Some(TypeName::Float),
                        "取逻辑" | "读逻辑" | "是否存在" | "是否同一天" | "是否包含"
                        | "是否前缀" | "是否后缀" | "正则匹配" | "是否已授权" | "是否支持BLE"
                        | "是否已开启" | "是否出错" => Some(TypeName::Bool),
                        "解析" | "新建对象" => Some(TypeName::Custom("EJson".to_string())),
                        _ => None,
                    },
                    _ => None,
                }
            }
            Expr::FieldAccess { target, field, .. } => match self.infer_expr_type(target, locals)? {
                TypeName::ErrorInfo => match field.as_str() {
                    "代码" => Some(TypeName::Int),
                    "信息" | "来源" | "调用栈" => Some(TypeName::String),
                    _ => None,
                },
                TypeName::Custom(dt_name) => self
                    .data_type_members
                    .get(&dt_name)
                    .and_then(|m| m.get(field))
                    .cloned(),
                _ => None,
            },
        }
    }
}

pub(super) fn infer_literal_or_const_type(expr: &Expr) -> TypeName {
    match expr {
        Expr::IntLit(..) => TypeName::Int,
        Expr::FloatLit(..) => TypeName::Double,
        Expr::BoolLit(..) => TypeName::Bool,
        Expr::StringLit(..) => TypeName::String,
        Expr::Unary { expr: inner, .. } => infer_literal_or_const_type(inner),
        _ => TypeName::String,
    }
}

pub(super) fn is_numeric_type(ty: &TypeName) -> bool {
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

pub(super) fn kotlin_default_value(ty: &TypeName) -> String {
    match ty {
        TypeName::Int => "0".to_string(),
        TypeName::Long => "0L".to_string(),
        TypeName::Float => "0f".to_string(),
        TypeName::Double => "0.0".to_string(),
        TypeName::String => "\"\"".to_string(),
        TypeName::Bool => "false".to_string(),
        TypeName::StringList => "mutableListOf<String>()".to_string(),
        TypeName::IntList => "mutableListOf<Int>()".to_string(),
        TypeName::ErrorInfo => "E错误信息(0, \"\", \"\", \"\")".to_string(),
        TypeName::Custom(name) => match name.as_str() {
            "EJson" => "EJson.新建对象()".to_string(),
            "字节集" => "ByteArray(0)".to_string(),
            other => format!("{other}()"),
        },
    }
}

pub(super) fn kotlin_array_default_value(ty: &TypeName, bounds: &[u32]) -> String {
    if bounds.is_empty() {
        return kotlin_default_value(ty);
    }
    let dim = bounds[0];
    let elem_ty = ty.kotlin_type_with_dims(bounds.len() - 1);
    if dim == 0 {
        format!("mutableListOf<{elem_ty}>()")
    } else {
        let inner = kotlin_array_default_value(ty, &bounds[1..]);
        format!("MutableList({dim}) {{ {inner} }}")
    }
}

pub(super) fn kotlin_string_literal(s: &str) -> String {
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
    c_prec < p_prec
        || (is_right
            && c_prec == p_prec
            && matches!(parent_op, BinOp::Sub | BinOp::Div | BinOp::Mod))
}
