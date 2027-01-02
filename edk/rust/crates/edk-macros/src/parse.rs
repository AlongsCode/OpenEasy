//! Attribute and function parameter parsers for `#[edk_cmd(...)]`.

use proc_macro::{Delimiter, Group, Spacing, TokenStream, TokenTree};

#[derive(Default)]
pub(crate) struct CmdAttrs {
    pub name_lit: Option<String>,
    pub eg_lit: Option<String>,
    pub explain_lit: Option<String>,
    pub symbol_lit: Option<String>,
    pub const_name_ident: Option<String>,
    pub category_expr: Option<String>,
    pub state_expr: Option<String>,
    pub os_expr: Option<String>,
    pub level_expr: Option<String>,
    pub reserved_expr: Option<String>,
    pub bitmap_expr: Option<(String, String)>,
    pub owner_type_expr: Option<String>,
    pub arg_overrides: Vec<(Option<String>, String, String)>,
}

pub(crate) struct ParsedParam {
    pub kept_attrs: String,
    pub pat_str: String,
    pub ident_name: String,
    pub raw_ty: String,
    pub static_ty: String,
    pub arg_name_lit: Option<String>,
    pub arg_explain_lit: Option<String>,
    pub arg_state_expr: Option<String>,
    pub arg_bitmap_expr: Option<(String, String)>,
}

pub(crate) fn tokens_to_string(tokens: &[TokenTree]) -> String {
    let mut out = String::new();
    for (i, tt) in tokens.iter().enumerate() {
        if i > 0 {
            let prev_is_joint =
                matches!(&tokens[i - 1], TokenTree::Punct(p) if p.spacing() == Spacing::Joint);
            let prev_is_colon =
                matches!(&tokens[i - 1], TokenTree::Punct(p) if p.as_char() == ':');
            let cur_is_punct = matches!(tt, TokenTree::Punct(_));
            if !prev_is_joint && !prev_is_colon && !cur_is_punct {
                out.push(' ');
            } else if !prev_is_joint && matches!(tt, TokenTree::Punct(p) if p.as_char() == '&') {
                out.push(' ');
            }
        }
        out.push_str(&tt.to_string());
    }
    out
}

/// Converts any lifetime (`'_`, `'a`) or elided reference (`&T`, `&mut T`) into
/// `'static` so the type can be used inside `const` trait projections such as
/// `<ByRef<'static, i32> as ::edk::marshal::ArgMeta>::DATA_TYPE`.
pub(crate) fn statify_lifetimes(tokens: &[TokenTree]) -> String {
    let mut out = String::new();
    let mut i = 0usize;
    while i < tokens.len() {
        match &tokens[i] {
            TokenTree::Punct(p) if p.as_char() == '\'' => {
                if i + 1 < tokens.len() {
                    if let TokenTree::Ident(_) = &tokens[i + 1] {
                        out.push_str("'static ");
                        i += 2;
                        continue;
                    }
                }
                out.push('\'');
                i += 1;
            }
            TokenTree::Punct(p) if p.as_char() == '&' => {
                out.push('&');
                let next_is_lifetime = i + 1 < tokens.len()
                    && matches!(&tokens[i + 1], TokenTree::Punct(np) if np.as_char() == '\'');
                if !next_is_lifetime {
                    out.push_str("'static ");
                }
                i += 1;
            }
            TokenTree::Group(g) => {
                let inner: Vec<TokenTree> = g.stream().into_iter().collect();
                let inner_str = statify_lifetimes(&inner);
                match g.delimiter() {
                    Delimiter::Parenthesis => {
                        out.push('(');
                        out.push_str(&inner_str);
                        out.push(')');
                    }
                    Delimiter::Bracket => {
                        out.push('[');
                        out.push_str(&inner_str);
                        out.push(']');
                    }
                    Delimiter::Brace => {
                        out.push('{');
                        out.push_str(&inner_str);
                        out.push('}');
                    }
                    Delimiter::None => out.push_str(&inner_str),
                }
                i += 1;
            }
            other => {
                if !out.is_empty()
                    && !out
                        .ends_with(|c: char| matches!(c, ' ' | '(' | '[' | '<' | ':' | '&' | ','))
                {
                    let cur_s = other.to_string();
                    if !cur_s.starts_with(|c: char| matches!(c, ',' | '>' | ')' | ']' | ':')) {
                        out.push(' ');
                    }
                }
                out.push_str(&other.to_string());
                i += 1;
            }
        }
    }
    out
}

