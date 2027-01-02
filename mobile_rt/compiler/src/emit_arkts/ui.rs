//! ArkUI page layout, container widgets, overlay hoisting, and callback arrow helpers.

use std::collections::HashSet;
use std::fmt::Write as _;

use crate::ast::{canonical_widget_name, is_overlay_widget, Expr, PageDecl, TypeName, UiNode};

use super::ArkTsEmitter;

impl<'a> ArkTsEmitter<'a> {
    pub(super) fn emit_page(&mut self, out: &mut String, page: &PageDecl, outer_depth: usize) {
        let mut dock_node: Option<&UiNode> = None;
        let mut overlay_nodes: Vec<&UiNode> = Vec::new();
        let mut content_nodes: Vec<&UiNode> = Vec::new();
        for child in &page.children {
            if canonical_widget_name(&child.widget) == "底部悬浮玻璃导航栏" && dock_node.is_none()
            {
                dock_node = Some(child);
            } else if is_overlay_widget(&child.widget) {
                overlay_nodes.push(child);
            } else {
                content_nodes.push(child);
            }
        }

        let has_overlays = !overlay_nodes.is_empty();
        let outer_indent = "  ".repeat(outer_depth);
        let col_depth = if has_overlays {
            outer_depth + 1
        } else {
            outer_depth
        };
        let col_indent = "  ".repeat(col_depth);

        if has_overlays {
            let _ = writeln!(out, "{outer_indent}Stack() {{");
        }

        let _ = writeln!(out, "{col_indent}Column() {{");
        for node in &content_nodes {
            if dock_node.is_some() && canonical_widget_name(&node.widget) == "弹性下拉刷新" {
                let _ = writeln!(out, "{col_indent}  Column() {{");
                self.emit_ui_node(out, node, col_depth + 2, false);
                let _ = writeln!(out, "{col_indent}  }}");
                let _ = writeln!(out, "{col_indent}  .layoutWeight(1)");
                let _ = writeln!(out, "{col_indent}  .width('100%')");
            } else {
                self.emit_ui_node(out, node, col_depth + 1, false);
            }
        }
        if let Some(dock) = dock_node {
            self.emit_ui_node(out, dock, col_depth + 1, false);
        }
        let _ = writeln!(out, "{col_indent}}}");
        let _ = writeln!(out, "{col_indent}.width('100%')");
        let _ = writeln!(out, "{col_indent}.height('100%')");
        let _ = writeln!(out, "{col_indent}.backgroundColor(this.当前主题().BgCanvas)");
        let _ = writeln!(out, "{col_indent}.linearGradient({{");
        let _ = writeln!(out, "{col_indent}  direction: GradientDirection.Bottom,");
        let _ = writeln!(out, "{col_indent}  colors: 取画布渐变色停(this.当前主题())");
        let _ = writeln!(out, "{col_indent}}})");

        if has_overlays {
            for overlay in &overlay_nodes {
                self.emit_ui_node(out, overlay, col_depth, false);
            }
            let _ = writeln!(out, "{outer_indent}}}");
            let _ = writeln!(out, "{outer_indent}.width('100%')");
            let _ = writeln!(out, "{outer_indent}.height('100%')");
        }
    }

