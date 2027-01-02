//! Jetpack Compose leaf, form, navigation dock, and stdlib overlay widget emission.

use std::collections::HashMap;
use std::fmt::Write as _;

use crate::ast::{canonical_widget_name, Expr, TypeName, UiNode};

use super::expr::kotlin_string_literal;
use super::KotlinEmitter;

const DOCK_ICONS: [&str; 5] = [
    "Dashboard",
    "AccessibilityNew",
    "Memory",
    "Settings",
    "Favorite",
];

impl<'a> KotlinEmitter<'a> {
    pub(super) fn emit_leaf_widget(
        &mut self,
        out: &mut String,
        node: &UiNode,
        indent: &str,
        empty: &HashMap<String, TypeName>,
    ) {
        match canonical_widget_name(node.widget.as_str()) {
            "呼吸光晕评分" => {
                let mut args = Vec::new();
                let score = node
                    .get_prop("总分")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Int), empty, true))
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
                            self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                        ));
                    }
                }
                for int_prop in ["左指标值", "右指标值", "刷新键", "变化值"] {
                    if let Some(e) = node.get_prop(int_prop) {
                        args.push(format!(
                            "{int_prop} = {}",
                            self.emit_expr_as(e, Some(&TypeName::Int), empty, true)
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
                        .map(|e| self.emit_expr_as(e, Some(&TypeName::Float), empty, true))
                        .unwrap_or_else(|| default_val.to_string());
                    args.push(format!("{prop_name} = {val}"));
                }
                if let Some(e) = node.get_prop("越高越好") {
                    args.push(format!(
                        "越高越好 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
                    ));
                }
                for str_prop in ["左标签", "中标签", "右标签"] {
                    if let Some(e) = node.get_prop(str_prop) {
                        args.push(format!(
                            "{str_prop} = {}",
                            self.emit_expr_as(e, Some(&TypeName::String), empty, true)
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let body = node
                    .get_prop("正文")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let mut args = vec![format!("标题 = {title}"), format!("正文 = {body}")];
                if let Some(e) = node.get_prop("操作文字") {
                    args.push(format!(
                        "操作文字 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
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
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("眉标") {
                    args.push(format!(
                        "眉标 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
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
                                self.emit_expr_as(other, Some(&TypeName::Bool), empty, true);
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
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("已确认标签") {
                    args.push(format!(
                        "已确认标签 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("长按毫秒") {
                    args.push(format!(
                        "长按毫秒 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Int), empty, true)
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Int), empty, true))
                    .unwrap_or_else(|| "0".to_string());
                let label = node
                    .get_prop("标签")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let mut args = vec![format!("score = {score}"), format!("label = {label}")];
                if let Some(e) = node.get_prop("单位") {
                    args.push(format!(
                        "unit = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("副标题") {
                    args.push(format!(
                        "subtitle = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("刷新键") {
                    args.push(format!(
                        "refreshKey = {}",
                        self.emit_expr_as(e, Some(&TypeName::Int), empty, true)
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Int), empty, true))
                    .unwrap_or_else(|| "0".to_string());
                let on_select = self.emit_index_callback_lambda(node.get_prop("切换回调"));

                let items_code = match node.get_prop("项目") {
                    Some(Expr::StringLit(raw, _)) => {
                        let parts: Vec<&str> = raw
                            .split('|')
                            .map(str::trim)
                            .filter(|s| !s.is_empty())
                            .collect();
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
                            self.emit_expr_as(expr, Some(&TypeName::String), empty, true);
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let body = node
                    .get_prop("正文")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let confirm_text = node
                    .get_prop("确认文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"确认\"".to_string());
                let cancel_text = node
                    .get_prop("取消文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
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
            "顶部轻提示" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let kind = node
                    .get_prop("类型")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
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
                        let raw = self.emit_expr(e, empty, true);
                        format!("({raw}).toFloat()")
                    })
                    .unwrap_or_else(|| "0f".to_string());
                let _ = writeln!(out, "{indent}E进度条(");
                let _ = writeln!(out, "{indent}    进度 = {progress},");
                if let Some(e) = node.get_prop("标签") {
                    let label = self.emit_expr_as(e, Some(&TypeName::String), empty, true);
                    let _ = writeln!(out, "{indent}    标签 = {label},");
                }
                if let Some(e) = node.get_prop("右侧文字") {
                    let right_text = self.emit_expr_as(e, Some(&TypeName::String), empty, true);
                    let _ = writeln!(out, "{indent}    右侧文字 = {right_text},");
                }
                let _ = writeln!(out, "{indent})");
            }
            "加载等待遮罩" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let hint = node
                    .get_prop("提示文字")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
                    .unwrap_or_else(|| "\"正在处理...\"".to_string());

                let _ = writeln!(out, "{indent}E加载等待遮罩(");
                let _ = writeln!(out, "{indent}    显示 = {show},");
                let _ = writeln!(out, "{indent}    提示文字 = {hint},");
                let _ = writeln!(out, "{indent})");
            }
            "输入框" => {
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), empty, true))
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
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("占位提示") {
                    args.push(format!(
                        "占位提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("密码模式") {
                    args.push(format!(
                        "密码模式 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("单行") {
                    args.push(format!(
                        "单行 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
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
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), empty, true))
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
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("副标题") {
                    args.push(format!(
                        "副标题 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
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
                    .map(|e| format!("({}).toFloat()", self.emit_expr(e, empty, true)))
                    .unwrap_or_else(|| "(0.0).toFloat()".to_string());
                let on_change =
                    self.emit_value_callback_lambda(node.get_prop("变更回调"), TypeName::Float);
                let min_val = node
                    .get_prop("最小值")
                    .map(|e| format!("({}).toFloat()", self.emit_expr(e, empty, true)))
                    .unwrap_or_else(|| "(0.0).toFloat()".to_string());
                let max_val = node
                    .get_prop("最大值")
                    .map(|e| format!("({}).toFloat()", self.emit_expr(e, empty, true)))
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
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("单位") {
                    args.push(format!(
                        "单位 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("启用") {
                    args.push(format!(
                        "启用 = {}",
                        self.emit_expr_as(e, Some(&TypeName::Bool), empty, true)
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
}
