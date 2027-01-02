//! Android runtime module calls, Context injection, and external `.aar` thin-binding emission.

use std::collections::HashMap;

use crate::ast::{Expr, TypeName};
use crate::ebind::ResolvedBoundCall;
use crate::span::Target;

use super::KotlinEmitter;

impl<'a> KotlinEmitter<'a> {
    pub(super) fn emit_external_android_call(
        &mut self,
        callee: &Expr,
        args: &[Expr],
        locals: &HashMap<String, TypeName>,
        in_ui: bool,
    ) -> Option<String> {
        let resolved = self.resolve_external_android_call(callee, locals)?;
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
        Some(format!("{kotlin_callee}({})", emitted_args.join(", ")))
    }

    pub(super) fn resolve_external_android_call(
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

    pub(super) fn emit_runtime_call(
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
                "轻提示"
                    | "震动反馈"
                    | "复制剪贴板"
                    | "读剪贴板"
                    | "分享文本"
                    | "取应用版本名"
                    | "取屏幕宽高Dp"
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
}

pub(super) fn is_stdlib_class(name: &str) -> bool {
    matches!(
        name,
        "E权限" | "E权限类型" | "E图片工具" | "E图片信息" | "E蓝牙" | "E蓝牙设备"
    )
}

pub(super) fn is_runtime_module(name: &str) -> bool {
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