pub(crate) fn split_top_level_commas(tokens: &[TokenTree]) -> Vec<Vec<TokenTree>> {
    let mut parts = Vec::new();
    let mut cur = Vec::new();
    let mut angle_depth: i32 = 0;

    for tt in tokens {
        match tt {
            TokenTree::Punct(p) if p.as_char() == '<' => {
                angle_depth += 1;
                cur.push(tt.clone());
            }
            TokenTree::Punct(p) if p.as_char() == '>' => {
                if angle_depth > 0 {
                    angle_depth -= 1;
                }
                cur.push(tt.clone());
            }
            TokenTree::Punct(p) if p.as_char() == ',' && angle_depth == 0 => {
                if !cur.is_empty() {
                    parts.push(core::mem::take(&mut cur));
                }
            }
            _ => cur.push(tt.clone()),
        }
    }
    if !cur.is_empty() {
        parts.push(cur);
    }
    parts
}

pub(crate) fn is_string_lit(tt: &TokenTree) -> Option<String> {
    if let TokenTree::Literal(lit) = tt {
        let s = lit.to_string();
        if s.starts_with('"') || s.starts_with("r\"") || s.starts_with("r#") {
            return Some(s);
        }
    }
    None
}

pub(crate) fn is_empty_string_lit(lit: &str) -> bool {
    lit == "\"\"" || lit == "r\"\"" || lit == "r#\"\"#"
}

pub(crate) fn opt_cstr_expr(lit: &str) -> String {
    if is_empty_string_lit(lit) {
        "::core::ptr::null()".to_string()
    } else {
        format!("::core::concat!({lit}, \"\\0\").as_ptr() as *const ::core::ffi::c_char")
    }
}

fn parse_bitmap_pair(val: &[TokenTree]) -> Result<(String, String), String> {
    if val.len() == 1 {
        if let TokenTree::Group(g) = &val[0] {
            if g.delimiter() == Delimiter::Parenthesis {
                let inner: Vec<TokenTree> = g.stream().into_iter().collect();
                let parts = split_top_level_commas(&inner);
                if parts.len() == 2 {
                    return Ok((tokens_to_string(&parts[0]), tokens_to_string(&parts[1])));
                }
            }
        }
    }
    Err("`bitmap` must be a 2-tuple `(index, count)`".into())
}

pub(crate) fn parse_cmd_attrs(attr: TokenStream) -> Result<CmdAttrs, String> {
    let tokens: Vec<TokenTree> = attr.into_iter().collect();
    let items = split_top_level_commas(&tokens);
    let mut out = CmdAttrs::default();

    for item in items {
        if item.is_empty() {
            continue;
        }
        let key = match &item[0] {
            TokenTree::Ident(id) => id.to_string(),
            other => return Err(format!("expected attribute key identifier, found `{other}`")),
        };

        // Special form: args(...)
        if key == "args" && item.len() == 2 {
            if let TokenTree::Group(g) = &item[1] {
                if g.delimiter() == Delimiter::Parenthesis {
                    parse_args_group(g, &mut out.arg_overrides)?;
                    continue;
                }
            }
        }

        if item.len() < 3 || !matches!(&item[1], TokenTree::Punct(p) if p.as_char() == '=') {
            return Err(format!("expected `{key} = <value>` in #[edk_cmd(...)]"));
        }
        let val = &item[2..];

        match key.as_str() {
            "name" => {
                if val.len() == 1 {
                    if let Some(s) = is_string_lit(&val[0]) {
                        out.name_lit = Some(s);
                        continue;
                    }
                }
                return Err("`name` must be a string literal".into());
            }
            "eg" => {
                if val.len() == 1 {
                    if let Some(s) = is_string_lit(&val[0]) {
                        out.eg_lit = Some(s);
                        continue;
                    }
                }
                return Err("`eg` must be a string literal".into());
            }
            "explain" => {
                if val.len() == 1 {
                    if let Some(s) = is_string_lit(&val[0]) {
                        out.explain_lit = Some(s);
                        continue;
                    }
                }
                return Err("`explain` must be a string literal".into());
            }
            "symbol" => {
                if val.len() == 1 {
                    if let Some(s) = is_string_lit(&val[0]) {
                        out.symbol_lit = Some(s);
                        continue;
                    }
                }
                return Err("`symbol` must be a string literal".into());
            }
            "const_name" => {
                if val.len() == 1 {
                    if let TokenTree::Ident(id) = &val[0] {
                        out.const_name_ident = Some(id.to_string());
                        continue;
                    }
                }
                return Err("`const_name` must be an identifier (e.g. `const_name = CMD`)".into());
            }
            "category" => out.category_expr = Some(tokens_to_string(val)),
            "state" => out.state_expr = Some(tokens_to_string(val)),
            "os" => out.os_expr = Some(tokens_to_string(val)),
            "reserved" => out.reserved_expr = Some(tokens_to_string(val)),
            "bitmap" => out.bitmap_expr = Some(parse_bitmap_pair(val)?),
            "owner_type" => out.owner_type_expr = Some(tokens_to_string(val)),
            "level" => {
                let s = tokens_to_string(val);
                let resolved = match s.trim() {
                    "simple" | "Simple" => "::edk::abi::CommandLevel::SIMPLE".to_string(),
                    "secondary" | "Secondary" | "medium" | "Medium" => {
                        "::edk::abi::CommandLevel::SECONDARY".to_string()
                    }
                    "high" | "High" => "::edk::abi::CommandLevel::HIGH".to_string(),
                    _ => s,
                };
                out.level_expr = Some(resolved);
            }
            other => return Err(format!("unknown #[edk_cmd] attribute key `{other}`")),
        }
    }

    Ok(out)
}

