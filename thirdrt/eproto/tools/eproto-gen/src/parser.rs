//! 递归下降 `.proto`（proto2 / proto3）语法解析器。

use crate::ast::*;
use crate::lexer::{tokenize, Token, TokenKind};

struct Parser {
    tokens: Vec<Token>,
    pos: usize,
}

impl Parser {
    fn new(tokens: Vec<Token>) -> Self {
        Self { tokens, pos: 0 }
    }

    fn peek(&self) -> &Token {
        self.tokens
            .get(self.pos)
            .unwrap_or_else(|| self.tokens.last().unwrap())
    }

    fn peek_offset(&self, delta: usize) -> &Token {
        self.tokens
            .get(self.pos + delta)
            .unwrap_or_else(|| self.tokens.last().unwrap())
    }

    fn next(&mut self) -> Token {
        let tok = self.peek().clone();
        if self.pos + 1 < self.tokens.len() {
            self.pos += 1;
        }
        tok
    }

    fn at_eof(&self) -> bool {
        matches!(self.peek().kind, TokenKind::Eof)
    }

    fn eat_symbol(&mut self, c: char) -> bool {
        if matches!(self.peek().kind, TokenKind::Symbol(ch) if ch == c) {
            self.next();
            true
        } else {
            false
        }
    }

    fn expect_symbol(&mut self, c: char) -> Result<(), String> {
        let t = self.next();
        match t.kind {
            TokenKind::Symbol(ch) if ch == c => Ok(()),
            _ => Err(format!(
                "第 {} 行第 {} 列：期望符号 '{}'，实际为 {:?}",
                t.line, t.col, c, t.kind
            )),
        }
    }

    fn expect_ident(&mut self) -> Result<String, String> {
        let t = self.next();
        match t.kind {
            TokenKind::Ident(s) => Ok(s),
            _ => Err(format!(
                "第 {} 行第 {} 列：期望标识符，实际为 {:?}",
                t.line, t.col, t.kind
            )),
        }
    }

    fn expect_str(&mut self) -> Result<String, String> {
        let t = self.next();
        match t.kind {
            TokenKind::StrLit(s) => Ok(s),
            _ => Err(format!(
                "第 {} 行第 {} 列：期望字符串字面量，实际为 {:?}",
                t.line, t.col, t.kind
            )),
        }
    }

    fn expect_i32(&mut self) -> Result<i32, String> {
        let t = self.next();
        match t.kind {
            TokenKind::IntLit(v) => i32::try_from(v).map_err(|_| {
                format!(
                    "第 {} 行第 {} 列：整数超出 32 位范围: {v}",
                    t.line, t.col
                )
            }),
            _ => Err(format!(
                "第 {} 行第 {} 列：期望整数，实际为 {:?}",
                t.line, t.col, t.kind
            )),
        }
    }

    fn peek_ident_eq(&self, kw: &str) -> bool {
        matches!(&self.peek().kind, TokenKind::Ident(s) if s == kw)
    }

    fn parse_qualified_name(&mut self) -> Result<String, String> {
        let mut out = String::new();
        if self.eat_symbol('.') {
            out.push('.');
        }
        out.push_str(&self.expect_ident()?);
        while self.eat_symbol('.') {
            out.push('.');
            out.push_str(&self.expect_ident()?);
        }
        Ok(out)
    }

    /// 跳过花括号平衡块 `{ ... }`（用于 option 聚合值或 extend/rpc 选项体）。
    fn skip_braced_block(&mut self) -> Result<(), String> {
        self.expect_symbol('{')?;
        let mut depth = 1usize;
        while !self.at_eof() && depth > 0 {
            match self.next().kind {
                TokenKind::Symbol('{') => depth += 1,
                TokenKind::Symbol('}') => depth -= 1,
                _ => {}
            }
        }
        if depth != 0 {
            return Err("未闭合的花括号块 '{'".to_string());
        }
        Ok(())
    }

    /// 跳过方括号选项列表 `[ ... ]`。
    fn skip_bracket_options(&mut self) -> Result<(), String> {
        if !self.eat_symbol('[') {
            return Ok(());
        }
        let mut depth = 1usize;
        while !self.at_eof() && depth > 0 {
            match self.next().kind {
                TokenKind::Symbol('[') => depth += 1,
                TokenKind::Symbol(']') => depth -= 1,
                _ => {}
            }
        }
        if depth != 0 {
            return Err("未闭合的方括号选项 '['".to_string());
        }
        Ok(())
    }

