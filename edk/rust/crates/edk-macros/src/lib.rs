//! Rust EDK 过程宏（`#[edk_cmd(...)]`）。
//!
//! Provides `#[edk_cmd(...)]`, transforming a plain Rust function into:
//! 1. The original callable Rust function (with `#[arg(...)]` attributes stripped
//!    and `#[allow(unused_variables)]` applied so stub bodies compile warning-free).
//! 2. A panic-safe `extern "C"` trampoline (`<fn>_edk_trampoline`) using
//!    `std::panic::catch_unwind` and automatic `FromArg` / `IntoRet` marshaling.
//!    Under `#[cfg(feature = "static-lib")]`, the trampoline is also exported
//!    under `#[export_name = "<symbol>"]` for Easy Language static linking.
//! 3. A compile-time `CmdEntry` metadata descriptor (`<fn>_edk_cmd`, or a custom
//!    identifier via `const_name = CMD`) with auto-inferred `ArgInfo` array,
//!    `CT_ALLOW_APPEND_NEW_ARG`, and `CT_RETRUN_ARY_TYPE_DATA` flags.

extern crate proc_macro;

use proc_macro::{Delimiter, Group, Spacing, TokenStream, TokenTree};

/// Annotates a plain Rust function as an Easy Language support library command.
///
/// # Supported attributes
/// - `name = "中文名"` (required): Easy Language command name (UTF-8)
/// - `eg = "EnglishName"` (optional; defaults to the Rust fn name; `eg = ""` emits NULL)
/// - `category = 1` (optional; defaults to `1`, or `-1` when `owner_type` is set)
/// - `explain = "命令说明"` (optional; `""` or omitted emits NULL)
/// - `symbol = "lib_fnName"` (optional; defaults to the Rust function name)
/// - `const_name = CMD` (optional; overrides the generated `CmdEntry` const name,
///   defaulting to `<fn_name>_edk_cmd`)
/// - `state = edk::abi::CommandState::...` (optional; exact or extra command flags.
///   If `state` includes any OS bit `0xE000` and `os` is omitted, its OS bits are
///   preserved verbatim without forcibly ORing `OS_WIN`!)
/// - `os = edk::abi::OsFlag::...` (optional; defaults to `OsFlag::WINDOWS` unless
///   `state` already carries explicit OS bits)
/// - `level = simple | secondary | medium | high | <expr>` (optional; defaults to `SIMPLE`)
/// - `reserved = 0` (optional; sets `CmdInfo::reserved`)
/// - `bitmap = (index, count)` (optional; sets `CmdInfo::bitmap_index` & `bitmap_count`)
/// - `owner_type = 0` (optional; 0-based local data type index for object/unit methods.
///   When the first parameter is `UnitRef`, it is treated as the implicit runtime receiver
///   and excluded from `CMD_INFO.arg_count` / `ARGS`)
/// - `args(("参数1", "说明1"), ("参数2", "说明2"))` (optional; alternatively put
///   `#[arg(name = "参数1", explain = "说明1", state = ..., bitmap = (i, c))]` or
///   `#[arg("参数1", "说明1")]` directly on parameters)
#[proc_macro_attribute]
pub fn edk_cmd(attr: TokenStream, item: TokenStream) -> TokenStream {
    match expand_edk_cmd(attr, item) {
        Ok(ts) => ts,
        Err(msg) => compile_error(&msg),
    }
}

fn compile_error(msg: &str) -> TokenStream {
    let escaped = msg.replace('\\', "\\\\").replace('"', "\\\"");
    format!("compile_error!(\"{escaped}\");")
        .parse()
        .unwrap_or_default()
}

struct CmdAttrs {
    name_lit: Option<String>,
    eg_lit: Option<String>,
    explain_lit: Option<String>,
    symbol_lit: Option<String>,
    const_name_ident: Option<String>,
    category_expr: Option<String>,
    state_expr: Option<String>,
    os_expr: Option<String>,
    level_expr: Option<String>,
    reserved_expr: Option<String>,
    bitmap_expr: Option<(String, String)>,
    owner_type_expr: Option<String>,
    arg_overrides: Vec<(Option<String>, String, String)>,
}