fn parse_args_group(
    group: &Group,
    out: &mut Vec<(Option<String>, String, String)>,
) -> Result<(), String> {
    let tokens: Vec<TokenTree> = group.stream().into_iter().collect();
    for entry in split_top_level_commas(&tokens) {
        if entry.is_empty() {
            continue;
        }
        let (param_ident, tuple_group) = if entry.len() == 3
            && matches!(&entry[0], TokenTree::Ident(_))
            && matches!(&entry[1], TokenTree::Punct(p) if p.as_char() == '=')
            && matches!(&entry[2], TokenTree::Group(g) if g.delimiter() == Delimiter::Parenthesis)
        {
            let id = entry[0].to_string();
            let g = match &entry[2] {
                TokenTree::Group(g) => g,
                _ => unreachable!(),
            };
            (Some(id), g)
        } else if entry.len() == 1
            && matches!(&entry[0], TokenTree::Group(g) if g.delimiter() == Delimiter::Parenthesis)
        {
            let g = match &entry[0] {
                TokenTree::Group(g) => g,
                _ => unreachable!(),
            };
            (None, g)
        } else {
            return Err(
                "invalid entry in `args(...)`; expected `(\"名\", \"说明\")` or `param = (\"名\", \"说明\")`"
                    .into(),
            );
        };

        let inner: Vec<TokenTree> = tuple_group.stream().into_iter().collect();
        let elems = split_top_level_commas(&inner);
        if elems.is_empty() || elems.len() > 2 {
            return Err("`args(...)` tuple must have 1 or 2 string literals".into());
        }
        let name_lit = elems[0]
            .first()
            .and_then(is_string_lit)
            .ok_or_else(|| "arg name must be a string literal".to_string())?;
        let explain_lit = if elems.len() == 2 {
            elems[1]
                .first()
                .and_then(is_string_lit)
                .ok_or_else(|| "arg explain must be a string literal".to_string())?
        } else {
            "\"\"".to_string()
        };
        out.push((param_ident, name_lit, explain_lit));
    }
    Ok(())
}

struct ParsedParamArgAttr {
    name_lit: Option<String>,
    explain_lit: Option<String>,
    state_expr: Option<String>,
    bitmap_expr: Option<(String, String)>,
}

fn parse_param_arg_attr(group: &Group) -> Result<ParsedParamArgAttr, String> {
    let tokens: Vec<TokenTree> = group.stream().into_iter().collect();
    let parts = split_top_level_commas(&tokens);
    let mut out = ParsedParamArgAttr {
        name_lit: None,
        explain_lit: None,
        state_expr: None,
        bitmap_expr: None,
    };

    for (idx, part) in parts.iter().enumerate() {
        if part.is_empty() {
            continue;
        }
        // Named: name = "...", explain = "...", state = ..., bitmap = (i, c)
        if part.len() >= 3
            && matches!(&part[0], TokenTree::Ident(_))
            && matches!(&part[1], TokenTree::Punct(p) if p.as_char() == '=')
        {
            let k = part[0].to_string();
            let val = &part[2..];
            match k.as_str() {
                "name" => {
                    if val.len() == 1 {
                        if let Some(v) = is_string_lit(&val[0]) {
                            out.name_lit = Some(v);
                            continue;
                        }
                    }
                    return Err("`#[arg(name = ...)]` value must be a string literal".into());
                }
                "explain" => {
                    if val.len() == 1 {
                        if let Some(v) = is_string_lit(&val[0]) {
                            out.explain_lit = Some(v);
                            continue;
                        }
                    }
                    return Err("`#[arg(explain = ...)]` value must be a string literal".into());
                }
                "state" => out.state_expr = Some(tokens_to_string(val)),
                "bitmap" => out.bitmap_expr = Some(parse_bitmap_pair(val)?),
                other => return Err(format!("unknown `#[arg]` key `{other}`")),
            }
        } else if part.len() == 1 {
            // Positional: #[arg("名称", "说明")]
            let v = is_string_lit(&part[0]).ok_or_else(|| {
                "`#[arg(...)]` positional argument must be a string literal".to_string()
            })?;
            if idx == 0 {
                out.name_lit = Some(v);
            } else if idx == 1 {
                out.explain_lit = Some(v);
            } else {
                return Err("`#[arg(...)]` accepts at most 2 positional strings".into());
            }
        } else {
            return Err("invalid syntax inside `#[arg(...)]`".into());
        }
    }

    Ok(out)
}