    pub(super) fn emit_ui_node(
        &mut self,
        out: &mut String,
        node: &UiNode,
        depth: usize,
        in_row: bool,
    ) {
        let indent = "  ".repeat(depth);
        let empty: HashSet<String> = self.ui_locals.keys().cloned().collect();

        match canonical_widget_name(node.widget.as_str()) {
            "弹性下拉刷新" => {
                self.rt_imports.insert("E弹性下拉刷新".to_string());
                let refreshing = node
                    .get_prop("正在刷新")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "false".to_string());
                let on_refresh = self.emit_callback_arrow(node.get_prop("刷新回调"));

                let mut fields = vec![
                    "主题: this.当前主题()".to_string(),
                    format!("正在刷新: {refreshing}"),
                ];
                if let Some(e) = node.get_prop("下拉提示") {
                    fields.push(format!("下拉提示: {}", self.emit_expr(e, &empty)));
                }
                if let Some(e) = node.get_prop("松手提示") {
                    fields.push(format!("松手提示: {}", self.emit_expr(e, &empty)));
                }
                if let Some(e) = node.get_prop("刷新中提示") {
                    fields.push(format!("刷新中提示: {}", self.emit_expr(e, &empty)));
                }
                fields.push(format!("刷新回调: {on_refresh}"));

                let _ = writeln!(out, "{indent}E弹性下拉刷新({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "滚动区域" => {
                let pad = node
                    .get_prop("内边距")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "16".to_string());
                let space = node
                    .get_prop("间距")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "14".to_string());
                let _ = writeln!(out, "{indent}Scroll() {{");
                let _ = writeln!(out, "{indent}  Column({{ space: {space} }}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 2, false);
                }
                let _ = writeln!(out, "{indent}  }}");
                let _ = writeln!(out, "{indent}  .width('100%')");
                let _ = writeln!(out, "{indent}  .alignItems(HorizontalAlign.Start)");
                let _ = writeln!(
                    out,
                    "{indent}  .padding({{ left: {pad}, right: {pad}, top: 14, bottom: 20 }})"
                );
                let _ = writeln!(out, "{indent}}}");
                let _ = writeln!(out, "{indent}.layoutWeight(1)");
                let _ = writeln!(out, "{indent}.width('100%')");
                let _ = writeln!(out, "{indent}.scrollBar(BarState.Off)");
            }
            "纵向布局" => {
                let space = node
                    .get_prop("间距")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "12".to_string());
                let _ = writeln!(out, "{indent}Column({{ space: {space} }}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
                if in_row {
                    let _ = writeln!(out, "{indent}.layoutWeight(1)");
                } else {
                    let _ = writeln!(out, "{indent}.width('100%')");
                }
                if let Some(pad_expr) = node.get_prop("内边距") {
                    if !matches!(pad_expr, Expr::IntLit(0, _)) {
                        let pad = self.emit_expr(pad_expr, &empty);
                        let _ = writeln!(out, "{indent}.padding({pad})");
                    }
                }
                match node.get_prop("居中") {
                    Some(Expr::BoolLit(true, _)) => {
                        let _ = writeln!(out, "{indent}.alignItems(HorizontalAlign.Center)");
                    }
                    Some(Expr::BoolLit(false, _)) | None => {
                        let _ = writeln!(out, "{indent}.alignItems(HorizontalAlign.Start)");
                    }
                    Some(center_expr) => {
                        let c = self.emit_expr(center_expr, &empty);
                        let _ = writeln!(
                            out,
                            "{indent}.alignItems(({c}) ? HorizontalAlign.Center : HorizontalAlign.Start)"
                        );
                    }
                }
            }
            "横向布局" => {
                let space = node
                    .get_prop("间距")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "10".to_string());
                let justify = match (node.get_prop("两端对齐"), node.get_prop("居中")) {
                    (Some(Expr::BoolLit(true, _)), _) => "FlexAlign.SpaceBetween".to_string(),
                    (_, Some(Expr::BoolLit(true, _))) => "FlexAlign.Center".to_string(),
                    (Some(sb), Some(ct)) => {
                        let sb_c = self.emit_expr(sb, &empty);
                        let ct_c = self.emit_expr(ct, &empty);
                        format!(
                            "({sb_c}) ? FlexAlign.SpaceBetween : (({ct_c}) ? FlexAlign.Center : FlexAlign.Start)"
                        )
                    }
                    (Some(sb), None) => {
                        if matches!(sb, Expr::BoolLit(false, _)) {
                            "FlexAlign.Start".to_string()
                        } else {
                            let sb_c = self.emit_expr(sb, &empty);
                            format!("({sb_c}) ? FlexAlign.SpaceBetween : FlexAlign.Start")
                        }
                    }
                    (None, Some(ct)) => {
                        if matches!(ct, Expr::BoolLit(false, _)) {
                            "FlexAlign.Start".to_string()
                        } else {
                            let ct_c = self.emit_expr(ct, &empty);
                            format!("({ct_c}) ? FlexAlign.Center : FlexAlign.Start")
                        }
                    }
                    (None, None) => "FlexAlign.Start".to_string(),
                };

