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

mod parse;

use proc_macro::{Delimiter, TokenStream, TokenTree};

use crate::parse::{
    opt_cstr_expr, parse_cmd_attrs, parse_params, statify_lifetimes, tokens_to_string,
};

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
                return Err(format!(
                    "`args(...)` references unknown parameter `{target_id}`"
                ));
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
