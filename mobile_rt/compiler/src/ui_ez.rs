//! Canonical Easy language brace-block UI DSL (`*.ui.ez`) parser.
//!
//! Aligns `openeasy-mobilec` with OpenEasy's unified `*.ui.ez` format (`docs/Easy语言语法结构标准.md`
//! Section 7) shared by `@后端: win32`, `@后端: algui`, and `@后端: mobile`.
//!
//! Produces the exact same [`PageDecl`] and [`UiNode`] AST nodes as inline `@页面 ... @结束页面`,
//! so `checker`, `emit_kotlin`, and `emit_arkts` require zero duplicated code.

use crate::ast::{canonical_widget_name, is_leaf_widget, PageDecl, UiNode, UiProp};
use crate::lexer::{tokenize, Token, TokenKind};
use crate::parser::parse_expr_from_cursor;
use crate::preprocess::preprocess;
use crate::span::{Diagnostic, Span, Target};

/// Parsed metadata and declarative pages from a standard Easy `*.ui.ez` file.
#[derive(Debug, Clone)]
pub struct UiEzDocument {
    pub version: Option<i64>,
    pub backend: Option<String>,
    pub assembly: Option<String>,
    pub uses: Vec<String>,
    pub pages: Vec<PageDecl>,
}

/// Preprocess (supporting `#如果` and `.条件判断开始`), lex, and parse a `*.ui.ez` file
/// for a concrete [`Target`].
pub fn parse_ui_ez_for_target(source: &str, target: Target) -> Result<UiEzDocument, Vec<Diagnostic>> {
    let preprocessed = preprocess(source, target)?;
    let tokens = tokenize(&preprocessed)?;
    parse_ui_ez(&tokens)
}

/// Parse a tokenized `*.ui.ez` stream into a [`UiEzDocument`].
pub fn parse_ui_ez(tokens: &[Token]) -> Result<UiEzDocument, Vec<Diagnostic>> {
    let mut parser = UiEzParser {
        tokens,
        pos: 0,
        diagnostics: Vec::new(),
    };
    let doc = parser.parse_document();
    if parser.diagnostics.is_empty() {
        Ok(doc)
    } else {
        Err(parser.diagnostics)
    }
}

struct UiEzParser<'a> {
    tokens: &'a [Token],
    pos: usize,
    diagnostics: Vec<Diagnostic>,
}

impl<'a> UiEzParser<'a> {
    fn parse_document(&mut self) -> UiEzDocument {
        let mut doc = UiEzDocument {
            version: None,
            backend: None,
            assembly: None,
            uses: Vec::new(),
            pages: Vec::new(),
        };

        self.skip_separators();
        while !self.is_eof() {
            match self.peek_kind() {
                TokenKind::At => {
                    self.parse_header_directive(&mut doc);
                }
                TokenKind::Ident(kw) if matches!(kw.as_str(), "页面" | "窗口") => {
                    if let Some(page) = self.parse_page_block() {
                        doc.pages.push(page);
                    }
                }
                _ => {
                    let tok = self.peek().clone();
                    self.error(
                        format!("*.ui.ez 顶层出现未预期的语法元素: {:?}", tok.kind),
                        Some(tok.span),
                        Some("合法顶层声明: @后端: mobile / @程序集: ... / @使用: ... / 页面 <名称> { ... }"),
                    );
                    self.skip_to_next_line();
                }
            }
            self.skip_separators();
        }

        doc
    }

