//! Recursive-descent parser for unified Easy (`*.ez` and legacy `.e.txt`) source files.

mod attr;
mod decl;
mod stmt;
mod ui_expr;

use crate::ast::{Expr, Program};
use crate::lexer::{Token, TokenKind};
use crate::span::{Diagnostic, Span};

/// Parse a token stream (from [`crate::lexer::tokenize`]) into a typed [`Program`].
pub fn parse(tokens: &[Token]) -> Result<Program, Vec<Diagnostic>> {
    let mut parser = Parser {
        tokens,
        pos: 0,
        diagnostics: Vec::new(),
    };
    let program = parser.parse_program();
    if parser.diagnostics.is_empty() {
        Ok(program)
    } else {
        Err(parser.diagnostics)
    }
}

/// Parse a single expression starting at `*pos` in `tokens` (reused by `ui_ez`).
pub(crate) fn parse_expr_from_cursor(
    tokens: &[Token],
    pos: &mut usize,
    diagnostics: &mut Vec<Diagnostic>,
) -> Option<Expr> {
    let mut parser = Parser {
        tokens,
        pos: *pos,
        diagnostics: Vec::new(),
    };
    let expr = parser.parse_expr();
    *pos = parser.pos;
    diagnostics.extend(parser.diagnostics);
    expr
}

pub(super) struct Parser<'a> {
    pub(super) tokens: &'a [Token],
    pub(super) pos: usize,
    pub(super) diagnostics: Vec<Diagnostic>,
}

impl<'a> Parser<'a> {
    pub(super) fn peek(&self) -> &Token {
        self.tokens
            .get(self.pos)
            .unwrap_or_else(|| self.tokens.last().expect("tokens always ends with Eof"))
    }

    pub(super) fn peek_kind(&self) -> &TokenKind {
        &self.peek().kind
    }

    pub(super) fn peek_n_kind(&self, offset: usize) -> &TokenKind {
        self.tokens
            .get(self.pos + offset)
            .map(|t| &t.kind)
            .unwrap_or(&TokenKind::Eof)
    }

    pub(super) fn advance(&mut self) -> &Token {
        let idx = self.pos;
        if self.pos + 1 < self.tokens.len() {
            self.pos += 1;
        }
        &self.tokens[idx]
    }

    pub(super) fn is_eof(&self) -> bool {
        matches!(self.peek_kind(), TokenKind::Eof)
    }

