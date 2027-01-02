//! ArkUI leaf, form, navigation dock, and stdlib overlay widget emission.

use std::collections::HashSet;
use std::fmt::Write as _;

use crate::ast::{canonical_widget_name, Expr, TypeName, UiNode};

use super::expr::arkts_string_literal;
use super::ArkTsEmitter;

const DOCK_GLYPHS: [&str; 5] = ["◈", "◉", "⌘", "⚙", "✦"];

impl<'a> ArkTsEmitter<'a> {
    pub(super) fn emit_leaf_widget(
        &mut self,
        out: &mut String,
        node: &UiNode,
        indent: &str,
        empty: &HashSet<String>,
    ) {
        match canonical_widget_name(node.widget.as_str()) {
            "呼吸光晕评分" => {
                self.rt_imports.insert("E呼吸光晕评分".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                for prop_name in [
                    "总分",
                    "标签",
                    "等级",
                    "左指标名",
                    "左指标值",
                    "左副标题",
                    "右指标名",
                    "右指标值",
                    "右副标题",
                    "刷新键",
                    "单位",
                    "变化值",
                ] {
                    if let Some(e) = node.get_prop(prop_name) {
                        fields.push(format!("{prop_name}: {}", self.emit_expr(e, empty)));
                    }
                }
                for cb_prop in ["左点击", "右点击"] {
                    if let Some(e) = node.get_prop(cb_prop) {
                        fields.push(format!("{cb_prop}: {}", self.emit_callback_arrow(Some(e))));
                    }
                }
                let _ = writeln!(out, "{indent}E呼吸光晕评分({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "临床三色条" => {
                self.rt_imports.insert("E临床三色条".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                for prop_name in [
                    "当前值",
                    "最小值",
                    "最大值",
                    "正常阈值",
                    "严重阈值",
                    "越高越好",
                    "左标签",
                    "中标签",
                    "右标签",
                ] {
                    if let Some(e) = node.get_prop(prop_name) {
                        fields.push(format!("{prop_name}: {}", self.emit_expr(e, empty)));
                    }
                }
                let _ = writeln!(out, "{indent}E临床三色条({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "香槟洞察卡" => {
                self.rt_imports.insert("E香槟洞察卡".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                for prop_name in ["标题", "正文", "操作文字"] {
                    if let Some(e) = node.get_prop(prop_name) {
                        fields.push(format!("{prop_name}: {}", self.emit_expr(e, empty)));
                    }
                }
                if let Some(e) = node.get_prop("点击") {
                    fields.push(format!("点击回调: {}", self.emit_callback_arrow(Some(e))));
                }
                let _ = writeln!(out, "{indent}E香槟洞察卡({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "主操作按钮" => {
                self.rt_imports.insert("E主操作按钮".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                for prop_name in ["文字", "副标题", "眉标", "启用"] {
                    if let Some(e) = node.get_prop(prop_name) {
                        fields.push(format!("{prop_name}: {}", self.emit_expr(e, empty)));
                    }
                }
                if let Some(e) = node.get_prop("点击") {
                    fields.push(format!("点击回调: {}", self.emit_callback_arrow(Some(e))));
                }
                let _ = writeln!(out, "{indent}E主操作按钮({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "胶囊标签" => {
                self.rt_imports.insert("E胶囊标签".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                if let Some(e) = node.get_prop("文字") {
                    fields.push(format!("文字: {}", self.emit_expr(e, empty)));
                }
                if let Some(hl) = node.get_prop("高亮") {
                    match hl {
                        Expr::BoolLit(true, _) => {
                            fields.push("前景色: this.当前主题().ActionPrimaryFg".to_string());
                            fields.push("背景色: this.当前主题().ActionPrimaryBg".to_string());
                        }
                        Expr::BoolLit(false, _) => {
                            fields.push("前景色: this.当前主题().TextSecondary".to_string());
                            fields.push("背景色: this.当前主题().BgSurfaceElevated".to_string());
                        }
                        other => {
                            let hl_c = self.emit_expr(other, empty);
                            fields.push(format!(
                                "前景色: ({hl_c}) ? this.当前主题().ActionPrimaryFg : this.当前主题().TextSecondary"
                            ));
                            fields.push(format!(
                                "背景色: ({hl_c}) ? this.当前主题().ActionPrimaryBg : this.当前主题().BgSurfaceElevated"
                            ));
                        }
                    }
                }
                if let Some(e) = node.get_prop("点击") {
                    fields.push(format!("点击回调: {}", self.emit_callback_arrow(Some(e))));
                }
                let _ = writeln!(out, "{indent}E胶囊标签({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "长按确认表盘" => {
                self.rt_imports.insert("E长按确认表盘".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                for prop_name in ["标签", "已确认标签", "长按毫秒"] {
                    if let Some(e) = node.get_prop(prop_name) {
                        fields.push(format!("{prop_name}: {}", self.emit_expr(e, empty)));
                    }
                }
                if let Some(e) = node.get_prop("确认回调") {
                    fields.push(format!("确认回调: {}", self.emit_callback_arrow(Some(e))));
                }
                let _ = writeln!(out, "{indent}E长按确认表盘({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "评分环" => {
                self.rt_imports.insert("E评分环".to_string());
                let mut fields = vec!["主题: this.当前主题()".to_string()];
                for prop_name in ["分数", "标签", "单位", "副标题", "刷新键"] {
                    if let Some(e) = node.get_prop(prop_name) {
                        fields.push(format!("{prop_name}: {}", self.emit_expr(e, empty)));
                    }
                }
                let _ = writeln!(out, "{indent}E评分环({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "文本" => {
                let content = match node.get_prop("内容") {
                    Some(Expr::Ident(name, _))
                        if matches!(
                            self.ui_locals.get(name),
                            Some(
                                TypeName::Int
                                    | TypeName::Long
                                    | TypeName::Float
                                    | TypeName::Double
                            )
                        ) =>
                    {
                        format!("String({name})")
                    }
                    Some(e) => self.emit_expr(e, empty),
                    None => "''".to_string(),
                };
                let style = match node.get_prop("样式") {
                    Some(Expr::StringLit(s, _)) => s.as_str(),
                    _ => "正文",
                };
                let _ = writeln!(out, "{indent}Text({content})");
                match style {
                    "标题" => {
                        let _ = writeln!(out, "{indent}  .fontSize(22)");
                        let _ = writeln!(out, "{indent}  .fontWeight(FontWeight.Bold)");
                        let _ = writeln!(out, "{indent}  .fontColor(this.当前主题().TextPrimary)");
                    }
                    "副标题" => {
                        let _ = writeln!(out, "{indent}  .fontSize(15)");
                        let _ = writeln!(out, "{indent}  .fontWeight(FontWeight.Medium)");
                        let _ = writeln!(out, "{indent}  .fontColor(this.当前主题().TextPrimary)");
                    }
                    "说明" => {
                        let _ = writeln!(out, "{indent}  .fontSize(12)");
                        let _ = writeln!(out, "{indent}  .lineHeight(18)");
                        let _ =
                            writeln!(out, "{indent}  .fontColor(this.当前主题().TextSecondary)");
                    }
                    "强调" => {
                        let _ = writeln!(out, "{indent}  .fontSize(13)");
                        let _ = writeln!(out, "{indent}  .fontWeight(FontWeight.Bold)");
                        let _ = writeln!(out, "{indent}  .fontColor(this.当前主题().Emerald)");
                    }
                    "数字" => {
                        let _ = writeln!(out, "{indent}  .fontSize(26)");
                        let _ = writeln!(out, "{indent}  .fontWeight(FontWeight.Lighter)");
                        let _ = writeln!(out, "{indent}  .fontColor(this.当前主题().TextPrimary)");
                    }
                    _ => {
                        let _ = writeln!(out, "{indent}  .fontSize(14)");
                        let _ = writeln!(out, "{indent}  .lineHeight(20)");
                        let _ = writeln!(out, "{indent}  .fontColor(this.当前主题().TextPrimary)");
                    }
                }
            }
            "间距" => {
                let h = node
                    .get_prop("高度")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "12".to_string());
                let w = node
                    .get_prop("宽度")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "0".to_string());
                let has_h = h != "0";
                let has_w = w != "0";
                match (has_h, has_w) {
                    (true, true) => {
                        let _ = writeln!(out, "{indent}Blank().height({h}).width({w})");
                    }
                    (true, false) => {
                        let _ = writeln!(out, "{indent}Blank().height({h})");
                    }
                    (false, true) => {
                        let _ = writeln!(out, "{indent}Blank().width({w})");
                    }
                    (false, false) => {
                        let _ = writeln!(out, "{indent}Blank()");
                    }
                }
            }
            "底部悬浮玻璃导航栏" => {
                self.rt_imports.insert("E底部悬浮玻璃导航栏".to_string());
                let current_idx = node
                    .get_prop("当前索引")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "0".to_string());
                let on_select = self.emit_index_callback_arrow(node.get_prop("切换回调"));

                let items_code = match node.get_prop("项目") {
                    Some(Expr::StringLit(raw, _)) => {
                        let parts: Vec<&str> = raw
                            .split('|')
                            .map(str::trim)
                            .filter(|s| !s.is_empty())
                            .collect();
                        let entries: Vec<String> = parts
                            .iter()
                            .enumerate()
                            .map(|(idx, title)| {
                                let glyph = DOCK_GLYPHS[idx % DOCK_GLYPHS.len()];
                                format!(
                                    "{{ 标题: {}, 图标字符: '{}' }}",
                                    arkts_string_literal(title),
                                    glyph
                                )
                            })
                            .collect();
                        format!("[{}]", entries.join(", "))
                    }
                    Some(expr) => {
                        self.rt_imports.insert("EDockItem".to_string());
                        let raw_expr = self.emit_expr(expr, empty);
                        format!(
                            "({raw_expr}).split('|').map((title: string, idx: number): EDockItem => ({{ 标题: title, 图标字符: ['◈', '◉', '⌘', '⚙', '✦'][idx % 5] }}))"
                        )
                    }
                    None => "[]".to_string(),
                };

                let _ = writeln!(out, "{indent}E底部悬浮玻璃导航栏({{");
                let _ = writeln!(out, "{indent}  主题: this.当前主题(),");
                let _ = writeln!(out, "{indent}  项目列表: {items_code},");
                let _ = writeln!(out, "{indent}  当前索引: {current_idx},");
                let _ = writeln!(out, "{indent}  选中回调: {on_select},");
                let _ = writeln!(out, "{indent}}})");
            }
            "确认弹窗" => {
                self.rt_imports.insert("E确认弹窗".to_string());
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "false".to_string());
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "''".to_string());
                let body = node
                    .get_prop("正文")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "''".to_string());
                let confirm_text = node
                    .get_prop("确认文字")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "'确认'".to_string());
                let cancel_text = node
                    .get_prop("取消文字")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "'取消'".to_string());
                let on_confirm = self.emit_callback_arrow(node.get_prop("确认回调"));
                let on_cancel = self.emit_callback_arrow(node.get_prop("取消回调"));

                let _ = writeln!(out, "{indent}E确认弹窗({{");
                let _ = writeln!(out, "{indent}  主题: this.当前主题(),");
                let _ = writeln!(out, "{indent}  显示: {show},");
                let _ = writeln!(out, "{indent}  标题: {title},");
                let _ = writeln!(out, "{indent}  正文: {body},");
                let _ = writeln!(out, "{indent}  确认文字: {confirm_text},");
                let _ = writeln!(out, "{indent}  取消文字: {cancel_text},");
                let _ = writeln!(out, "{indent}  确认回调: {on_confirm},");
                let _ = writeln!(out, "{indent}  取消回调: {on_cancel},");
                let _ = writeln!(out, "{indent}}})");
            }
            "顶部轻提示" => {
                self.rt_imports.insert("E顶部轻提示".to_string());
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "false".to_string());
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "''".to_string());
                let kind = node
                    .get_prop("类型")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "'info'".to_string());

                let _ = writeln!(out, "{indent}E顶部轻提示({{");
                let _ = writeln!(out, "{indent}  主题: this.当前主题(),");
                let _ = writeln!(out, "{indent}  显示: {show},");
                let _ = writeln!(out, "{indent}  内容: {content},");
                let _ = writeln!(out, "{indent}  类型: {kind},");
                if let Some(close_cb) = node.get_prop("关闭回调") {
                    let on_close = self.emit_callback_arrow(Some(close_cb));
                    let _ = writeln!(out, "{indent}  关闭回调: {on_close},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "进度条" => {
                self.rt_imports.insert("E进度条".to_string());
                let progress = node
                    .get_prop("进度")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "0".to_string());
                let _ = writeln!(out, "{indent}E进度条({{");
                let _ = writeln!(out, "{indent}  主题: this.当前主题(),");
                let _ = writeln!(out, "{indent}  进度: {progress},");
                if let Some(e) = node.get_prop("标签") {
                    let label = self.emit_expr(e, empty);
                    let _ = writeln!(out, "{indent}  标签: {label},");
                }
                if let Some(e) = node.get_prop("右侧文字") {
                    let right_text = self.emit_expr(e, empty);
                    let _ = writeln!(out, "{indent}  右侧文字: {right_text},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "加载等待遮罩" => {
                self.rt_imports.insert("E加载等待遮罩".to_string());
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "false".to_string());
                let hint = node
                    .get_prop("提示文字")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "'正在处理...'".to_string());

                let _ = writeln!(out, "{indent}E加载等待遮罩({{");
                let _ = writeln!(out, "{indent}  主题: this.当前主题(),");
                let _ = writeln!(out, "{indent}  显示: {show},");
                let _ = writeln!(out, "{indent}  提示文字: {hint},");
                let _ = writeln!(out, "{indent}}})");
            }
            "输入框" => {
                self.rt_imports.insert("E输入框".to_string());
                let content = node
                    .get_prop("内容")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "''".to_string());
                let on_change =
                    self.emit_value_callback_arrow(node.get_prop("变更回调"), "string");
                let mut fields = vec![
                    "主题: this.当前主题()".to_string(),
                    format!("内容: {content}"),
                ];
                if let Some(e) = node.get_prop("标签") {
                    fields.push(format!("标签: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("占位提示") {
                    fields.push(format!("占位提示: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("密码模式") {
                    fields.push(format!("密码模式: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("单行") {
                    fields.push(format!("单行: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("启用") {
                    fields.push(format!("启用: {}", self.emit_expr(e, empty)));
                }
                fields.push(format!("变更回调: {on_change}"));
                let _ = writeln!(out, "{indent}E输入框({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "开关" => {
                self.rt_imports.insert("E开关".to_string());
                let checked = node
                    .get_prop("已开启")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "false".to_string());
                let on_toggle =
                    self.emit_value_callback_arrow(node.get_prop("切换回调"), "boolean");
                let mut fields = vec![
                    "主题: this.当前主题()".to_string(),
                    format!("已开启: {checked}"),
                ];
                if let Some(e) = node.get_prop("标签") {
                    fields.push(format!("标签: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("副标题") {
                    fields.push(format!("副标题: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("启用") {
                    fields.push(format!("启用: {}", self.emit_expr(e, empty)));
                }
                fields.push(format!("切换回调: {on_toggle}"));
                let _ = writeln!(out, "{indent}E开关({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            "滑块" => {
                self.rt_imports.insert("E滑块".to_string());
                let current_val = node
                    .get_prop("当前值")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "0".to_string());
                let min_val = node
                    .get_prop("最小值")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "0".to_string());
                let max_val = node
                    .get_prop("最大值")
                    .map(|e| self.emit_expr(e, empty))
                    .unwrap_or_else(|| "100".to_string());
                let on_change =
                    self.emit_value_callback_arrow(node.get_prop("变更回调"), "number");
                let mut fields = vec![
                    "主题: this.当前主题()".to_string(),
                    format!("当前值: {current_val}"),
                    format!("最小值: {min_val}"),
                    format!("最大值: {max_val}"),
                ];
                if let Some(e) = node.get_prop("标签") {
                    fields.push(format!("标签: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("单位") {
                    fields.push(format!("单位: {}", self.emit_expr(e, empty)));
                }
                if let Some(e) = node.get_prop("启用") {
                    fields.push(format!("启用: {}", self.emit_expr(e, empty)));
                }
                fields.push(format!("变更回调: {on_change}"));
                let _ = writeln!(out, "{indent}E滑块({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}})");
            }
            unknown => {
                let _ = writeln!(out, "{indent}// Unsupported widget: {unknown}");
            }
        }
    }
}