    fn parse_header_directive(&mut self, doc: &mut UiEzDocument) {
        let at_span = self.advance().span;
        let Some((kw, kw_span)) =
            self.expect_ident("期望 *.ui.ez 顶层注解名称（如 后端 / 程序集 / 使用 / 版本）")
        else {
            self.skip_to_next_line();
            return;
        };
        let header_span = at_span.merge(kw_span);

        // Accept `:`, `：`, `＝`, `=`, or whitespace separator.
        let _ = self.eat(&TokenKind::Colon) || self.eat(&TokenKind::Eq);

        match kw.as_str() {
            "后端" => {
                if let Some((backend_val, val_span)) = self.parse_header_name("后端名称") {
                    let lower = backend_val.to_ascii_lowercase();
                    if lower != "mobile" && backend_val != "移动" {
                        self.error(
                            format!(
                                "*.ui.ez 声明了 '@后端: {backend_val}'，openeasy-mobilec 仅支持 '@后端: mobile'"
                            ),
                            Some(val_span),
                            Some("请将移动端界面文件头部改为 '@后端: mobile'"),
                        );
                    }
                    doc.backend = Some(backend_val);
                }
                self.consume_line_end();
            }
            "程序集" => {
                if let Some((asm, _)) = self.parse_header_name("程序集名称") {
                    doc.assembly = Some(asm);
                }
                self.consume_line_end();
            }
            "使用" => {
                loop {
                    if let Some((lib, _)) = self.parse_header_name("支持库名称") {
                        doc.uses.push(lib);
                    } else {
                        break;
                    }
                    if !self.eat(&TokenKind::Comma) {
                        break;
                    }
                }
                self.consume_line_end();
            }
            "版本" => {
                match self.peek_kind().clone() {
                    TokenKind::Int(v) => {
                        self.advance();
                        doc.version = Some(v);
                    }
                    TokenKind::Float(v, _) => {
                        self.advance();
                        doc.version = Some(v as i64);
                    }
                    _ => {
                        let span = self.peek().span;
                        self.error("'@版本' 后期望整数版本号", Some(span), None);
                    }
                }
                self.consume_line_end();
            }
            other => {
                self.error(
                    format!("*.ui.ez 中未知的顶层注解 '@{other}'"),
                    Some(header_span),
                    Some("合法顶层注解: @版本 / @后端 / @程序集 / @使用"),
                );
                self.skip_to_next_line();
            }
        }
    }

    fn parse_header_name(&mut self, label: &str) -> Option<(String, Span)> {
        match self.peek_kind().clone() {
            TokenKind::Str(s) => {
                let sp = self.advance().span;
                Some((s, sp))
            }
            TokenKind::Ident(first) => {
                let mut sp = self.advance().span;
                let mut out = first;
                loop {
                    if self.eat(&TokenKind::Dot) {
                        out.push('.');
                        if let Some((seg, seg_sp)) =
                            self.expect_ident(&format!("{label} '.' 后期望标识符"))
                        {
                            out.push_str(&seg);
                            sp = sp.merge(seg_sp);
                        } else {
                            break;
                        }
                    } else if self.eat(&TokenKind::Minus) {
                        out.push('-');
                        if let Some((seg, seg_sp)) =
                            self.expect_ident(&format!("{label} '-' 后期望标识符"))
                        {
                            out.push_str(&seg);
                            sp = sp.merge(seg_sp);
                        } else {
                            break;
                        }
                    } else {
                        break;
                    }
                }
                Some((out, sp))
            }
            _ => {
                let span = self.peek().span;
                self.error(format!("期望{label}"), Some(span), None);
                None
            }
        }
    }

    fn parse_page_block(&mut self) -> Option<PageDecl> {
        let kw_tok = self.advance().clone(); // `页面` or `窗口`
        let (name, name_span) = self.expect_ident("期望页面名称（例如: 页面 主页面 { ... }）")?;
        let header_span = kw_tok.span.merge(name_span);

        self.skip_newlines();
        if !self.eat(&TokenKind::LBrace) {
            let span = self.peek().span;
            self.error(
                format!("页面 '{name}' 声明后缺少 '{{'"),
                Some(span),
                Some("格式: 页面 主页面 { ... }"),
            );
            return None;
        }

        let mut children = Vec::new();
        self.skip_separators();
        while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RBrace) {
            if let TokenKind::Ident(_) = self.peek_kind() {
                // Allow optional page-level metadata properties (e.g. `标题: "..."`) cleanly,
                // while collecting all widget blocks as `PageDecl.children`.
                if self.is_property_start() {
                    let _ = self.parse_ui_prop();
                } else if let Some(node) = self.parse_widget_block() {
                    children.push(node);
                } else {
                    self.recover_in_block();
                }
            } else {
                let tok = self.peek().clone();
                self.error(
                    format!("页面 '{name}' 块内期望组件声明，实际遇到 {:?}", tok.kind),
                    Some(tok.span),
                    None,
                );
                self.recover_in_block();
            }
            self.skip_separators();
        }

