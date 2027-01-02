//! Jetpack Compose root composable, page scaffolding, container widgets, and UI callbacks.

use std::fmt::Write as _;

use crate::ast::{canonical_widget_name, is_overlay_widget, Expr, PageDecl, TypeName, UiNode};
use crate::span::Target;

use super::expr::kotlin_string_literal;
use super::{ImportFlags, KotlinEmitter};

impl<'a> KotlinEmitter<'a> {
    pub(super) fn emit_root_composable(&mut self, has_holder: bool, uses_nav: bool) -> String {
        let mut out = String::new();
        let _ = writeln!(out, "@Composable");
        let _ = writeln!(out, "fun GeneratedMobileApp() {{");

        let mut page_body = String::new();
        if self.program.pages.len() > 1 {
            let _ = writeln!(page_body, "        when (state.取当前页面()) {{");
            for page in &self.program.pages {
                let page_lit = kotlin_string_literal(&page.name);
                let _ = writeln!(page_body, "            {page_lit} -> {{");
                self.emit_page(&mut page_body, page, 4);
                let _ = writeln!(page_body, "            }}");
            }
            let _ = writeln!(page_body, "        }}");
        } else if let Some(page) = self.program.pages.first() {
            self.emit_page(&mut page_body, page, 2);
        } else {
            self.imports.status_bars_padding = true;
            let _ = writeln!(
                page_body,
                "        Box(\n            modifier = Modifier\n                .fillMaxSize()\n                .background(eCanvasBrush(E当前主题))\n                .statusBarsPadding()\n        )"
            );
        }

        if has_holder {
            let mut args = Vec::new();
            let mut keys = Vec::new();
            if self.imports.context {
                let _ = writeln!(out, "    val context = LocalContext.current");
                args.push("context");
                keys.push("context");
            }
            if self.imports.scope {
                let _ = writeln!(out, "    val scope = rememberCoroutineScope()");
                args.push("scope");
                keys.push("scope");
            }
            if keys.is_empty() {
                let _ = writeln!(
                    out,
                    "    val state = remember {{ GeneratedMobileAppState() }}"
                );
            } else {
                let _ = writeln!(
                    out,
                    "    val state = remember({}) {{ GeneratedMobileAppState({}) }}",
                    keys.join(", "),
                    args.join(", ")
                );
            }
        } else if self.imports.context {
            let _ = writeln!(out, "    val context = LocalContext.current");
        }

        if uses_nav {
            let _ = writeln!(out);
            let _ = writeln!(out, "    BackHandler(enabled = state.页面栈.size > 1) {{");
            let _ = writeln!(out, "        state.返回上页()");
            let _ = writeln!(out, "    }}");
        }

        if self.program.has_init_subroutine_for(Target::Android) {
            let _ = writeln!(out);
            let _ = writeln!(out, "    LaunchedEffect(Unit) {{");
            let _ = writeln!(out, "        state.初始化()");
            let _ = writeln!(out, "    }}");
        }

        let dark_expr = if self.program.has_dark_mode_state() {
            "state.深色模式"
        } else {
            "false"
        };

        let _ = writeln!(out);
        let _ = writeln!(out, "    E易镜主题(深色模式 = {dark_expr}) {{");
        out.push_str(&page_body);
        let _ = writeln!(out, "    }}");
        let _ = writeln!(out, "}}");

        // Emit page-named Composable alias if page name differs from `GeneratedMobileApp`.
        if let Some(page) = self.program.pages.first() {
            if page.name != "GeneratedMobileApp" {
                let _ = writeln!(out);
                let _ = writeln!(out, "@Composable");
                let _ = writeln!(out, "fun {}() {{", page.name);
                let _ = writeln!(out, "    GeneratedMobileApp()");
                let _ = writeln!(out, "}}");
            }
        }

        out
    }

