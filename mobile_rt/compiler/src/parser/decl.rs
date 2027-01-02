//! Top-level declaration table parsing (`.程序集`, `.类`, `.全局变量`, `.程序集变量`, `.常量`, `.数据类型`, `.子程序`).

use crate::ast::{
    AssemblyDecl, Attribute, ConstDecl, DataTypeDecl, DataTypeMember, Expr, Param, Program,
    Subroutine, TypeName, VarDecl,
};
use crate::lexer::TokenKind;
use crate::span::Span;

use super::attr::is_known_shorthand_at_attr;
use super::Parser;

impl<'a> Parser<'a> {
    pub(super) fn parse_program(&mut self) -> Program {
        let mut program = Program {
            version: None,
            app_name: String::new(),
            package_name: String::new(),
            has_explicit_app_name: false,
            has_explicit_package_name: false,
            assembly_name: None,
            assemblies: Vec::new(),
            imports: Vec::new(),
            external_bindings: Vec::new(),
            globals: Vec::new(),
            assembly_vars: Vec::new(),
            constants: Vec::new(),
            data_types: Vec::new(),
            states: Vec::new(),
            subroutines: Vec::new(),
            pages: Vec::new(),
        };

        let mut pending_attrs: Vec<Attribute> = Vec::new();

        self.skip_newlines();
        while !self.is_eof() {
            match self.peek_kind() {
                TokenKind::Dot => {
                    let dot_span = self.advance().span;
                    let Some((kw, kw_span)) = self.expect_ident(
                        "期望指令名称（如 版本 / 程序集 / 全局变量 / 程序集变量 / 数据类型 / 常量 / 子程序）",
                    ) else {
                        self.skip_to_next_line();
                        continue;
                    };
                    let header_span = dot_span.merge(kw_span);
                    match kw.as_str() {
                        "版本" => {
                            self.flush_unexpected_pending_attrs(&mut pending_attrs, ".版本");
                            if let Some(ver) = self.parse_version_number() {
                                program.version = Some(ver);
                            }
                            self.consume_line_end();
                        }
                        "移动程序" => {
                            self.flush_unexpected_pending_attrs(&mut pending_attrs, ".移动程序");
                            self.parse_mobile_app_header(&mut program);
                            self.consume_line_end();
                        }
                        "程序集" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(asm) = self.parse_assembly_decl(header_span, false, attrs) {
                                if program.assembly_name.is_none() {
                                    program.assembly_name = Some(asm.name.clone());
                                }
                                program.assemblies.push(asm);
                            }
                        }
                        "类" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(cls) = self.parse_assembly_decl(header_span, true, attrs) {
                                if program.assembly_name.is_none() {
                                    program.assembly_name = Some(cls.name.clone());
                                }
                                program.assemblies.push(cls);
                            }
                        }
                        "引用支持库" | "支持库" => {
                            self.flush_unexpected_pending_attrs(&mut pending_attrs, ".引用支持库");
                            loop {
                                if let Some(lib_name) = self.parse_dotted_or_string_name("支持库名称") {
                                    program.imports.push(lib_name);
                                }
                                if !self.eat(&TokenKind::Comma) {
                                    break;
                                }
                            }
                            self.consume_line_end();
                        }
                        "引用外部库" => {
                            self.flush_unexpected_pending_attrs(&mut pending_attrs, ".引用外部库");
                            if let Some(decl) = self.parse_external_binding_decl(header_span) {
                                program.external_bindings.push(decl);
                            }
                            self.consume_line_end();
                        }
                        "全局变量" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(var) = self.parse_var_decl(header_span, "全局变量", attrs) {
                                program.globals.push(var);
                            }
                        }
                        "程序集变量" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(var) = self.parse_var_decl(header_span, "程序集变量", attrs) {
                                program.assembly_vars.push(var);
                            }
                        }
                        "常量" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(c) = self.parse_const_decl(header_span, attrs) {
                                program.constants.push(c);
                            }
                        }
                        "数据类型" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(dt) = self.parse_data_type_decl(header_span, attrs) {
                                program.data_types.push(dt);
                            }
                        }
                        "子程序" => {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(sub) = self.parse_subroutine(header_span, attrs) {
                                program.subroutines.push(sub);
                            }
                        }
                        "属性" => {
                            self.error(
                                "'.属性' 必须紧跟在目标声明头（如 .程序集 / .全局变量 / .程序集变量 / .数据类型 / .成员 / .常量 / .子程序 / .参数 / .局部变量）之后",
                                Some(header_span),
                                None,
                            );
                            self.skip_to_next_line();
                        }
                        other => {
                            self.error(
                                format!("未知的顶层指令 '.{other}'"),
                                Some(header_span),
                                Some(
                                    "合法顶层指令: .版本 / .移动程序 / .程序集 / .类 / .引用支持库 / .引用外部库 / .全局变量 / .程序集变量 / .常量 / .数据类型 / .子程序",
                                ),
                            );
                            self.skip_to_next_line();
                        }
                    }
                }
                TokenKind::At => {
                    let at_span = self.advance().span;
                    let Some((kw, kw_span)) = self.expect_ident(
                        "期望声明或属性关键字（如 状态 / 页面 / 启用条件 / 异步 / 可错误）",
                    ) else {
                        self.skip_to_next_line();
                        continue;
                    };
                    let header_span = at_span.merge(kw_span);
                    match kw.as_str() {
                        "页面" => {
                            self.flush_unexpected_pending_attrs(&mut pending_attrs, "@页面");
                            if let Some(page) = self.parse_page_decl(header_span) {
                                program.pages.push(page);
                            }
                        }
                        "状态"
                            if !self.is_at_line_end()
                                && !matches!(
                                    self.peek_kind(),
                                    TokenKind::Comma | TokenKind::LParen | TokenKind::Bool(_)
                                ) =>
                        {
                            let attrs = std::mem::take(&mut pending_attrs);
                            if let Some(mut state) = self.parse_state_decl(header_span, attrs) {
                                self.consume_line_end();
                                self.collect_trailing_attrs(&mut state.attrs);
                                program.states.push(state);
                            } else {
                                self.skip_to_next_line();
                            }
                        }
                        other if is_known_shorthand_at_attr(other) => {
                            let attr = self.parse_shorthand_at_attr(other, header_span);
                            pending_attrs.push(attr);
                        }
                        other => {
                            self.error(
                                format!("未知的顶层注解 '@{other}'"),
                                Some(header_span),
                                Some("合法顶层注解: @状态 / @页面 / @启用条件 / @异步 / @可错误 / @对齐长度 / @易包"),
                            );
                            self.skip_to_next_line();
                        }
                    }
                }
                _ => {
                    let tok = self.peek().clone();
                    self.error(
                        format!("顶层出现未预期的语法元素: {:?}", tok.kind),
                        Some(tok.span),
                        Some(
                            "顶层仅允许 .版本 / .移动程序 / .程序集 / .类 / .引用支持库 / .引用外部库 / .全局变量 / .程序集变量 / .常量 / .数据类型 / @状态 / .子程序 / @页面",
                        ),
                    );
                    self.skip_to_next_line();
                }
            }
            self.skip_newlines();
        }

        if let Some(unattached) = pending_attrs.first() {
            self.error(
                format!("属性 '@{}' 后缺少要修饰的目标声明", unattached.name),
                Some(unattached.span),
                None,
            );
        }

        if program.app_name.is_empty() {
            program.app_name = "OpenEasyMobileApp".to_string();
        }
        if program.package_name.is_empty() {
            program.package_name = "com.openeasy.mobile.generated".to_string();
        }
        program
    }

    fn parse_version_number(&mut self) -> Option<i64> {
        match self.peek_kind().clone() {
            TokenKind::Int(v) => {
                self.advance();
                Some(v)
            }
            TokenKind::Float(v, _) => {
                self.advance();
                Some(v as i64)
            }
            _ => {
                let span = self.peek().span;
                self.error("'.版本' 后期望整数版本号（例如 '.版本 2'）", Some(span), None);
                None
            }
        }
    }

    fn parse_mobile_app_header(&mut self, program: &mut Program) {
        if let Some(name) = self.parse_dotted_or_string_name("应用名称") {
            program.app_name = name;
            program.has_explicit_app_name = true;
        } else {
            return;
        }
        if self.eat(&TokenKind::Comma) {
            if let Some(pkg) = self.parse_dotted_or_string_name("包名") {
                program.package_name = pkg;
                program.has_explicit_package_name = true;
            }
        }
    }

    /// Parse `.程序集 名称, [保留], [公开], [备注]` or `.类 名称, [基类], [公开], [备注]`.
    fn parse_assembly_decl(
        &mut self,
        header_span: Span,
        is_class: bool,
        mut attrs: Vec<Attribute>,
    ) -> Option<AssemblyDecl> {
        let kw = if is_class { ".类" } else { ".程序集" };
        let Some((name, name_span)) = self.expect_ident(&format!("'{kw}' 后期望名称")) else {
            self.skip_to_next_line();
            return None;
        };
        let mut base_class = None;
        let mut is_public = false;

        if self.eat(&TokenKind::Comma) {
            if let Some((col2, _)) = self.try_ident() {
                if matches!(col2.as_str(), "公开" | "私有") {
                    is_public = col2 == "公开";
                } else if is_class {
                    base_class = Some(col2);
                }
            }
            if self.eat(&TokenKind::Comma) {
                if let Some((vis, _)) = self.try_ident() {
                    if vis == "公开" {
                        is_public = true;
                    }
                }
            }
            self.skip_to_next_line();
        } else {
            self.skip_to_next_line();
        }

        self.collect_trailing_attrs(&mut attrs);
        Some(AssemblyDecl {
            name,
            is_class,
            base_class,
            is_public,
            attrs,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    /// Parse `.全局变量` or `.程序集变量` (5-column standard form + optional inline value compatibility).
    fn parse_var_decl(
        &mut self,
        header_span: Span,
        kw: &str,
        mut attrs: Vec<Attribute>,
    ) -> Option<VarDecl> {
        let Some((name, name_span)) = self.expect_ident(&format!("'.{kw}' 后期望变量名")) else {
            self.skip_to_next_line();
            return None;
        };
        let mut ty = TypeName::Int;
        let mut end_span = header_span.merge(name_span);
        let mut is_public = false;
        let mut array_bounds = Vec::new();
        let mut init = None;

        if self.eat(&TokenKind::Comma) {
            if let Some((ty_ident, ty_span)) = self.try_ident() {
                ty = TypeName::from_zh(&ty_ident);
                end_span = end_span.merge(ty_span);
            } else if !matches!(self.peek_kind(), TokenKind::Comma) && !self.is_at_line_end() {
                let span = self.peek().span;
                self.error(format!("'.{kw}' 第二列期望变量类型"), Some(span), None);
                self.skip_to_next_line();
                return None;
            }

            if self.eat(&TokenKind::Comma) {
                // Column 3: [公开|私有] (or empty `,`), or inline initializer compatibility
                let has_standard_col3 = if matches!(self.peek_kind(), TokenKind::Comma) || self.is_at_line_end() {
                    true
                } else if self.eat_ident("公开") {
                    is_public = true;
                    true
                } else if self.eat_ident("私有") {
                    true
                } else {
                    false
                };

                if has_standard_col3 {
                    if self.eat(&TokenKind::Comma) {
                        // Column 4: ["数组维度"]
                        if let TokenKind::Str(bounds_str) = self.peek_kind().clone() {
                            let b_span = self.advance().span;
                            array_bounds = self.parse_array_bounds(&bounds_str, b_span);
                        }
                        // Column 5: [备注]
                        if self.eat(&TokenKind::Comma) {
                            self.skip_to_next_line();
                        } else {
                            self.consume_line_end();
                        }
                    } else {
                        self.consume_line_end();
                    }
                } else {
                    init = self.parse_expr();
                    self.consume_line_end();
                }
            } else {
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        self.collect_trailing_attrs(&mut attrs);
        Some(VarDecl {
            name,
            ty,
            is_public,
            array_bounds,
            init,
            attrs,
            span: end_span,
            source_file: None,
        })
    }

    /// Parse `.常量 名称, [值], [公开], [备注]`.
    fn parse_const_decl(
        &mut self,
        header_span: Span,
        mut attrs: Vec<Attribute>,
    ) -> Option<ConstDecl> {
        let Some((name, name_span)) = self.expect_ident("'.常量' 后期望常量名") else {
            self.skip_to_next_line();
            return None;
        };
        let mut is_public = false;
        let value = if self.eat(&TokenKind::Comma) {
            let val = if matches!(self.peek_kind(), TokenKind::Comma) || self.is_at_line_end() {
                Expr::StringLit(String::new(), name_span)
            } else {
                match self.parse_expr() {
                    Some(v) => v,
                    None => {
                        self.skip_to_next_line();
                        return None;
                    }
                }
            };
            if self.eat(&TokenKind::Comma) {
                if self.eat_ident("公开") {
                    is_public = true;
                } else {
                    let _ = self.eat_ident("私有");
                }
                if self.eat(&TokenKind::Comma) {
                    self.skip_to_next_line();
                } else {
                    self.consume_line_end();
                }
            } else {
                self.consume_line_end();
            }
            val
        } else {
            self.consume_line_end();
            Expr::StringLit(String::new(), name_span)
        };

        self.collect_trailing_attrs(&mut attrs);
        Some(ConstDecl {
            name,
            value,
            is_public,
            attrs,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    /// Parse `.数据类型 名称, [公开], [备注]` followed by `.成员` rows.
    fn parse_data_type_decl(
        &mut self,
        header_span: Span,
        mut attrs: Vec<Attribute>,
    ) -> Option<DataTypeDecl> {
        let Some((name, name_span)) = self.expect_ident("'.数据类型' 后期望类型名称") else {
            self.skip_to_next_line();
            return None;
        };
        let mut is_public = false;
        if self.eat(&TokenKind::Comma) {
            if self.eat_ident("公开") {
                is_public = true;
            } else {
                let _ = self.eat_ident("私有");
            }
            if self.eat(&TokenKind::Comma) {
                self.skip_to_next_line();
            } else {
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        self.collect_trailing_attrs(&mut attrs);

        let mut members = Vec::new();
        let mut pending_member_attrs = Vec::new();
        self.skip_newlines();
        while !self.is_eof() {
            if self.peek_dot_keyword("成员") {
                let m_dot = self.advance().span;
                self.advance(); // `成员`
                let m_attrs = std::mem::take(&mut pending_member_attrs);
                if let Some(member) = self.parse_data_type_member(m_dot, m_attrs) {
                    members.push(member);
                }
                self.skip_newlines();
                continue;
            }
            if matches!(self.peek_kind(), TokenKind::At)
                && matches!(self.peek_n_kind(1), TokenKind::Ident(s) if is_known_shorthand_at_attr(s))
            {
                // Look ahead to see if this `@attr` precedes a `.成员` or a new top-level declaration
                let saved = self.pos;
                let at_span = self.advance().span;
                let (kw, kw_span) = self.try_ident().expect("checked Ident");
                let attr = self.parse_shorthand_at_attr(&kw, at_span.merge(kw_span));
                self.skip_newlines();
                if self.peek_dot_keyword("成员") {
                    pending_member_attrs.push(attr);
                    continue;
                } else {
                    self.pos = saved;
                    break;
                }
            }
            if self.is_at_top_level_header() {
                break;
            }
            let tok = self.peek().clone();
            self.error(
                format!("'.数据类型 {name}' 内部期望 '.成员' 声明，实际遇到 {:?}", tok.kind),
                Some(tok.span),
                None,
            );
            self.skip_to_next_line();
        }

        Some(DataTypeDecl {
            name,
            is_public,
            attrs,
            members,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    fn parse_data_type_member(
        &mut self,
        start_span: Span,
        mut attrs: Vec<Attribute>,
    ) -> Option<DataTypeMember> {
        let Some((name, name_span)) = self.expect_ident("'.成员' 后期望成员名称") else {
            self.skip_to_next_line();
            return None;
        };
        if !self.eat(&TokenKind::Comma) {
            let span = self.peek().span;
            self.error(
                format!("成员 '{name}' 缺少逗号与类型"),
                Some(span),
                Some("格式: .成员 名称, 类型 [, 传址] [, \"数组维度\"] [, 备注]"),
            );
            self.skip_to_next_line();
            return None;
        }
        let Some((ty_ident, ty_span)) = self.expect_ident("期望成员数据类型") else {
            self.skip_to_next_line();
            return None;
        };
        let ty = TypeName::from_zh(&ty_ident);
        let mut is_by_ref = false;
        let mut array_bounds = Vec::new();

        if self.eat(&TokenKind::Comma) {
            if self.eat_ident("传址") || self.eat_ident("参考") {
                is_by_ref = true;
            }
            if self.eat(&TokenKind::Comma) {
                if let TokenKind::Str(bounds_str) = self.peek_kind().clone() {
                    let b_span = self.advance().span;
                    array_bounds = self.parse_array_bounds(&bounds_str, b_span);
                }
                if self.eat(&TokenKind::Comma) {
                    self.skip_to_next_line();
                } else {
                    self.consume_line_end();
                }
            } else {
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        self.collect_trailing_attrs(&mut attrs);
        Some(DataTypeMember {
            name,
            ty,
            is_by_ref,
            array_bounds,
            attrs,
            span: start_span.merge(name_span).merge(ty_span),
        })
    }

    fn parse_subroutine(
        &mut self,
        header_span: Span,
        mut attrs: Vec<Attribute>,
    ) -> Option<Subroutine> {
        let (name, name_span) = self.expect_ident("'.子程序' 后期望子程序名称")?;
        let mut return_type = None;
        let mut is_public = false;

        if self.eat(&TokenKind::Comma) {
            if let Some((ty_ident, _)) = self.try_ident() {
                if matches!(ty_ident.as_str(), "公开" | "私有") {
                    is_public = ty_ident == "公开";
                } else {
                    return_type = Some(TypeName::from_zh(&ty_ident));
                }
                if self.eat(&TokenKind::Comma) {
                    if let Some((vis, _)) = self.try_ident() {
                        if vis == "公开" {
                            is_public = true;
                        }
                    }
                }
            } else if self.eat(&TokenKind::Comma) {
                if let Some((vis, _)) = self.try_ident() {
                    if vis == "公开" {
                        is_public = true;
                    }
                }
            }
            if self.eat(&TokenKind::Comma) {
                self.skip_to_next_line();
            } else {
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        self.collect_trailing_attrs(&mut attrs);

        let mut params = Vec::new();
        let mut body = Vec::new();

        self.skip_newlines();
        while !self.is_eof() && !self.is_at_top_level_header() {
            if self.peek_dot_keyword("参数") {
                let p_start = self.advance().span;
                self.advance(); // `参数`
                if let Some(param) = self.parse_param_decl(p_start) {
                    params.push(param);
                }
                self.skip_newlines();
                continue;
            }

            if let Some(stmt) = self.parse_stmt() {
                body.push(stmt);
            }
            self.skip_newlines();
        }

        Some(Subroutine {
            name,
            return_type,
            is_public,
            attrs,
            params,
            body,
            span: header_span.merge(name_span),
            source_file: None,
        })
    }

    fn parse_param_decl(&mut self, p_start: Span) -> Option<Param> {
        let Some((p_name, p_span)) = self.expect_ident("'.参数' 后期望参数名") else {
            self.skip_to_next_line();
            return None;
        };
        if !self.eat(&TokenKind::Comma) {
            let span = self.peek().span;
            self.error(
                format!("参数 '{p_name}' 缺少逗号与类型"),
                Some(span),
                Some("格式: .参数 名称, 类型 [, 参考 可空 数组] [, 备注]"),
            );
            self.skip_to_next_line();
            return None;
        }
        let Some((ty_ident, ty_span)) = self.expect_ident("期望参数类型") else {
            self.skip_to_next_line();
            return None;
        };
        let mut is_by_ref = false;
        let mut is_nullable = false;
        let mut is_array = false;

        if self.eat(&TokenKind::Comma) {
            while let Some((flag, f_span)) = self.try_ident() {
                match flag.as_str() {
                    "参考" | "传址" => is_by_ref = true,
                    "可空" => is_nullable = true,
                    "数组" => is_array = true,
                    other => {
                        self.error(
                            format!("未知的参数修饰符 '{other}'（支持: 参考 / 传址 / 可空 / 数组）"),
                            Some(f_span),
                            None,
                        );
                    }
                }
            }
            if self.eat(&TokenKind::Comma) {
                self.skip_to_next_line();
            } else {
                self.consume_line_end();
            }
        } else {
            self.consume_line_end();
        }

        let mut attrs = Vec::new();
        self.collect_trailing_attrs(&mut attrs);

        Some(Param {
            name: p_name,
            ty: TypeName::from_zh(&ty_ident),
            is_by_ref,
            is_nullable,
            is_array,
            attrs,
            span: p_start.merge(p_span).merge(ty_span),
        })
    }
}
