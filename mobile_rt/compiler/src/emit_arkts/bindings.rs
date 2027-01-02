//! HarmonyOS runtime module registry and external `.har` thin-binding emission.

use std::collections::HashSet;

use crate::ast::Expr;
use crate::ebind::ResolvedBoundCall;
use crate::span::Target;

use super::ArkTsEmitter;

impl<'a> ArkTsEmitter<'a> {
    pub(super) fn emit_external_harmony_call(
        &mut self,
        callee: &Expr,
        args: &[Expr],
        locals: &HashSet<String>,
    ) -> Option<String> {
        let resolved = self.resolve_external_harmony_call(callee, locals)?;
        let module_spec = resolved.binding.arkts_module_specifier();
        let wrapper_name = resolved.class.arkts_wrapper_name.clone();
        let arkts_callee = resolved.arkts_callee();
        self.external_imports
            .entry(module_spec)
            .or_default()
            .insert(wrapper_name);
        let emitted_args: Vec<String> = args.iter().map(|a| self.emit_expr(a, locals)).collect();
        Some(format!("{arkts_callee}({})", emitted_args.join(", ")))
    }

    fn resolve_external_harmony_call(
        &self,
        callee: &Expr,
        locals: &HashSet<String>,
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
                if !locals.contains(alias) && !self.state_names.contains(alias) {
                    if let Some(binding) = self.bindings.get(alias) {
                        if binding.platform == Target::Harmony {
                            return binding.resolve_method(Some(class_name), field).ok();
                        }
                    }
                }
            }
        }
        if let Expr::Ident(alias, _) = target.as_ref() {
            if !locals.contains(alias) && !self.state_names.contains(alias) {
                if let Some(binding) = self.bindings.get(alias) {
                    if binding.platform == Target::Harmony {
                        return binding.resolve_method(None, field).ok();
                    }
                }
            }
        }
        None
    }
}

pub(super) fn is_runtime_module(name: &str) -> bool {
    matches!(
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
            | "E本地配置"
            | "E权限"
            | "E权限类型"
            | "E图片工具"
            | "E图片信息"
            | "E蓝牙"
            | "E蓝牙设备"
            | "MiniErtNapi"
            | "MiniErtNative"
    )
}
