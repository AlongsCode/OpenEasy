//! Statement control-flow, structured error-handling, UI widget, and call-target semantic checks.

use std::collections::{HashMap, HashSet};

use crate::ast::{
    is_known_widget, is_nav_builtin, is_nav_callback_builtin, Expr, Stmt, TypeName, UiNode,
};
use crate::ebind::{BindingLookupError, ExternalBinding};
use crate::span::{Diagnostic, Span, Target};

use super::{is_builtin_conversion, is_callback_prop, Checker, CommandSpec};

impl<'a> Checker<'a> {
    pub(super) fn check_stmts(
        &mut self,
        sub_name: &str,
        stmts: &[Stmt],
        local_types: &mut HashMap<String, TypeName>,
        readonly_locals: &mut HashSet<String>,
        loop_depth: usize,
        can_handle_error: bool,
    ) {
        for stmt in stmts {
            match stmt {
                Stmt::LocalVar {
                    name,
                    ty,
                    init,
                    attrs,
                    span,
                    ..
                } => {
                    self.validate_attrs(attrs);
                    self.validate_type_name(ty, *span);
                    if let Some(init_expr) = init {
                        self.check_expr(init_expr, local_types, can_handle_error);
                    }
                    if local_types.contains_key(name) {
                        self.diagnostics.push(Diagnostic::error(
                            format!("子程序 '{sub_name}' 中重复定义局部变量 '{name}'"),
                            Some(*span),
                        ));
                    } else {
                        local_types.insert(name.clone(), ty.clone());
                    }
                }
                Stmt::Assign {
                    target,
                    fields,
                    value,
                    span,
                }
                | Stmt::CompoundAssign {
                    target,
                    fields,
                    value,
                    span,
                    ..
                } => {
                    self.check_lvalue_write(target, fields, *span, local_types, readonly_locals);
                    self.check_expr(value, local_types, can_handle_error);
                }
                Stmt::IfTrue { cond, body, .. } => {
                    self.check_expr(cond, local_types, can_handle_error);
                    self.check_stmts(
                        sub_name,
                        body,
                        local_types,
                        readonly_locals,
                        loop_depth,
                        can_handle_error,
                    );
                }
                Stmt::IfElse {
                    cond,
                    then_body,
                    else_body,
                    ..
                } => {
                    self.check_expr(cond, local_types, can_handle_error);
                    self.check_stmts(
                        sub_name,
                        then_body,
                        local_types,
                        readonly_locals,
                        loop_depth,
                        can_handle_error,
                    );
                    self.check_stmts(
                        sub_name,
                        else_body,
                        local_types,
                        readonly_locals,
                        loop_depth,
                        can_handle_error,
                    );
                }
                Stmt::CountLoop { count, body, .. } => {
                    self.check_expr(count, local_types, can_handle_error);
                    self.check_stmts(
                        sub_name,
                        body,
                        local_types,
                        readonly_locals,
                        loop_depth + 1,
                        can_handle_error,
                    );
                }
                Stmt::While { cond, body, .. } => {
                    self.check_expr(cond, local_types, can_handle_error);
                    self.check_stmts(
                        sub_name,
                        body,
                        local_types,
                        readonly_locals,
                        loop_depth + 1,
                        can_handle_error,
                    );
                }
                Stmt::TryCatch {
                    try_body,
                    catch_var,
                    catch_body,
                    ..
                } => {
                    // Inside `.尝试`, fallible calls and `返回错误` are caught by `.出错`.
                    self.check_stmts(
                        sub_name,
                        try_body,
                        local_types,
                        readonly_locals,
                        loop_depth,
                        true,
                    );

                    let prev_local = if let Some(ref var_name) = catch_var {
                        readonly_locals.insert(var_name.clone());
                        local_types.insert(var_name.clone(), TypeName::ErrorInfo)
                    } else {
                        None
                    };

                    self.check_stmts(
                        sub_name,
                        catch_body,
                        local_types,
                        readonly_locals,
                        loop_depth,
                        can_handle_error,
                    );

                    if let Some(ref var_name) = catch_var {
                        readonly_locals.remove(var_name);
                        if let Some(prev_ty) = prev_local {
                            local_types.insert(var_name.clone(), prev_ty);
                        } else {
                            local_types.remove(var_name);
                        }
                    }
                }
                Stmt::ReturnError {
                    message,
                    code,
                    span,
                } => {
                    if !can_handle_error {
                        self.diagnostics.push(
                            Diagnostic::error(
                                "'返回错误' 只能在标记了 '@可错误'（或 '.属性 可错误, 真'）的子程序或 '.尝试' 块内部使用",
                                Some(*span),
                            )
                            .with_hint("请为当前 '.子程序' 添加 '.属性 可错误, 真'（或前缀 '@可错误'），或将其放入 '.尝试 ... .出错' 块中"),
                        );
                    }
                    self.check_expr(message, local_types, can_handle_error);
                    if let Some(code_expr) = code {
                        self.check_expr(code_expr, local_types, can_handle_error);
                    }
                }
                Stmt::Break(span) => {
                    if loop_depth == 0 {
                        self.diagnostics.push(
                            Diagnostic::error(
                                "'跳出循环' 只能出现在循环体内部（如 计次循环首 / 判断循环首）",
                                Some(*span),
                            )
                            .with_hint("请将 '跳出循环' 移至循环块内，或使用 '返回' 退出子程序"),
                        );
                    }
                }
                Stmt::Continue(span) => {
                    if loop_depth == 0 {
                        self.diagnostics.push(
                            Diagnostic::error(
                                "'到循环尾' 只能出现在循环体内部（如 计次循环首 / 判断循环首）",
                                Some(*span),
                            )
                            .with_hint("请将 '到循环尾' 移至循环块内"),
                        );
                    }
                }
                Stmt::Return { value, .. } => {
                    if let Some(expr) = value {
                        self.check_expr(expr, local_types, can_handle_error);
                    }
                }
                Stmt::ExprStmt { expr, .. } => {
                    self.check_expr(expr, local_types, can_handle_error);
                }
            }
        }
    }