    /// 跳过直到 `;` 结束（正确穿越嵌套 `{ ... }`）。
    fn skip_until_semicolon(&mut self) -> Result<(), String> {
        while !self.at_eof() {
            match self.peek().kind {
                TokenKind::Symbol(';') => {
                    self.next();
                    return Ok(());
                }
                TokenKind::Symbol('{') => {
                    self.skip_braced_block()?;
                }
                _ => {
                    self.next();
                }
            }
        }
        Ok(())
    }

    fn parse_file(&mut self) -> Result<ProtoFile, String> {
        let mut file = ProtoFile::default();
        while !self.at_eof() {
            if self.eat_symbol(';') {
                continue;
            }
            let kw = self.expect_ident()?;
            match kw.as_str() {
                "syntax" | "edition" => {
                    self.expect_symbol('=')?;
                    file.syntax = self.expect_str()?;
                    self.expect_symbol(';')?;
                }
                "package" => {
                    file.package = self.parse_qualified_name()?;
                    self.expect_symbol(';')?;
                }
                "import" => {
                    if self.peek_ident_eq("public") || self.peek_ident_eq("weak") {
                        self.next();
                    }
                    let path = self.expect_str()?;
                    file.imports.push(path);
                    self.expect_symbol(';')?;
                }
                "option" => {
                    self.skip_until_semicolon()?;
                }
                "message" => {
                    file.messages.push(self.parse_message()?);
                }
                "enum" => {
                    file.enums.push(self.parse_enum()?);
                }
                "service" => {
                    file.services.push(self.parse_service()?);
                }
                "extend" => {
                    let _ = self.parse_qualified_name()?;
                    self.skip_braced_block()?;
                }
                other => {
                    return Err(format!(
                        "第 {} 行：未识别的顶层声明关键字 '{other}'",
                        self.peek().line
                    ));
                }
            }
        }
        Ok(file)
    }

    fn parse_message(&mut self) -> Result<MessageDef, String> {
        let name = self.expect_ident()?;
        self.expect_symbol('{')?;
        let mut msg = MessageDef {
            name,
            ..Default::default()
        };

        while !self.at_eof() {
            if self.eat_symbol('}') {
                return Ok(msg);
            }
            if self.eat_symbol(';') {
                continue;
            }
            if self.peek_ident_eq("message") {
                self.next();
                msg.nested_messages.push(self.parse_message()?);
                continue;
            }
            if self.peek_ident_eq("enum") {
                self.next();
                msg.nested_enums.push(self.parse_enum()?);
                continue;
            }
            if self.peek_ident_eq("option")
                || self.peek_ident_eq("reserved")
                || self.peek_ident_eq("extensions")
            {
                self.next();
                self.skip_until_semicolon()?;
                continue;
            }
            if self.peek_ident_eq("extend") {
                self.next();
                let _ = self.parse_qualified_name()?;
                self.skip_braced_block()?;
                continue;
            }
            if self.peek_ident_eq("oneof") {
                self.next();
                let oneof_name = self.expect_ident()?;
                self.expect_symbol('{')?;
                while !self.at_eof() && !self.eat_symbol('}') {
                    if self.eat_symbol(';') {
                        continue;
                    }
                    if self.peek_ident_eq("option") {
                        self.next();
                        self.skip_until_semicolon()?;
                        continue;
                    }
                    let mut f = self.parse_field(FieldLabel::None)?;
                    f.oneof_group = Some(oneof_name.clone());
                    msg.fields.push(f);
                }
                continue;
            }
            if self.peek_ident_eq("map") && matches!(self.peek_offset(1).kind, TokenKind::Symbol('<')) {
                msg.map_fields.push(self.parse_map_field()?);
                continue;
            }

            let label = if self.peek_ident_eq("repeated") {
                self.next();
                FieldLabel::Repeated
            } else if self.peek_ident_eq("optional") {
                self.next();
                FieldLabel::Optional
            } else if self.peek_ident_eq("required") {
                self.next();
                FieldLabel::Required
            } else {
                FieldLabel::None
            };
            msg.fields.push(self.parse_field(label)?);
        }

        Err(format!("message '{}' 缺少闭合 '}}'", msg.name))
    }