    fn emit_page(&mut self, out: &mut String, page: &PageDecl, outer_depth: usize) {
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
        let outer_indent = "    ".repeat(outer_depth);
        let base_depth = if has_overlays {
            outer_depth + 1
        } else {
            outer_depth
        };
        let base_indent = "    ".repeat(base_depth);

        if has_overlays {
            let _ = writeln!(out, "{outer_indent}Box(modifier = Modifier.fillMaxSize()) {{");
        }

        if let Some(dock) = dock_node {
            self.imports.scaffold = true;
            self.imports.padding = true;
            let _ = writeln!(out, "{base_indent}Scaffold(");
            let _ = writeln!(out, "{base_indent}    containerColor = E当前主题.BgCanvas,");
            let _ = writeln!(out, "{base_indent}    bottomBar = {{");
            self.emit_ui_node(out, dock, base_depth + 2, false);
            let _ = writeln!(out, "{base_indent}    }}");
            let _ = writeln!(out, "{base_indent}) {{ innerPadding ->");
            let _ = writeln!(out, "{base_indent}    Box(");
            let _ = writeln!(out, "{base_indent}        modifier = Modifier");
            let _ = writeln!(out, "{base_indent}            .fillMaxSize()");
            let _ = writeln!(
                out,
                "{base_indent}            .background(eCanvasBrush(E当前主题))"
            );
            let _ = writeln!(out, "{base_indent}            .padding(innerPadding)");
            let _ = writeln!(out, "{base_indent}    ) {{");
            self.emit_page_content_nodes(out, &content_nodes, base_depth + 2);
            let _ = writeln!(out, "{base_indent}    }}");
            let _ = writeln!(out, "{base_indent}}}");
        } else {
            self.imports.status_bars_padding = true;
            let _ = writeln!(out, "{base_indent}Box(");
            let _ = writeln!(out, "{base_indent}    modifier = Modifier");
            let _ = writeln!(out, "{base_indent}        .fillMaxSize()");
            let _ = writeln!(
                out,
                "{base_indent}        .background(eCanvasBrush(E当前主题))"
            );
            let _ = writeln!(out, "{base_indent}        .statusBarsPadding()");
            let _ = writeln!(out, "{base_indent}) {{");
            self.emit_page_content_nodes(out, &content_nodes, base_depth + 1);
            let _ = writeln!(out, "{base_indent}}}");
        }

        if has_overlays {
            for overlay in &overlay_nodes {
                self.emit_ui_node(out, overlay, base_depth, false);
            }
            let _ = writeln!(out, "{outer_indent}}}");
        }
    }

    fn emit_page_content_nodes(&mut self, out: &mut String, nodes: &[&UiNode], depth: usize) {
        if nodes.len() <= 1 {
            for node in nodes {
                self.emit_ui_node(out, node, depth, false);
            }
        } else {
            self.imports.column = true;
            let indent = "    ".repeat(depth);
            let _ = writeln!(out, "{indent}Column(modifier = Modifier.fillMaxSize()) {{");
            for node in nodes {
                self.emit_ui_node(out, node, depth + 1, false);
            }
            let _ = writeln!(out, "{indent}}}");
        }
    }