    fn check_lvalue_write(
        &mut self,
        target: &str,
        fields: &[String],
        span: Span,
        local_types: &HashMap<String, TypeName>,
        readonly_locals: &HashSet<String>,
    ) {
        if fields.is_empty() && (readonly_locals.contains(target) || self.const_names.contains(target))
        {
            self.diagnostics.push(Diagnostic::error(
                format!("不能修改只读变量或常量 '{target}'"),
                Some(span),
            ));
            return;
        }
        let mut cur_ty = local_types
            .get(target)
            .or_else(|| self.module_var_types.get(target))
            .cloned();
        for field in fields {
            match cur_ty {
                Some(TypeName::ErrorInfo) => {
                    self.diagnostics.push(Diagnostic::error(
                        format!("不能修改只读错误信息对象 '{target}' 的字段 '{field}'"),
                        Some(span),
                    ));
                    return;
                }
                Some(TypeName::Custom(ref dt_name)) => {
                    if let Some(members) = self.data_type_members.get(dt_name) {
                        if let Some(next_ty) = members.get(field) {
                            cur_ty = Some(next_ty.clone());
                        } else {
                            self.diagnostics.push(Diagnostic::error(
                                format!("数据类型 '{dt_name}' 中不存在成员 '{field}'"),
                                Some(span),
                            ));
                            return;
                        }
                    } else {
                        break;
                    }
                }
                _ => break,
            }
        }
    }