pub(crate) fn parse_params(params_group: &Group) -> Result<Vec<ParsedParam>, String> {
    let tokens: Vec<TokenTree> = params_group.stream().into_iter().collect();
    let entries = split_top_level_commas(&tokens);
    let mut out = Vec::new();

    for entry in entries {
        if entry.is_empty() {
            continue;
        }
        let mut idx = 0usize;
        let mut kept_attrs = String::new();
        let mut arg_name_lit = None;
        let mut arg_explain_lit = None;
        let mut arg_state_expr = None;
        let mut arg_bitmap_expr = None;

        while idx + 1 < entry.len() {
            if matches!(&entry[idx], TokenTree::Punct(p) if p.as_char() == '#') {
                if let TokenTree::Group(g) = &entry[idx + 1] {
                    if g.delimiter() == Delimiter::Bracket {
                        let inner: Vec<TokenTree> = g.stream().into_iter().collect();
                        let is_arg_attr = inner.len() == 2
                            && matches!(&inner[0], TokenTree::Ident(id) if id.to_string() == "arg")
                            && matches!(&inner[1], TokenTree::Group(ag) if ag.delimiter() == Delimiter::Parenthesis);
                        if is_arg_attr {
                            if let TokenTree::Group(ag) = &inner[1] {
                                let parsed = parse_param_arg_attr(ag)?;
                                if parsed.name_lit.is_some() {
                                    arg_name_lit = parsed.name_lit;
                                }
                                if parsed.explain_lit.is_some() {
                                    arg_explain_lit = parsed.explain_lit;
                                }
                                if parsed.state_expr.is_some() {
                                    arg_state_expr = parsed.state_expr;
                                }
                                if parsed.bitmap_expr.is_some() {
                                    arg_bitmap_expr = parsed.bitmap_expr;
                                }
                            }
                        } else {
                            kept_attrs.push('#');
                            kept_attrs.push_str(&g.to_string());
                            kept_attrs.push(' ');
                        }
                        idx += 2;
                        continue;
                    }
                }
            }
            break;
        }

        let rest = &entry[idx..];
        let mut colon_pos = None;
        let mut i = 0usize;
        while i < rest.len() {
            if let TokenTree::Punct(p) = &rest[i] {
                if p.as_char() == ':' {
                    let is_double = p.spacing() == Spacing::Joint
                        && i + 1 < rest.len()
                        && matches!(&rest[i + 1], TokenTree::Punct(np) if np.as_char() == ':');
                    if is_double {
                        i += 2;
                        continue;
                    }
                    colon_pos = Some(i);
                    break;
                }
            }
            i += 1;
        }

        let colon = colon_pos.ok_or_else(|| {
            format!(
                "expected `param: Type` in #[edk_cmd] function signature, found `{}`",
                tokens_to_string(rest)
            )
        })?;
        let pat_tokens = &rest[..colon];
        let ty_tokens = &rest[colon + 1..];
        if pat_tokens.is_empty() || ty_tokens.is_empty() {
            return Err("empty parameter pattern or type in #[edk_cmd]".into());
        }

        let ident_name = pat_tokens
            .iter()
            .rev()
            .find_map(|tt| match tt {
                TokenTree::Ident(id) if id.to_string() != "mut" => Some(id.to_string()),
                _ => None,
            })
            .unwrap_or_else(|| format!("arg{}", out.len()));

        out.push(ParsedParam {
            kept_attrs,
            pat_str: tokens_to_string(pat_tokens),
            ident_name,
            raw_ty: tokens_to_string(ty_tokens),
            static_ty: statify_lifetimes(ty_tokens),
            arg_name_lit,
            arg_explain_lit,
            arg_state_expr,
            arg_bitmap_expr,
        });
    }

    Ok(out)
}