                let _ = writeln!(out, "{indent}Row({{ space: {space} }}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, true);
                }
                let _ = writeln!(out, "{indent}}}");
                let _ = writeln!(out, "{indent}.width('100%')");
                let _ = writeln!(out, "{indent}.justifyContent({justify})");
                let _ = writeln!(out, "{indent}.alignItems(VerticalAlign.Center)");
                if let Some(pad_expr) = node.get_prop("内边距") {
                    if !matches!(pad_expr, Expr::IntLit(0, _)) {
                        let pad = self.emit_expr(pad_expr, &empty);
                        let _ = writeln!(out, "{indent}.padding({pad})");
                    }
                }
            }
            "层叠布局" => {
                let _ = writeln!(out, "{indent}Stack() {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
                let _ = writeln!(out, "{indent}.width('100%')");
            }
            "毛玻璃卡片" => {
                self.rt_imports.insert("E毛玻璃卡片".to_string());
                let radius = node
                    .get_prop("圆角")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "24".to_string());
                let pad = node
                    .get_prop("内边距")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "16".to_string());
                let inner_space = node
                    .get_prop("间距")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "10".to_string());

                let mut fields = vec![
                    "主题: this.当前主题()".to_string(),
                    format!("圆角: {radius}"),
                    format!("内边距: {pad}"),
                ];
                if let Some(e) = node.get_prop("点击") {
                    fields.push(format!("点击回调: {}", self.emit_callback_arrow(Some(e))));
                }
                let _ = writeln!(out, "{indent}E毛玻璃卡片({{");
                for f in &fields {
                    let _ = writeln!(out, "{indent}  {f},");
                }
                let _ = writeln!(out, "{indent}}}) {{");
                let _ = writeln!(out, "{indent}  Column({{ space: {inner_space} }}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 2, false);
                }
                let _ = writeln!(out, "{indent}  }}");
                let _ = writeln!(out, "{indent}  .width('100%')");
                let _ = writeln!(out, "{indent}  .alignItems(HorizontalAlign.Start)");
                let _ = writeln!(out, "{indent}}}");
            }
            "条件渲染" => {
                let cond = node
                    .get_prop("条件")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "true".to_string());
                let _ = writeln!(out, "{indent}if ({cond}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, in_row);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "循环渲染" => {
                let item_name = match node.get_prop("项名") {
                    Some(Expr::StringLit(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                    Some(Expr::Ident(s, _)) if !s.trim().is_empty() => s.trim().to_string(),
                    _ => "项".to_string(),
                };
                let (item_ty, ts_ty) = match node.get_prop("列表") {
                    Some(Expr::Ident(list_name, _)) => match self.state_types.get(list_name) {
                        Some(TypeName::IntList) => (TypeName::Int, "number"),
                        _ => (TypeName::String, "string"),
                    },
                    Some(Expr::ListLit(items, _))
                        if matches!(items.first(), Some(Expr::IntLit(..))) =>
                    {
                        (TypeName::Int, "number")
                    }
                    _ => (TypeName::String, "string"),
                };
                let list_code = match node.get_prop("列表") {
                    Some(Expr::ListLit(items, _)) if items.is_empty() => {
                        format!("([] as {ts_ty}[])")
                    }
                    Some(list_expr) => self.emit_expr(list_expr, &empty),
                    None => format!("([] as {ts_ty}[])"),
                };
                let idx_name = if !self.ui_locals.contains_key("_oeIdx") {
                    "_oeIdx".to_string()
                } else {
                    self.loop_counter += 1;
                    format!("_oeIdx{}", self.loop_counter)
                };
                let _ = writeln!(
                    out,
                    "{indent}ForEach({list_code}, ({item_name}: {ts_ty}, {idx_name}: number) => {{"
                );
                let prev_item = self.ui_locals.insert(item_name.clone(), item_ty);
                let prev_idx = self.ui_locals.insert(idx_name.clone(), TypeName::Int);
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, in_row);
                }
                match prev_idx {
                    Some(old) => {
                        self.ui_locals.insert(idx_name.clone(), old);
                    }
                    None => {
                        self.ui_locals.remove(&idx_name);
                    }
                }
                match prev_item {
                    Some(old) => {
                        self.ui_locals.insert(item_name.clone(), old);
                    }
                    None => {
                        self.ui_locals.remove(&item_name);
                    }
                }
                let _ = writeln!(
                    out,
                    "{indent}}}, ({item_name}: {ts_ty}, {idx_name}: number): string => `${{{idx_name}}}_${{{item_name}}}`)"
                );
            }
            "底部玻璃弹窗" => {
                self.rt_imports.insert("E底部玻璃弹窗".to_string());
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "false".to_string());
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr(e, &empty))
                    .unwrap_or_else(|| "''".to_string());
                let on_close = self.emit_callback_arrow(node.get_prop("关闭回调"));

                let _ = writeln!(out, "{indent}E底部玻璃弹窗({{");
                let _ = writeln!(out, "{indent}  主题: this.当前主题(),");
                let _ = writeln!(out, "{indent}  显示: {show},");
                let _ = writeln!(out, "{indent}  标题: {title},");
                let _ = writeln!(out, "{indent}  关闭回调: {on_close},");
                let _ = writeln!(out, "{indent}}}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            _ => self.emit_leaf_widget(out, node, &indent, &empty),
        }
    }

    pub(super) fn emit_callback_arrow(&mut self, expr: Option<&Expr>) -> String {
        let empty: HashSet<String> = self.ui_locals.keys().cloned().collect();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                let is_async = self.async_subs.get(sub_name).copied().unwrap_or(false);
                if is_async {
                    format!("(): void => {{ void this.{sub_name}(); }}")
                } else {
                    format!("(): void => {{ this.{sub_name}(); }}")
                }
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty);
                format!("(): void => {{ {code}; }}")
            }
            None => "(): void => {}".to_string(),
        }
    }

    pub(super) fn emit_index_callback_arrow(&mut self, expr: Option<&Expr>) -> String {
        let empty: HashSet<String> = self.ui_locals.keys().cloned().collect();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                let is_async = self.async_subs.get(sub_name).copied().unwrap_or(false);
                let void_prefix = if is_async { "void " } else { "" };
                let has_param = self
                    .program
                    .find_subroutine(sub_name)
                    .map_or(false, |s| !s.params.is_empty());
                if has_param {
                    format!("(idx: number): void => {{ {void_prefix}this.{sub_name}(idx); }}")
                } else {
                    format!("(_idx: number): void => {{ {void_prefix}this.{sub_name}(); }}")
                }
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty);
                format!("(_idx: number): void => {{ {code}; }}")
            }
            None => "(_idx: number): void => {}".to_string(),
        }
    }

    pub(super) fn emit_value_callback_arrow(&mut self, expr: Option<&Expr>, ts_ty: &str) -> String {
        let empty: HashSet<String> = self.ui_locals.keys().cloned().collect();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                let is_async = self.async_subs.get(sub_name).copied().unwrap_or(false);
                let void_prefix = if is_async { "void " } else { "" };
                let has_param = self
                    .program
                    .find_subroutine(sub_name)
                    .map_or(true, |s| !s.params.is_empty());
                if has_param {
                    format!("(v: {ts_ty}): void => {{ {void_prefix}this.{sub_name}(v); }}")
                } else {
                    format!("(_v: {ts_ty}): void => {{ {void_prefix}this.{sub_name}(); }}")
                }
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty);
                format!("(_v: {ts_ty}): void => {{ {code}; }}")
            }
            None => format!("(_v: {ts_ty}): void => {{}}"),
        }
    }
}