    pub(super) fn check_ui_node(
        &mut self,
        node: &UiNode,
        ui_locals: &HashMap<String, TypeName>,
    ) {
        if !is_known_widget(&node.widget) {
            self.diagnostics.push(
                Diagnostic::error(
                    format!("未知的声明式界面组件 '{}'", node.widget),
                    Some(node.span),
                )
                .with_hint(
                    "支持的组件: 弹性下拉刷新 / 滚动区域 / 纵向布局 / 横向布局 / 毛玻璃卡片 / 条件渲染 / 循环渲染 / 层叠布局 / 底部玻璃弹窗 / 呼吸光晕评分 / 临床三色条 / 香槟洞察卡 / 主操作按钮 / 胶囊标签 / 长按确认表盘 / 评分环 / 文本 / 间距 / 底部悬浮玻璃导航栏 / 确认弹窗 / 顶部轻提示 / 进度条 / 加载等待遮罩 / 输入框 / 开关 / 滑块",
                ),
            );
        }

        if node.widget == "循环渲染" && node.get_prop("列表").is_none() {
            self.diagnostics.push(
                Diagnostic::error(
                    "容器组件 '循环渲染' 缺少必填属性 '列表'",
                    Some(node.span),
                )
                .with_hint("示例: 循环渲染 (列表 ＝ 待办列表, 项名 ＝ “项”)"),
            );
        }

        for prop in &node.props {
            if is_callback_prop(&prop.name) {
                if let Expr::Ident(ref sub_name, span) = prop.value {
                    if !self.sub_names.contains(sub_name) && !is_nav_callback_builtin(sub_name) {
                        self.diagnostics.push(
                            Diagnostic::error(
                                format!(
                                    "组件 '{}' 的回调属性 '{}' 引用了未定义的子程序 '{}'",
                                    node.widget, prop.name, sub_name
                                ),
                                Some(span),
                            )
                            .with_hint(format!("请检查是否已定义 '.子程序 {sub_name}'")),
                        );
                    }
                } else {
                    self.check_expr(&prop.value, ui_locals, false);
                }
            } else {
                self.check_expr(&prop.value, ui_locals, false);
            }
        }

        if node.widget == "循环渲染" {
            let item_name = match node.get_prop("项名") {
                Some(Expr::StringLit(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                Some(Expr::Ident(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                _ => "项".to_string(),
            };
            let item_ty = match node.get_prop("列表") {
                Some(Expr::Ident(list_name, _)) => match self.module_var_types.get(list_name) {
                    Some(TypeName::IntList) => TypeName::Int,
                    _ => TypeName::String,
                },
                Some(Expr::ListLit(items, _))
                    if matches!(items.first(), Some(Expr::IntLit(..))) =>
                {
                    TypeName::Int
                }
                _ => TypeName::String,
            };
            let mut child_locals = ui_locals.clone();
            child_locals.insert(item_name, item_ty);
            for child in &node.children {
                self.check_ui_node(child, &child_locals);
            }
        } else {
            for child in &node.children {
                self.check_ui_node(child, ui_locals);
            }
        }
    }

    pub(super) fn check_expr(
        &mut self,
        expr: &Expr,
        local_types: &HashMap<String, TypeName>,
        can_handle_error: bool,
    ) {
        match expr {
            Expr::Unary { expr, .. } => self.check_expr(expr, local_types, can_handle_error),
            Expr::Binary { left, right, .. } => {
                self.check_expr(left, local_types, can_handle_error);
                self.check_expr(right, local_types, can_handle_error);
            }
            Expr::ListLit(items, _) => {
                for item in items {
                    self.check_expr(item, local_types, can_handle_error);
                }
            }
            Expr::FieldAccess {
                target,
                field,
                span,
            } => {
                self.check_expr(target, local_types, can_handle_error);
                if let Expr::Ident(base, _) = target.as_ref() {
                    let base_ty = local_types
                        .get(base)
                        .or_else(|| self.module_var_types.get(base));
                    match base_ty {
                        Some(TypeName::ErrorInfo) => {
                            if !matches!(
                                field.as_str(),
                                "代码" | "信息" | "来源" | "调用栈" | "是否出错" | "到文本"
                            ) {
                                self.diagnostics.push(Diagnostic::error(
                                    format!(
                                        "'错误信息' 对象不存在成员 '{field}'（支持: 代码 / 信息 / 来源 / 调用栈）"
                                    ),
                                    Some(*span),
                                ));
                            }
                        }
                        Some(TypeName::Custom(dt_name)) => {
                            if let Some(members) = self.data_type_members.get(dt_name) {
                                if !members.contains_key(field) {
                                    self.diagnostics.push(Diagnostic::error(
                                        format!("数据类型 '{dt_name}' 中不存在成员 '{field}'"),
                                        Some(*span),
                                    ));
                                }
                            }
                        }
                        _ => {}
                    }
                }
            }
            Expr::Call { callee, args, span } => {
                for arg in args {
                    self.check_expr(arg, local_types, can_handle_error);
                }
                self.check_call_target(callee, args, *span, local_types, can_handle_error);
            }
            Expr::IntLit(..)
            | Expr::FloatLit(..)
            | Expr::StringLit(..)
            | Expr::BoolLit(..)
            | Expr::Ident(..) => {}
        }
    }

    fn check_call_target(
        &mut self,
        callee: &Expr,
        args: &[Expr],
        call_span: Span,
        local_types: &HashMap<String, TypeName>,
        can_handle_error: bool,
    ) {
        match callee {
            Expr::Ident(name, ident_span) => {
                if is_nav_builtin(name) {
                    self.check_nav_builtin_call(name, args, *ident_span, call_span);
                    return;
                }
                if self.sub_names.contains(name) {
                    if self.fallible_subs.contains(name) && !can_handle_error {
                        self.diagnostics.push(
                            Diagnostic::error(
                                format!(
                                    "调用可错误子程序 '{name}' 必须位于 '.尝试 ... .出错' 块内，或将当前子程序标记为 '@可错误'"
                                ),
                                Some(*ident_span),
                            )
                            .with_hint("请使用 '.尝试 ... .出错 (错误) ... .尝试结束' 捕获错误，或为当前子程序声明 '.属性 可错误, 真'"),
                        );
                    }
                    return;
                }
                if is_builtin_conversion(name) {
                    return;
                }
                if let Some(cmd_spec) = self.spec.lookup_call(None, name) {
                    self.validate_command_platform(cmd_spec, *ident_span);
                }
            }
            Expr::FieldAccess {
                target,
                field,
                span: field_span,
            } => {
                if let Expr::FieldAccess {
                    target: root,
                    field: class_name,
                    ..
                } = target.as_ref()
                {
                    if let Expr::Ident(alias, _) = root.as_ref() {
                        if !local_types.contains_key(alias)
                            && !self.module_var_types.contains_key(alias)
                        {
                            if let Some(binding) = self.bindings.get(alias) {
                                self.check_external_binding_call(
                                    binding,
                                    Some(class_name),
                                    field,
                                    *field_span,
                                );
                                return;
                            }
                        }
                    }
                }

                if let Expr::Ident(owner, _) = target.as_ref() {
                    if !local_types.contains_key(owner)
                        && !self.module_var_types.contains_key(owner)
                    {
                        if let Some(binding) = self.bindings.get(owner) {
                            self.check_external_binding_call(binding, None, field, *field_span);
                            return;
                        }
                    }
                }

                self.check_expr(target, local_types, can_handle_error);
                if let Expr::Ident(owner, _) = target.as_ref() {
                    if let Some(cmd_spec) = self.spec.lookup_call(Some(owner), field) {
                        self.validate_command_platform(cmd_spec, *field_span);
                        return;
                    }
                    let var_ty = local_types
                        .get(owner)
                        .or_else(|| self.module_var_types.get(owner));
                    if let Some(TypeName::Custom(ty_name)) = var_ty {
                        if let Some(cmd_spec) = self.spec.lookup_call(Some(ty_name), field) {
                            self.validate_command_platform(cmd_spec, *field_span);
                            return;
                        }
                    }
                }
                if let Some(cmd_spec) = self.spec.lookup_call(None, field) {
                    if cmd_spec.is_platform_exclusive() && !cmd_spec.supports(self.target) {
                        let owner_conflicts = if let Some((expected_owner, _)) =
                            cmd_spec.command.split_once('.')
                        {
                            if let Expr::Ident(owner, _) = target.as_ref() {
                                let var_ty = local_types
                                    .get(owner)
                                    .or_else(|| self.module_var_types.get(owner));
                                if is_known_class_or_module(owner) && owner != expected_owner {
                                    true
                                } else if let Some(TypeName::Custom(ty_name)) = var_ty {
                                    ty_name != expected_owner
                                } else {
                                    false
                                }
                            } else {
                                false
                            }
                        } else {
                            false
                        };
                        if !owner_conflicts {
                            self.validate_command_platform(cmd_spec, call_span);
                        }
                    }
                }
            }
            other => self.check_expr(other, local_types, can_handle_error),
        }
    }

    fn check_nav_builtin_call(
        &mut self,
        name: &str,
        args: &[Expr],
        ident_span: Span,
        call_span: Span,
    ) {
        match name {
            "进入页面" => {
                if args.len() != 1 {
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "导航命令 '进入页面' 需要 1 个页面名称参数，实际传入 {} 个",
                                args.len()
                            ),
                            Some(call_span),
                        )
                        .with_hint("示例: 进入页面 (“详情页”)"),
                    );
                    return;
                }
                if let Expr::StringLit(ref target_page, span) = args[0] {
                    if !self.page_names.contains(target_page) {
                        let hint = if self.program.pages.is_empty() {
                            format!("请先在 .ui.ez 或 @页面 中声明 '页面 {target_page}'")
                        } else {
                            let names: Vec<&str> = self
                                .program
                                .pages
                                .iter()
                                .map(|p| p.name.as_str())
                                .collect();
                            format!("已声明的页面: {}", names.join(", "))
                        };
                        self.diagnostics.push(
                            Diagnostic::error(
                                format!("导航调用 '进入页面' 指向未定义的页面 '{target_page}'"),
                                Some(span),
                            )
                            .with_hint(hint),
                        );
                    }
                }
            }
            "返回上页" | "返回首页" | "取当前页面" | "取页面层数" => {
                if !args.is_empty() {
                    self.diagnostics.push(Diagnostic::error(
                        format!("导航命令 '{name}' 不接受参数，实际传入 {} 个", args.len()),
                        Some(ident_span.merge(call_span)),
                    ));
                }
            }
            _ => {}
        }
    }

    fn check_external_binding_call(
        &mut self,
        binding: &ExternalBinding,
        class_name: Option<&str>,
        method_name: &str,
        span: Span,
    ) {
        if binding.platform != self.target {
            let (pkg_kind, guard_kw) = match binding.platform {
                Target::Android => ("安卓(.aar)", "安卓"),
                Target::Harmony => ("鸿蒙(.har)", "鸿蒙"),
            };
            self.diagnostics.push(
                Diagnostic::error(
                    format!(
                        "外部{pkg_kind}绑定 '{}'（{}）仅支持 {} 平台，不能用于当前目标平台 {}",
                        binding.alias,
                        binding.library_name,
                        binding.platform.display_name(),
                        self.target.display_name()
                    ),
                    Some(span),
                )
                .with_hint(format!(
                    "请将其放入 '.条件判断开始 ({guard_kw}) ... .条件判断结束' 或 '#如果 平台 ＝ {guard_kw} ... #结束如果' 条件编译块中"
                )),
            );
            return;
        }

        if let Err(err) = binding.resolve_method(class_name, method_name) {
            match err {
                BindingLookupError::ClassNotFound {
                    class_name,
                    available_classes,
                } => {
                    let hint = if available_classes.is_empty() {
                        "该绑定清单未导出任何类".to_string()
                    } else {
                        format!("可用类: {}", available_classes.join(", "))
                    };
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!("外部绑定 '{}' 中不存在类 '{class_name}'", binding.alias),
                            Some(span),
                        )
                        .with_hint(hint),
                    );
                }
                BindingLookupError::MethodNotFoundInClass {
                    class_name,
                    method_name,
                    available_methods,
                } => {
                    let hint = if available_methods.is_empty() {
                        format!("类 '{class_name}' 没有可调用的公开方法")
                    } else {
                        format!("可用方法: {}", available_methods.join(", "))
                    };
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "外部绑定 '{}.{}' 中不存在方法 '{method_name}'",
                                binding.alias, class_name
                            ),
                            Some(span),
                        )
                        .with_hint(hint),
                    );
                }
                BindingLookupError::MethodNotFoundInBinding {
                    method_name,
                    available_hints,
                } => {
                    let hint = if available_hints.is_empty() {
                        "该绑定清单未导出任何公开方法".to_string()
                    } else {
                        format!("可用类/方法: {}", available_hints.join(", "))
                    };
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!("外部绑定 '{}' 中不存在方法 '{method_name}'", binding.alias),
                            Some(span),
                        )
                        .with_hint(hint),
                    );
                }
                BindingLookupError::AmbiguousMethod {
                    method_name,
                    candidate_classes,
                } => {
                    self.diagnostics.push(
                        Diagnostic::error(
                            format!(
                                "外部绑定 '{}' 中的方法 '{method_name}' 在多个类中重名，请显式指定类名",
                                binding.alias
                            ),
                            Some(span),
                        )
                        .with_hint(format!(
                            "可选调用形式: {}",
                            candidate_classes
                                .iter()
                                .map(|c| format!("{}.{c}.{method_name}(...)", binding.alias))
                                .collect::<Vec<_>>()
                                .join(" 或 ")
                        )),
                    );
                }
            }
        }
    }

    fn validate_command_platform(&mut self, cmd_spec: &CommandSpec, span: Span) {
        if cmd_spec.platforms.is_empty() || cmd_spec.supports(self.target) {
            return;
        }
        let supported_list: Vec<&str> =
            cmd_spec.platforms.iter().map(|t| t.display_name()).collect();
        let guard_kw = cmd_spec
            .platforms
            .first()
            .map(|t| t.zh_keyword())
            .unwrap_or("安卓");
        let mut hint = format!(
            "请将其放入 '.条件判断开始 ({guard_kw}) ... .条件判断结束' 或 '#如果 平台 ＝ {guard_kw} ... #结束如果' 条件编译块中"
        );
        if let Some(ref notes) = cmd_spec.notes {
            hint.push_str(&format!("（说明: {notes}）"));
        }
        self.diagnostics.push(
            Diagnostic::error(
                format!(
                    "命令 '{}' 仅支持 {} 平台，不能用于当前目标平台 {}",
                    cmd_spec.command,
                    supported_list.join("/"),
                    self.target.display_name()
                ),
                Some(span),
            )
            .with_hint(hint),
        );
    }
}

fn is_known_class_or_module(name: &str) -> bool {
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
            | "E水平仪传感器"
            | "E权限"
            | "E权限类型"
            | "E图片工具"
            | "E图片信息"
            | "E蓝牙"
            | "E蓝牙设备"
            | "MiniErtNative"
            | "MiniErtNapi"
    )
}