    pub(super) fn emit_ui_node(
        &mut self,
        out: &mut String,
        node: &UiNode,
        depth: usize,
        in_row: bool,
    ) {
        let indent = "    ".repeat(depth);
        let empty = self.ui_locals.clone();

        match canonical_widget_name(node.widget.as_str()) {
            "弹性下拉刷新" => {
                let refreshing = node
                    .get_prop("正在刷新")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let on_refresh = self.emit_callback_lambda(node.get_prop("刷新回调"));

                let mut args = vec![
                    format!("正在刷新 = {refreshing}"),
                    format!("刷新回调 = {on_refresh}"),
                ];
                if let Some(e) = node.get_prop("下拉提示") {
                    args.push(format!(
                        "下拉提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("松手提示") {
                    args.push(format!(
                        "松手提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                if let Some(e) = node.get_prop("刷新中提示") {
                    args.push(format!(
                        "刷新中提示 = {}",
                        self.emit_expr_as(e, Some(&TypeName::String), &empty, true)
                    ));
                }
                let _ = writeln!(out, "{indent}E弹性下拉刷新(");
                for arg in &args {
                    let _ = writeln!(out, "{indent}    {arg},");
                }
                let _ = writeln!(out, "{indent}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "滚动区域" => {
                self.imports.column = true;
                self.imports.scroll = true;
                self.imports.padding = true;
                self.imports.arrangement = true;
                self.imports.dp = true;

                let pad = self.emit_dp_expr(node.get_prop("内边距"), 16);
                let space = self.emit_dp_expr(node.get_prop("间距"), 14);
                let _ = writeln!(out, "{indent}Column(");
                let _ = writeln!(out, "{indent}    modifier = Modifier");
                let _ = writeln!(out, "{indent}        .fillMaxSize()");
                let _ = writeln!(
                    out,
                    "{indent}        .verticalScroll(rememberScrollState())"
                );
                let _ = writeln!(
                    out,
                    "{indent}        .padding(horizontal = {pad}, vertical = 14.dp),"
                );
                let _ = writeln!(
                    out,
                    "{indent}    verticalArrangement = Arrangement.spacedBy({space}),"
                );
                let _ = writeln!(out, "{indent}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "纵向布局" => {
                self.imports.dp = true;
                let base_mod = if in_row {
                    "Modifier.weight(1f)"
                } else {
                    self.imports.fill_max_width = true;
                    "Modifier.fillMaxWidth()"
                };

                let space = self.emit_dp_expr(node.get_prop("间距"), 12);
                let modifier = if let Some(pad_expr) = node.get_prop("内边距") {
                    if matches!(pad_expr, Expr::IntLit(0, _)) {
                        base_mod.to_string()
                    } else {
                        self.imports.padding = true;
                        let pad = self.emit_dp_expr(Some(pad_expr), 0);
                        format!("{base_mod}.padding({pad})")
                    }
                } else {
                    base_mod.to_string()
                };

                let center_arg = if let Some(c_expr) = node.get_prop("居中") {
                    self.imports.alignment = true;
                    match c_expr {
                        Expr::BoolLit(true, _) => {
                            Some("横向对齐 = Alignment.CenterHorizontally".to_string())
                        }
                        Expr::BoolLit(false, _) => None,
                        other => {
                            let c = self.emit_expr_as(other, Some(&TypeName::Bool), &empty, true);
                            Some(format!(
                                "横向对齐 = if ({c}) Alignment.CenterHorizontally else Alignment.Start"
                            ))
                        }
                    }
                } else {
                    None
                };

                if let Some(align) = center_arg {
                    let _ = writeln!(
                        out,
                        "{indent}E纵向布局(modifier = {modifier}, 间距 = {space}, {align}) {{"
                    );
                } else {
                    let _ = writeln!(
                        out,
                        "{indent}E纵向布局(modifier = {modifier}, 间距 = {space}) {{"
                    );
                }
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "横向布局" => {
                self.imports.fill_max_width = true;
                self.imports.arrangement = true;
                self.imports.dp = true;

                let space = self.emit_dp_expr(node.get_prop("间距"), 10);
                let modifier = if let Some(pad_expr) = node.get_prop("内边距") {
                    if matches!(pad_expr, Expr::IntLit(0, _)) {
                        "Modifier.fillMaxWidth()".to_string()
                    } else {
                        self.imports.padding = true;
                        let pad = self.emit_dp_expr(Some(pad_expr), 0);
                        format!("Modifier.fillMaxWidth().padding({pad})")
                    }
                } else {
                    "Modifier.fillMaxWidth()".to_string()
                };

                let centered_arrangement = |imports: &mut ImportFlags, sp: &str| -> String {
                    imports.alignment = true;
                    format!("Arrangement.spacedBy({sp}, Alignment.CenterHorizontally)")
                };

                let arrangement = match (node.get_prop("两端对齐"), node.get_prop("居中")) {
                    (Some(Expr::BoolLit(true, _)), _) => "Arrangement.SpaceBetween".to_string(),
                    (_, Some(Expr::BoolLit(true, _))) => {
                        centered_arrangement(&mut self.imports, &space)
                    }
                    (Some(sb), Some(ct)) => {
                        let sb_c = self.emit_expr_as(sb, Some(&TypeName::Bool), &empty, true);
                        let ct_c = self.emit_expr_as(ct, Some(&TypeName::Bool), &empty, true);
                        let center_arr = centered_arrangement(&mut self.imports, &space);
                        format!(
                            "if ({sb_c}) Arrangement.SpaceBetween else if ({ct_c}) {center_arr} else Arrangement.spacedBy({space})"
                        )
                    }
                    (Some(sb), None) => {
                        if matches!(sb, Expr::BoolLit(false, _)) {
                            format!("Arrangement.spacedBy({space})")
                        } else {
                            let sb_c = self.emit_expr_as(sb, Some(&TypeName::Bool), &empty, true);
                            format!(
                                "if ({sb_c}) Arrangement.SpaceBetween else Arrangement.spacedBy({space})"
                            )
                        }
                    }
                    (None, Some(ct)) => {
                        if matches!(ct, Expr::BoolLit(false, _)) {
                            format!("Arrangement.spacedBy({space})")
                        } else {
                            let ct_c = self.emit_expr_as(ct, Some(&TypeName::Bool), &empty, true);
                            let center_arr = centered_arrangement(&mut self.imports, &space);
                            format!(
                                "if ({ct_c}) {center_arr} else Arrangement.spacedBy({space})"
                            )
                        }
                    }
                    (None, None) => format!("Arrangement.spacedBy({space})"),
                };

                let _ = writeln!(
                    out,
                    "{indent}E横向布局(modifier = {modifier}, 间距 = {space}, 横向排列 = {arrangement}) {{"
                );
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, true);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "层叠布局" => {
                self.imports.fill_max_width = true;
                let _ = writeln!(out, "{indent}E层叠布局(modifier = Modifier.fillMaxWidth()) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "毛玻璃卡片" => {
                self.imports.fill_max_width = true;
                self.imports.column = true;
                self.imports.padding = true;
                self.imports.arrangement = true;
                self.imports.dp = true;

                let radius = self.emit_dp_expr(node.get_prop("圆角"), 24);
                let pad = self.emit_dp_expr(node.get_prop("内边距"), 16);
                let inner_space = self.emit_dp_expr(node.get_prop("间距"), 10);

                let click_arg = node
                    .get_prop("点击")
                    .map(|e| format!(", onClick = {}", self.emit_callback_lambda(Some(e))))
                    .unwrap_or_default();

                let _ = writeln!(
                    out,
                    "{indent}E毛玻璃卡片(modifier = Modifier.fillMaxWidth(), 圆角 = {radius}{click_arg}) {{"
                );
                let _ = writeln!(
                    out,
                    "{indent}    Column(modifier = Modifier.fillMaxWidth().padding({pad}), verticalArrangement = Arrangement.spacedBy({inner_space})) {{"
                );
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 2, false);
                }
                let _ = writeln!(out, "{indent}    }}");
                let _ = writeln!(out, "{indent}}}");
            }
            "条件渲染" => {
                let cond = node
                    .get_prop("条件")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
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
                let (list_code, item_ty) = match node.get_prop("列表") {
                    Some(list_expr) => {
                        let ty = match self.infer_expr_type(list_expr, &empty) {
                            Some(TypeName::IntList) => TypeName::Int,
                            _ => TypeName::String,
                        };
                        let code = self.emit_expr(list_expr, &empty, true);
                        (code, ty)
                    }
                    None => ("emptyList<String>()".to_string(), TypeName::String),
                };
                let _ = writeln!(out, "{indent}for ({item_name} in {list_code}) {{");
                let prev = self.ui_locals.insert(item_name.clone(), item_ty);
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, in_row);
                }
                match prev {
                    Some(old) => {
                        self.ui_locals.insert(item_name, old);
                    }
                    None => {
                        self.ui_locals.remove(&item_name);
                    }
                }
                let _ = writeln!(out, "{indent}}}");
            }
            "底部玻璃弹窗" => {
                self.imports.stdlib = true;
                let show = node
                    .get_prop("显示")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::Bool), &empty, true))
                    .unwrap_or_else(|| "false".to_string());
                let title = node
                    .get_prop("标题")
                    .map(|e| self.emit_expr_as(e, Some(&TypeName::String), &empty, true))
                    .unwrap_or_else(|| "\"\"".to_string());
                let on_close = self.emit_callback_lambda(node.get_prop("关闭回调"));

                let _ = writeln!(out, "{indent}E底部玻璃弹窗(");
                let _ = writeln!(out, "{indent}    显示 = {show},");
                let _ = writeln!(out, "{indent}    标题 = {title},");
                let _ = writeln!(out, "{indent}    关闭回调 = {on_close},");
                let _ = writeln!(out, "{indent}) {{");
                for child in &node.children {
                    self.emit_ui_node(out, child, depth + 1, false);
                }
                let _ = writeln!(out, "{indent}}}");
            }
            _ => self.emit_leaf_widget(out, node, &indent, &empty),
        }
    }

    pub(super) fn emit_dp_expr(&mut self, expr: Option<&Expr>, default_dp: i64) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::IntLit(v, _)) => format!("{v}.dp"),
            Some(Expr::FloatLit(_, lex, _)) => format!("{lex}.dp"),
            Some(other) => {
                let code = self.emit_expr_as(other, Some(&TypeName::Int), &empty, true);
                format!("({code}).dp")
            }
            None => format!("{default_dp}.dp"),
        }
    }

    pub(super) fn emit_callback_lambda(&mut self, expr: Option<&Expr>) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::Ident(sub_name, _)) => format!("{{ state.{sub_name}() }}"),
            Some(other) => {
                let code = self.emit_expr(other, &empty, true);
                format!("{{ {code} }}")
            }
            None => "{}".to_string(),
        }
    }

    pub(super) fn emit_index_callback_lambda(&mut self, expr: Option<&Expr>) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                if let Some(sub) = self.program.find_subroutine(sub_name) {
                    if let Some(first_param) = sub.params.first() {
                        let arg = match first_param.ty {
                            TypeName::Long => "idx.toLong()",
                            TypeName::Float => "idx.toFloat()",
                            TypeName::Double => "idx.toDouble()",
                            TypeName::String => "idx.toString()",
                            _ => "idx",
                        };
                        return format!("{{ idx -> state.{sub_name}({arg}) }}");
                    }
                }
                format!("{{ _ -> state.{sub_name}() }}")
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty, true);
                format!("{{ _ -> {code} }}")
            }
            None => "{ _ -> }".to_string(),
        }
    }

    pub(super) fn emit_value_callback_lambda(
        &mut self,
        expr: Option<&Expr>,
        source_ty: TypeName,
    ) -> String {
        let empty = self.ui_locals.clone();
        match expr {
            Some(Expr::Ident(sub_name, _)) => {
                if let Some(sub) = self.program.find_subroutine(sub_name) {
                    if let Some(first_param) = sub.params.first() {
                        let arg = match (&source_ty, &first_param.ty) {
                            (TypeName::Float, TypeName::Double) => "v.toDouble()",
                            (TypeName::Float, TypeName::Int) => "v.toInt()",
                            (TypeName::Float, TypeName::Long) => "v.toLong()",
                            _ => "v",
                        };
                        return format!("{{ v -> state.{sub_name}({arg}) }}");
                    }
                    return format!("{{ _ -> state.{sub_name}() }}");
                }
                format!("{{ v -> state.{sub_name}(v) }}")
            }
            Some(other) => {
                let code = self.emit_expr(other, &empty, true);
                format!("{{ _ -> {code} }}")
            }
            None => "{ _ -> }".to_string(),
        }
    }
}