    fn parse_map_field(&mut self) -> Result<MapFieldDef, String> {
        let _ = self.expect_ident()?; // "map"
        self.expect_symbol('<')?;
        let key_type = self.parse_qualified_name()?;
        self.expect_symbol(',')?;
        let value_type = self.parse_qualified_name()?;
        self.expect_symbol('>')?;
        let name = self.expect_ident()?;
        self.expect_symbol('=')?;
        let number = self.expect_i32()?;
        self.skip_bracket_options()?;
        self.expect_symbol(';')?;
        Ok(MapFieldDef {
            key_type,
            value_type,
            name,
            number,
        })
    }

    fn parse_field(&mut self, label: FieldLabel) -> Result<FieldDef, String> {
        let field_type = self.parse_qualified_name()?;
        let name = self.expect_ident()?;
        self.expect_symbol('=')?;
        let number = self.expect_i32()?;
        self.skip_bracket_options()?;
        self.expect_symbol(';')?;
        Ok(FieldDef {
            label,
            field_type,
            name,
            number,
            oneof_group: None,
        })
    }

    fn parse_enum(&mut self) -> Result<EnumDef, String> {
        let name = self.expect_ident()?;
        self.expect_symbol('{')?;
        let mut en = EnumDef {
            name,
            values: Vec::new(),
        };
        while !self.at_eof() {
            if self.eat_symbol('}') {
                return Ok(en);
            }
            if self.eat_symbol(';') {
                continue;
            }
            if self.peek_ident_eq("option") || self.peek_ident_eq("reserved") {
                self.next();
                self.skip_until_semicolon()?;
                continue;
            }
            let val_name = self.expect_ident()?;
            self.expect_symbol('=')?;
            let number = self.expect_i32()?;
            self.skip_bracket_options()?;
            self.expect_symbol(';')?;
            en.values.push(EnumValueDef {
                name: val_name,
                number,
            });
        }
        Err(format!("enum '{}' 缺少闭合 '}}'", en.name))
    }

    fn parse_service(&mut self) -> Result<ServiceDef, String> {
        let name = self.expect_ident()?;
        self.expect_symbol('{')?;
        let mut svc = ServiceDef {
            name,
            rpcs: Vec::new(),
        };
        while !self.at_eof() {
            if self.eat_symbol('}') {
                return Ok(svc);
            }
            if self.eat_symbol(';') {
                continue;
            }
            if self.peek_ident_eq("option") {
                self.next();
                self.skip_until_semicolon()?;
                continue;
            }
            let kw = self.expect_ident()?;
            if kw != "rpc" {
                return Err(format!(
                    "service '{}' 中期望 'rpc'，实际为 '{kw}'",
                    svc.name
                ));
            }
            let rpc_name = self.expect_ident()?;
            self.expect_symbol('(')?;
            let req_stream = if self.peek_ident_eq("stream") {
                self.next();
                true
            } else {
                false
            };
            let req_type = self.parse_qualified_name()?;
            self.expect_symbol(')')?;

            let returns_kw = self.expect_ident()?;
            if returns_kw != "returns" {
                return Err(format!(
                    "rpc '{rpc_name}' 期望 'returns'，实际为 '{returns_kw}'"
                ));
            }
            self.expect_symbol('(')?;
            let resp_stream = if self.peek_ident_eq("stream") {
                self.next();
                true
            } else {
                false
            };
            let resp_type = self.parse_qualified_name()?;
            self.expect_symbol(')')?;

            if matches!(self.peek().kind, TokenKind::Symbol('{')) {
                self.skip_braced_block()?;
                let _ = self.eat_symbol(';');
            } else {
                self.expect_symbol(';')?;
            }

            svc.rpcs.push(RpcDef {
                name: rpc_name,
                req_stream,
                req_type,
                resp_stream,
                resp_type,
            });
        }
        Err(format!("service '{}' 缺少闭合 '}}'", svc.name))
    }
}

pub fn parse_proto(src: &str) -> Result<ProtoFile, String> {
    let tokens = tokenize(src)?;
    let mut parser = Parser::new(tokens);
    parser.parse_file()
}