        if !self.eat(&TokenKind::RBrace) {
            self.error(
                format!("页面 '{name}' 块未闭合，缺少 '}}'"),
                Some(header_span),
                Some("请在页面块末尾补充 '}'"),
            );
        }

        Some(PageDecl {
            name,
            children,
            span: header_span,
            source_file: None,
        })
    }

    fn parse_widget_block(&mut self) -> Option<UiNode> {
        let (mut widget, mut span) = self.expect_ident("期望组件类型名称")?;

        // Support optional namespace qualifier `<lib>::<Widget>`
        if matches!(self.peek_kind(), TokenKind::Colon)
            && matches!(self.peek_n_kind(1), TokenKind::Colon)
        {
            self.advance();
            self.advance();
            let (inner_widget, inner_span) =
                self.expect_ident("期望 '::' 后的组件类型名称")?;
            widget = format!("{widget}::{inner_widget}");
            span = span.merge(inner_span);
        }

        // Optional instance name before `{` (e.g. `呼吸光晕评分 评分头图 { ... }`)
        if let TokenKind::Ident(_) = self.peek_kind() {
            let inst_span = self.advance().span;
            span = span.merge(inst_span);
        }

        self.skip_newlines();
        if !self.eat(&TokenKind::LBrace) {
            let cur = self.peek().span;
            self.error(
                format!("组件 '{widget}' 缺少块起始符 '{{'"),
                Some(cur),
                Some("格式: 组件类型 [实例名] { 属性: 值 ... }"),
            );
            return None;
        }

        let mut props = Vec::new();
        let mut children = Vec::new();

        self.skip_separators();
        while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RBrace) {
            if let TokenKind::Ident(_) = self.peek_kind() {
                if self.is_property_start() {
                    if let Some(prop) = self.parse_ui_prop() {
                        props.push(prop);
                    }
                } else if let Some(child) = self.parse_widget_block() {
                    children.push(child);
                } else {
                    self.recover_in_block();
                }
            } else {
                let tok = self.peek().clone();
                self.error(
                    format!(
                        "组件 '{widget}' 块内期望属性赋值或子组件，实际遇到 {:?}",
                        tok.kind
                    ),
                    Some(tok.span),
                    Some("示例: 间距: 14 或 文本 标题文本 { 内容: \"你好\" }"),
                );
                self.recover_in_block();
            }
            self.skip_separators();
        }

        if !self.eat(&TokenKind::RBrace) {
            self.error(
                format!("组件 '{widget}' 块未闭合，缺少 '}}'"),
                Some(span),
                None,
            );
        }

        if is_leaf_widget(&widget) && !children.is_empty() {
            self.error(
                format!("叶子组件 '{widget}' 不能包含子组件"),
                Some(children[0].span),
                Some("请将子组件移至容器组件（如 纵向布局 / 横向布局 / 毛玻璃卡片）内部"),
            );
        }

        let canonical_widget = canonical_widget_name(&widget).to_string();

        Some(UiNode {
            widget: canonical_widget,
            props,
            children,
            span,
        })
    }

    fn parse_ui_prop(&mut self) -> Option<UiProp> {
        let (prop_name, prop_span) = self.expect_ident("期望属性名")?;
        if !self.eat(&TokenKind::Colon) && !self.eat(&TokenKind::Eq) {
            let cur = self.peek().span;
            self.error(
                format!("属性 '{prop_name}' 缺少 ':' 或 '＝'"),
                Some(cur),
                Some("格式: 属性名: 表达式"),
            );
            self.recover_in_block();
            return None;
        }

        let Some(value) =
            parse_expr_from_cursor(self.tokens, &mut self.pos, &mut self.diagnostics)
        else {
            self.recover_in_block();
            return None;
        };
        let full_span = prop_span.merge(value.span());

        // Consume optional trailing `,` or `;`
        let had_sep = self.eat(&TokenKind::Comma) || self.eat(&TokenKind::Semicolon);
        if !had_sep
            && !matches!(
                self.peek_kind(),
                TokenKind::Newline | TokenKind::RBrace | TokenKind::Eof
            )
        {
            let tok = self.peek().clone();
            self.error(
                format!("属性 '{prop_name}' 后出现多余的语法元素: {:?}", tok.kind),
                Some(tok.span),
                None,
            );
            self.recover_in_block();
        }

        Some(UiProp {
            name: prop_name,
            value,
            span: full_span,
        })
    }

    /// Returns true when the current `Ident` starts a property assignment (`key: expr` or `key ＝ expr`)
    /// rather than a nested widget block (`Widget [Name] { ... }` or `lib::Widget [Name] { ... }`).
    fn is_property_start(&self) -> bool {
        if !matches!(self.peek_kind(), TokenKind::Ident(_)) {
            return false;
        }
        match self.peek_n_kind(1) {
            TokenKind::Colon => !matches!(self.peek_n_kind(2), TokenKind::Colon),
            TokenKind::Eq => true,
            _ => false,
        }
    }

    // ==================== Cursor Helpers ====================

    fn peek(&self) -> &Token {
        self.tokens
            .get(self.pos)
            .unwrap_or_else(|| self.tokens.last().expect("tokens always ends with Eof"))
    }

    fn peek_kind(&self) -> &TokenKind {
        &self.peek().kind
    }

    fn peek_n_kind(&self, offset: usize) -> &TokenKind {
        self.tokens
            .get(self.pos + offset)
            .map(|t| &t.kind)
            .unwrap_or(&TokenKind::Eof)
    }

    fn advance(&mut self) -> &Token {
        let idx = self.pos;
        if self.pos + 1 < self.tokens.len() {
            self.pos += 1;
        }
        &self.tokens[idx]
    }

    fn is_eof(&self) -> bool {
        matches!(self.peek_kind(), TokenKind::Eof)
    }

    fn eat(&mut self, expected: &TokenKind) -> bool {
        if self.peek_kind() == expected {
            self.advance();
            true
        } else {
            false
        }
    }

    fn expect_ident(&mut self, msg: &str) -> Option<(String, Span)> {
        if let TokenKind::Ident(s) = self.peek_kind().clone() {
            let span = self.advance().span;
            Some((s, span))
        } else {
            let span = self.peek().span;
            self.error(msg, Some(span), None);
            None
        }
    }

    fn skip_newlines(&mut self) {
        while matches!(self.peek_kind(), TokenKind::Newline) {
            self.advance();
        }
    }

    fn skip_separators(&mut self) {
        while matches!(
            self.peek_kind(),
            TokenKind::Newline | TokenKind::Comma | TokenKind::Semicolon
        ) {
            self.advance();
        }
    }

    fn consume_line_end(&mut self) {
        let _ = self.eat(&TokenKind::Semicolon);
        if !matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof) {
            let tok = self.peek().clone();
            self.error(
                format!("行末出现多余的语法元素: {:?}", tok.kind),
                Some(tok.span),
                None,
            );
            self.skip_to_next_line();
        }
        self.skip_newlines();
    }

    fn skip_to_next_line(&mut self) {
        while !matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof) {
            self.advance();
        }
        self.skip_newlines();
    }

    fn recover_in_block(&mut self) {
        while !self.is_eof()
            && !matches!(
                self.peek_kind(),
                TokenKind::Newline | TokenKind::RBrace | TokenKind::Semicolon
            )
        {
            self.advance();
        }
        if matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Semicolon) {
            self.advance();
        }
    }

    fn error(&mut self, msg: impl Into<String>, span: Option<Span>, hint: Option<&str>) {
        let mut diag = Diagnostic::error(msg, span);
        if let Some(h) = hint {
            diag = diag.with_hint(h);
        }
        self.diagnostics.push(diag);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_canonical_easy_mobile_ui_ez_with_conditionals() {
        let src = r#"
@后端: mobile
@程序集: 窗口程序集_主页面
@使用: openeasy_mobile_core, openeasy_mobile_ui

页面 主页面 {
    弹性下拉刷新 刷新容器 {
        正在刷新: 正在刷新
        刷新回调: 触发下拉刷新
        滚动区域 内容区 {
            内边距: 16
            间距: 14
            呼吸光晕评分 评分头图 {
                总分: 综合总分
                标签: "POSTURE INDEX"
                等级: 体态评级
            }
            间距 { 高度: 12 }
            .条件判断开始 (安卓)
            文本 安卓提示 {
                内容: "Android Compose"
                样式: "说明"
            }
            .条件判断 (鸿蒙)
            文本 鸿蒙提示 {
                内容: "HarmonyOS ArkUI"
                样式: "说明"
            }
            .条件判断结束
        }
    }
    底部悬浮玻璃导航栏 导航栏 {
        当前索引: 当前页签
        切换回调: 切换页签
        项目: "总览|评估|训练|记录"
    }
}
"#;
        let doc_a = parse_ui_ez_for_target(src, Target::Android).expect("parse android ui.ez");
        assert_eq!(doc_a.backend.as_deref(), Some("mobile"));
        assert_eq!(doc_a.assembly.as_deref(), Some("窗口程序集_主页面"));
        assert_eq!(doc_a.uses, vec!["openeasy_mobile_core", "openeasy_mobile_ui"]);
        assert_eq!(doc_a.pages.len(), 1);
        assert_eq!(doc_a.pages[0].name, "主页面");
        assert_eq!(doc_a.pages[0].children.len(), 2);

        let scroll = &doc_a.pages[0].children[0].children[0];
        assert_eq!(scroll.widget, "滚动区域");
        assert_eq!(scroll.children.len(), 3);
        assert_eq!(scroll.children[0].widget, "呼吸光晕评分");
        assert_eq!(scroll.children[1].widget, "间距");
        assert_eq!(scroll.children[2].widget, "文本");
        assert_eq!(
            scroll.children[2].get_prop("内容").map(|e| e.format_inline()),
            Some("\"Android Compose\"".to_string())
        );

        let doc_h = parse_ui_ez_for_target(src, Target::Harmony).expect("parse harmony ui.ez");
        let scroll_h = &doc_h.pages[0].children[0].children[0];
        assert_eq!(
            scroll_h.children[2]
                .get_prop("内容")
                .map(|e| e.format_inline()),
            Some("\"HarmonyOS ArkUI\"".to_string())
        );
    }

    #[test]
    fn rejects_non_mobile_ui_ez_backend() {
        let src = r#"
@后端: win32
窗口 _启动窗口 {
    文本 标签1 { 内容: "hi" }
}
"#;
        let errs = parse_ui_ez_for_target(src, Target::Android).unwrap_err();
        assert!(errs.iter().any(|d| d.message.contains("win32")));
    }

    #[test]
    fn normalizes_frosted_and_legacy_card_aliases_in_ui_ez() {
        let legacy_card = ["液", "态", "玻", "璃", "卡", "片"].concat();
        let src = format!(
            r#"
@后端: mobile
页面 主页面 {{
    毛玻璃卡片 新卡片 {{
        圆角: 24
        文本 t1 {{ 内容: "首选" }}
    }}
    {legacy_card} 旧卡片 {{
        圆角: 20
        文本 t2 {{ 内容: "旧名" }}
    }}
    半透明卡片 别名卡片 {{
        圆角: 16
        文本 t3 {{ 内容: "别名" }}
    }}
}}
"#
        );
        let doc = parse_ui_ez_for_target(&src, Target::Android).expect("parse ui.ez aliases");
        assert_eq!(doc.pages[0].children.len(), 3);
        for card in &doc.pages[0].children {
            assert_eq!(card.widget, "毛玻璃卡片");
            assert_eq!(card.children.len(), 1);
        }
    }
}