impl Default for CmdAttrs {
    fn default() -> Self {
        Self {
            name_lit: None,
            eg_lit: None,
            explain_lit: None,
            symbol_lit: None,
            const_name_ident: None,
            category_expr: None,
            state_expr: None,
            os_expr: None,
            level_expr: None,
            reserved_expr: None,
            bitmap_expr: None,
            owner_type_expr: None,
            arg_overrides: Vec::new(),
        }
    }
}

struct ParsedParam {
    kept_attrs: String,
    pat_str: String,
    ident_name: String,
    raw_ty: String,
    static_ty: String,
    arg_name_lit: Option<String>,
    arg_explain_lit: Option<String>,
    arg_state_expr: Option<String>,
    arg_bitmap_expr: Option<(String, String)>,
}

fn tokens_to_string(tokens: &[TokenTree]) -> String {
    let mut out = String::new();
    for (i, tt) in tokens.iter().enumerate() {
        if i > 0 {
            let prev_is_joint =
                matches!(&tokens[i - 1], TokenTree::Punct(p) if p.spacing() == Spacing::Joint);
            let prev_is_colon = matches!(&tokens[i - 1], TokenTree::Punct(p) if p.as_char() == ':');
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
fn statify_lifetimes(tokens: &[TokenTree]) -> String {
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
                    && !out.ends_with(|c: char| matches!(c, ' ' | '(' | '[' | '<' | ':' | '&' | ','))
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

fn split_top_level_commas(tokens: &[TokenTree]) -> Vec<Vec<TokenTree>> {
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

fn is_string_lit(tt: &TokenTree) -> Option<String> {
    if let TokenTree::Literal(lit) = tt {
        let s = lit.to_string();
        if s.starts_with('"') || s.starts_with("r\"") || s.starts_with("r#") {
            return Some(s);
        }
    }
    None
}

fn is_empty_string_lit(lit: &str) -> bool {
    lit == "\"\"" || lit == "r\"\"" || lit == "r#\"\"#"
}

fn opt_cstr_expr(lit: &str) -> String {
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

fn parse_cmd_attrs(attr: TokenStream) -> Result<CmdAttrs, String> {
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
            return Err("invalid entry in `args(...)`; expected `(\"名\", \"说明\")` or `param = (\"名\", \"说明\")`".into());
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
            let v = is_string_lit(&part[0])
                .ok_or_else(|| "`#[arg(...)]` positional argument must be a string literal".to_string())?;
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

fn parse_params(params_group: &Group) -> Result<Vec<ParsedParam>, String> {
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

fn expand_edk_cmd(attr: TokenStream, item: TokenStream) -> Result<TokenStream, String> {
    let attrs = parse_cmd_attrs(attr)?;
    let name_lit = attrs
        .name_lit
        .ok_or_else(|| "#[edk_cmd(...)] requires `name = \"...\"`".to_string())?;

    let tokens: Vec<TokenTree> = item.into_iter().collect();
    let mut i = 0usize;

    let mut fn_attrs = String::new();
    while i + 1 < tokens.len() {
        if matches!(&tokens[i], TokenTree::Punct(p) if p.as_char() == '#') {
            if let TokenTree::Group(g) = &tokens[i + 1] {
                if g.delimiter() == Delimiter::Bracket {
                    fn_attrs.push('#');
                    fn_attrs.push_str(&g.to_string());
                    fn_attrs.push('\n');
                    i += 2;
                    continue;
                }
            }
        }
        break;
    }

    let mut prefix = String::new();
    let mut found_fn = false;
    while i < tokens.len() {
        if let TokenTree::Ident(id) = &tokens[i] {
            if id.to_string() == "fn" {
                found_fn = true;
                i += 1;
                break;
            }
        }
        prefix.push_str(&tokens[i].to_string());
        prefix.push(' ');
        i += 1;
    }
    if !found_fn || i >= tokens.len() {
        return Err("#[edk_cmd] can only be applied to a `fn` item".into());
    }

    let fn_name = match &tokens[i] {
        TokenTree::Ident(id) => id.to_string(),
        other => return Err(format!("expected function name after `fn`, found `{other}`")),
    };
    i += 1;

    if i < tokens.len() && matches!(&tokens[i], TokenTree::Punct(p) if p.as_char() == '<') {
        return Err("#[edk_cmd] functions cannot have generic parameters".into());
    }

    let params_group = match tokens.get(i) {
        Some(TokenTree::Group(g)) if g.delimiter() == Delimiter::Parenthesis => g,
        _ => return Err("expected parameter list `(...)` after function name".into()),
    };
    i += 1;
    let mut params = parse_params(params_group)?;

    // Detect implicit Easy Language component receiver (`UnitRef`) on member methods (`owner_type = N`).
    let has_implicit_unit_self = attrs.owner_type_expr.is_some()
        && params.first().is_some_and(|p| {
            let trimmed = p.raw_ty.trim();
            trimmed == "UnitRef" || trimmed.ends_with("::UnitRef")
        });
    let visible_start = if has_implicit_unit_self { 1usize } else { 0usize };

    for (pos, (opt_id, ov_name, ov_explain)) in attrs.arg_overrides.iter().enumerate() {
        if let Some(target_id) = opt_id {
            if let Some(p) = params.iter_mut().find(|p| &p.ident_name == target_id) {
                p.arg_name_lit = Some(ov_name.clone());
                p.arg_explain_lit = Some(ov_explain.clone());
            } else {
                return Err(format!("`args(...)` references unknown parameter `{target_id}`"));
            }
        } else if let Some(p) = params.get_mut(visible_start + pos) {
            p.arg_name_lit = Some(ov_name.clone());
            p.arg_explain_lit = Some(ov_explain.clone());
        } else {
            return Err("`args(...)` has more entries than visible function parameters".into());
        }
    }

    let mut ret_raw = String::from("()");
    let mut ret_static = String::from("()");
    let mut has_explicit_ret = false;
    if i + 1 < tokens.len()
        && matches!(&tokens[i], TokenTree::Punct(p) if p.as_char() == '-')
        && matches!(&tokens[i + 1], TokenTree::Punct(p) if p.as_char() == '>')
    {
        has_explicit_ret = true;
        i += 2;
        let ret_start = i;
        while i < tokens.len() {
            if matches!(&tokens[i], TokenTree::Group(g) if g.delimiter() == Delimiter::Brace) {
                break;
            }
            i += 1;
        }
        let ret_tokens = &tokens[ret_start..i];
        ret_raw = tokens_to_string(ret_tokens);
        ret_static = statify_lifetimes(ret_tokens);
    }

    let body_group = match tokens.get(i) {
        Some(TokenTree::Group(g)) if g.delimiter() == Delimiter::Brace => g,
        _ => return Err("expected function body `{ ... }`".into()),
    };

    // Re-emit original Rust function cleanly (allowing unused vars in scaffold stubs!)
    let clean_params: Vec<String> = params
        .iter()
        .map(|p| format!("{}{}: {}", p.kept_attrs, p.pat_str, p.raw_ty))
        .collect();
    let ret_sig = if has_explicit_ret {
        format!(" -> {ret_raw}")
    } else {
        String::new()
    };
    let original_fn = format!(
        "{fn_attrs}#[allow(unused_variables)]\n{prefix}fn {fn_name}({}){ret_sig} {}",
        clean_params.join(", "),
        body_group
    );

    let eg_lit = attrs.eg_lit.unwrap_or_else(|| format!("\"{fn_name}\""));
    let explain_lit = attrs.explain_lit.unwrap_or_else(|| "\"\"".to_string());
    let symbol_lit = attrs.symbol_lit.unwrap_or_else(|| format!("\"{fn_name}\""));
    let owner_type_opt = match &attrs.owner_type_expr {
        Some(expr) => format!("::core::option::Option::Some(({expr}) as i32)"),
        None => "::core::option::Option::None".to_string(),
    };
    let category_expr = attrs.category_expr.unwrap_or_else(|| {
        if attrs.owner_type_expr.is_some() {
            "-1".to_string()
        } else {
            "1".to_string()
        }
    });
    let level_expr = attrs
        .level_expr
        .unwrap_or_else(|| "::edk::abi::CommandLevel::SIMPLE".to_string());
    let reserved_expr = attrs.reserved_expr.unwrap_or_else(|| "0".to_string());
    let (bmp_idx_expr, bmp_cnt_expr) = attrs
        .bitmap_expr
        .unwrap_or_else(|| ("0".to_string(), "0".to_string()));

    // Smart OS bit handling:
    // - If `os = ...` is given, OR `cmd_os(os)`.
    // - Else if `state = ...` already specifies OS bits (0xE000), preserve verbatim!
    // - Else default to `OS_WIN` (0x8000) for backwards compatibility.
    let state_bits_expr = match (&attrs.os_expr, &attrs.state_expr) {
        (Some(os), Some(st)) => format!("::edk::abi::cmd_os({os}).raw() | ({st}).raw()"),
        (Some(os), None) => format!("::edk::abi::cmd_os({os}).raw()"),
        (None, Some(st)) => format!(
            "{{ let __s: u16 = ({st}).raw(); if (__s & 0xE000u16) != 0 {{ __s }} else {{ __s | ::edk::abi::CommandState::OS_WIN.raw() }} }}"
        ),
        (None, None) => "::edk::abi::CommandState::OS_WIN.raw()".to_string(),
    };

    let mut unpack_stmts = String::new();
    let mut call_args = Vec::new();
    let mut arg_info_items = Vec::new();
    let mut variadic_checks = Vec::new();

    for (idx, p) in params.iter().enumerate() {
        unpack_stmts.push_str(&format!(
            "let __edk_arg_{idx}: {} = unsafe {{ ::edk::marshal::FromArg::from_arg(args, argc, {idx}i32) }};\n",
            p.raw_ty
        ));
        call_args.push(format!("__edk_arg_{idx}"));

        if idx < visible_start {
            continue;
        }

        let p_name_lit = p
            .arg_name_lit
            .clone()
            .unwrap_or_else(|| format!("\"{}\"", p.ident_name));
        let p_explain_lit = p
            .arg_explain_lit
            .clone()
            .unwrap_or_else(|| "\"\"".to_string());
        let p_state_expr = match &p.arg_state_expr {
            Some(extra) => format!(
                "::edk::abi::ArgState(<{} as ::edk::marshal::ArgMeta>::ARG_STATE.raw() | ({extra}).raw())",
                p.static_ty
            ),
            None => format!("<{} as ::edk::marshal::ArgMeta>::ARG_STATE", p.static_ty),
        };
        let (ab_idx, ab_cnt) = p
            .arg_bitmap_expr
            .clone()
            .unwrap_or_else(|| ("0".to_string(), "0".to_string()));

        arg_info_items.push(format!(
            "::edk::abi::ArgInfo {{ \
                name: {}, \
                explain: {}, \
                bitmap_index: ({ab_idx}) as i16, \
                bitmap_count: ({ab_cnt}) as i16, \
                data_type: <{} as ::edk::marshal::ArgMeta>::DATA_TYPE, \
                default_value: 0, \
                state: {p_state_expr}, \
            }}",
            opt_cstr_expr(&p_name_lit),
            opt_cstr_expr(&p_explain_lit),
            p.static_ty
        ));

        variadic_checks.push(format!(
            "<{} as ::edk::marshal::ArgMeta>::IS_VARIADIC",
            p.static_ty
        ));
    }

    let any_variadic_expr = if variadic_checks.is_empty() {
        "false".to_string()
    } else {
        variadic_checks.join(" || ")
    };

    let trampoline_ident = format!("{fn_name}_edk_trampoline");
    let args_static_ident = format!("__edk_args_{fn_name}");
    let cmd_const_ident = attrs
        .const_name_ident
        .unwrap_or_else(|| format!("{fn_name}_edk_cmd"));
    let arg_count = params.len() - visible_start;

    let (args_static_def, begin_arg_ptr) = if arg_count == 0 {
        (String::new(), "::core::ptr::null()".to_string())
    } else {
        (
            format!(
                "#[allow(non_upper_case_globals)]\n\
                 static {args_static_ident}: [::edk::abi::ArgInfo; {arg_count}] = [{}];\n",
                arg_info_items.join(", ")
            ),
            format!("{args_static_ident}.as_ptr()"),
        )
    };

    let name_cstr = opt_cstr_expr(&name_lit);
    let eg_cstr = opt_cstr_expr(&eg_lit);
    let explain_cstr = opt_cstr_expr(&explain_lit);

    let generated = format!(
        "{original_fn}\n\
         \n\
         #[allow(unexpected_cfgs, unused_variables, clippy::not_unsafe_ptr_arg_deref)]\n\
         #[cfg_attr(feature = \"static-lib\", export_name = {symbol_lit})]\n\
         pub unsafe extern \"C\" fn {trampoline_ident}(\n\
             ret: *mut ::edk::abi::MDataInf,\n\
             argc: i32,\n\
             args: *mut ::edk::abi::MDataInf,\n\
         ) {{\n\
             let _ = (argc, args);\n\
             let __edk_res = ::std::panic::catch_unwind(::std::panic::AssertUnwindSafe(|| {{\n\
                 {unpack_stmts}\
                 let __edk_ret = {fn_name}({});\n\
                 if !ret.is_null() {{\n\
                     unsafe {{ ::edk::marshal::IntoRet::into_ret(__edk_ret, &mut *ret) }};\n\
                 }}\n\
             }}));\n\
             if let ::core::result::Result::Err(__edk_payload) = __edk_res {{\n\
                 ::edk::host::report_panic(__edk_payload);\n\
             }}\n\
         }}\n\
         \n\
         {args_static_def}\
         #[allow(non_upper_case_globals)]\n\
         pub const {cmd_const_ident}: ::edk::CmdEntry = ::edk::CmdEntry {{\n\
             info: ::edk::abi::CmdInfo {{\n\
                 name: {name_cstr},\n\
                 eg_name: {eg_cstr},\n\
                 explain: {explain_cstr},\n\
                 category: ({category_expr}) as i16,\n\
                 state: ::edk::abi::CommandState(\n\
                     ({state_bits_expr})\n\
                     | <{ret_static} as ::edk::marshal::RetMeta>::CMD_FLAGS.raw()\n\
                     | (if {any_variadic_expr} {{ ::edk::abi::CommandState::ALLOW_APPEND_NEW_ARG.raw() }} else {{ 0u16 }})\n\
                 ),\n\
                 ret_val_type: <{ret_static} as ::edk::marshal::RetMeta>::RET_TYPE,\n\
                 reserved: ({reserved_expr}) as u16,\n\
                 user_level: {level_expr},\n\
                 bitmap_index: ({bmp_idx_expr}) as i16,\n\
                 bitmap_count: ({bmp_cnt_expr}) as i16,\n\
                 arg_count: {arg_count}i32,\n\
                 begin_arg_info: {begin_arg_ptr},\n\
             }},\n\
             func: {trampoline_ident},\n\
             symbol: ::core::concat!({symbol_lit}, \"\\0\").as_ptr() as *const ::core::ffi::c_char,\n\
             owner_type: {owner_type_opt},\n\
         }};\n",
        call_args.join(", ")
    );

    generated
        .parse()
        .map_err(|e| format!("edk-macros internal parse error: {e}"))
}