    pub(super) fn is_at_line_end(&self) -> bool {
        matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof)
    }

    pub(super) fn eat(&mut self, expected: &TokenKind) -> bool {
        if self.peek_kind() == expected {
            self.advance();
            true
        } else {
            false
        }
    }

    pub(super) fn try_ident(&mut self) -> Option<(String, Span)> {
        if let TokenKind::Ident(s) = self.peek_kind().clone() {
            let span = self.advance().span;
            Some((s, span))
        } else {
            None
        }
    }

    pub(super) fn expect_ident(&mut self, msg: &str) -> Option<(String, Span)> {
        if let Some(pair) = self.try_ident() {
            Some(pair)
        } else {
            let span = self.peek().span;
            self.error(msg, Some(span), None);
            None
        }
    }

    pub(super) fn peek_ident(&self, kw: &str) -> bool {
        matches!(self.peek_kind(), TokenKind::Ident(s) if s == kw)
    }

    pub(super) fn eat_ident(&mut self, kw: &str) -> bool {
        if self.peek_ident(kw) {
            self.advance();
            true
        } else {
            false
        }
    }

    pub(super) fn peek_dot_keyword(&self, kw: &str) -> bool {
        matches!(self.peek_kind(), TokenKind::Dot)
            && matches!(self.peek_n_kind(1), TokenKind::Ident(s) if s == kw)
    }

    pub(super) fn peek_at_keyword(&self, kw: &str) -> bool {
        matches!(self.peek_kind(), TokenKind::At)
            && matches!(self.peek_n_kind(1), TokenKind::Ident(s) if s == kw)
    }

    pub(super) fn is_at_top_level_header(&self) -> bool {
        if matches!(self.peek_kind(), TokenKind::Dot) {
            matches!(
                self.peek_n_kind(1),
                TokenKind::Ident(s)
                    if matches!(
                        s.as_str(),
                        "版本"
                            | "移动程序"
                            | "程序集"
                            | "类"
                            | "引用支持库"
                            | "支持库"
                            | "引用外部库"
                            | "全局变量"
                            | "程序集变量"
                            | "常量"
                            | "数据类型"
                            | "子程序"
                    )
            )
        } else if matches!(self.peek_kind(), TokenKind::At) {
            matches!(
                self.peek_n_kind(1),
                TokenKind::Ident(s)
                    if matches!(s.as_str(), "状态" | "页面") || attr::is_known_shorthand_at_attr(s)
            )
        } else {
            false
        }
    }

    pub(super) fn skip_newlines(&mut self) {
        while matches!(self.peek_kind(), TokenKind::Newline) {
            self.advance();
        }
    }

    pub(super) fn consume_line_end(&mut self) {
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

    pub(super) fn skip_to_next_line(&mut self) {
        while !matches!(self.peek_kind(), TokenKind::Newline | TokenKind::Eof) {
            self.advance();
        }
        self.skip_newlines();
    }

    pub(super) fn recover_in_parens(&mut self) {
        while !self.is_eof() && !matches!(self.peek_kind(), TokenKind::RParen | TokenKind::Comma) {
            self.advance();
        }
    }

    pub(super) fn error(&mut self, msg: impl Into<String>, span: Option<Span>, hint: Option<&str>) {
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
    use crate::lexer::tokenize;

    #[test]
    fn parses_complete_program_with_subroutines_and_ui_tree() {
        let src = "\
.版本 2
.移动程序 体态打卡助手, com.openeasy.mobile.generated
.引用支持库 openeasy_mobile_core

@状态 深色模式, 逻辑型, 假
@状态 综合评分, 整数型, 92
@状态 头倾角, 小数型, 2.4

.子程序 初始化
    .局部变量 次数, 整数型, 3
    .局部变量 索引, 整数型
    计次循环首 (次数, 索引)
        如果真 (索引 ＝ 3)
            综合评分 ＝ 95
        如果真结束
    计次循环尾 ()

.子程序 切换主题
    如果 (深色模式)
        深色模式 ＝ 假
    否则
        深色模式 ＝ 真
    如果结束

@页面 主页面
    滚动区域 (内边距 ＝ 16, 间距 ＝ 14)
        毛玻璃卡片 (圆角 ＝ 24, 内边距 ＝ 16)
            文本 (内容 ＝ “体态打卡助手”, 样式 ＝ “标题”)
            胶囊标签 (文字 ＝ “切换主题”, 高亮 ＝ 深色模式, 点击 ＝ 切换主题)
        结束毛玻璃卡片
    结束滚动区域
@结束页面
";
        let tokens = tokenize(src).expect("lex");
        let prog = parse(&tokens).expect("parse");
        assert_eq!(prog.version, Some(2));
        assert_eq!(prog.app_name, "体态打卡助手");
        assert_eq!(prog.package_name, "com.openeasy.mobile.generated");
        assert_eq!(prog.imports, vec!["openeasy_mobile_core"]);
        assert_eq!(prog.states.len(), 3);
        assert_eq!(prog.subroutines.len(), 2);
        assert_eq!(prog.pages.len(), 1);
        assert_eq!(prog.pages[0].children.len(), 1);
        assert_eq!(prog.pages[0].children[0].widget, "滚动区域");
        assert_eq!(prog.pages[0].children[0].children[0].widget, "毛玻璃卡片");
        assert_eq!(prog.pages[0].children[0].children[0].children.len(), 2);
    }

    #[test]
    fn maps_legacy_card_widget_aliases_silently() {
        let legacy_card = ["液", "态", "玻", "璃", "卡", "片"].concat();
        let legacy_short = ["液", "态", "玻", "璃"].concat();
        let src = format!(
            "\
.版本 2
@页面 主页面
    {legacy_card} (圆角 ＝ 24)
        文本 (内容 ＝ “旧名兼容”)
    结束{legacy_card}
    半透明卡片 (圆角 ＝ 16)
        文本 (内容 ＝ “别名兼容”)
    结束半透明卡片
    {legacy_short} (圆角 ＝ 12)
        文本 (内容 ＝ “简写兼容”)
    结束{legacy_short}
@结束页面
"
        );
        let tokens = tokenize(&src).expect("lex");
        let prog = parse(&tokens).expect("parse legacy aliases");
        assert_eq!(prog.pages[0].children.len(), 3);
        for child in &prog.pages[0].children {
            assert_eq!(child.widget, "毛玻璃卡片");
            assert_eq!(child.children.len(), 1);
        }
    }

    #[test]
    fn parses_standard_easy_declaration_tables_attributes_try_catch_and_compound_ops() {
        let src = "\
.版本 2
.类 订单服务, , 公开, 订单核心类
    .属性 易包, 核心.业务

.常量 最大重试, 3, 公开, 重试上限
.全局变量 全局配置, 文本型, 公开, , 应用配置
    .属性 @启用条件, 安卓
.程序集变量 内部计数, 整数型, 公开
    .属性 状态, 真

.数据类型 用户模型, 公开, JSON 映射结构
    .成员 姓名, 文本型
        .属性 JSON名, user_name
    .成员 分数, 整数型

.子程序 校验金额, 整数型, 公开, 校验订单金额
    .属性 可错误, 真
    .参数 金额, 整数型, 参考 可空, 订单金额
    如果真 (金额 <= 0)
        返回错误 (“无效金额”, 400)
    如果真结束
    返回 (金额)

.子程序 提交订单
    .属性 异步
    .局部变量 实付, 整数型, 静态, \"0\", 静态缓存
    .局部变量 计数, 整数型, 1
    .尝试
        计数 += 校验金额 (-5)
        计数 *= 2
    .出错 (错误)
        全局配置 ＝ 错误.信息
    .尝试结束
";
        let tokens = tokenize(src).expect("lex");
        let prog = parse(&tokens).expect("parse unified Easy syntax");
        assert_eq!(prog.assemblies.len(), 1);
        assert!(prog.assemblies[0].is_class);
        assert_eq!(prog.constants.len(), 1);
        assert_eq!(prog.globals.len(), 1);
        assert_eq!(prog.assembly_vars.len(), 1);
        assert!(prog.assembly_vars[0].is_reactive_state());
        assert_eq!(prog.data_types.len(), 1);
        assert_eq!(prog.data_types[0].members.len(), 2);
        assert_eq!(prog.subroutines.len(), 2);
        assert!(prog.subroutines[0].is_fallible());
        assert!(prog.subroutines[1].has_explicit_async_attr());
        assert_eq!(prog.total_attribute_count(), 6);
    }
}
