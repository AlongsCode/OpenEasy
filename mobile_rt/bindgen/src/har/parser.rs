//! ArkTS `.ets` declaration scanner (`class`, `struct`, `interface`, `enum`, `function`).

use std::path::Path;

use super::scanner::{
    is_ident_continue, is_ident_start, normalize_ws, read_balanced, read_ident,
    read_quoted_string, skip_ws, strip_comments_preserve_strings,
};
use super::types::{parse_arkts_params, parse_arkts_return_type, parse_type_param_names};
use crate::model::{
    split_top_level_commas, BoundClass, BoundMethod, BoundType, ClassKind, KotlinCallKind,
};

/// Parses a single `.ets` file's exported classes, structs, interfaces, enums, and functions.
pub fn parse_ets_source(
    source: &str,
    rel_module_path: &str,
    package_name: &str,
) -> Vec<BoundClass> {
    let cleaned = strip_comments_preserve_strings(source);
    let chars: Vec<char> = cleaned.chars().collect();
    let module_stem = Path::new(rel_module_path)
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("Module")
        .to_owned();
    let import_path = rel_module_path
        .strip_suffix(".ets")
        .unwrap_or(rel_module_path)
        .to_owned();

    let mut classes: Vec<BoundClass> = Vec::new();
    let mut top_level_fns: Vec<BoundMethod> = Vec::new();

    let mut i = 0usize;
    let mut brace_depth = 0i32;

    while i < chars.len() {
        let ch = chars[i];
        if ch == '\'' || ch == '"' || ch == '`' {
            let (_, next_i) = read_quoted_string(&chars, i);
            i = next_i;
            continue;
        }
        if ch == '{' {
            brace_depth += 1;
            i += 1;
            continue;
        }
        if ch == '}' {
            if brace_depth > 0 {
                brace_depth -= 1;
            }
            i += 1;
            continue;
        }

        if brace_depth == 0 && is_ident_start(ch) {
            let (word, next_i) = read_ident(&chars, i);
            if word == "export" {
                if let Some((parsed, end_i)) =
                    parse_export_decl(&chars, next_i, package_name, &import_path)
                {
                    match parsed {
                        ExportItem::Class(cls) => classes.push(cls),
                        ExportItem::Function(func) => top_level_fns.push(func),
                    }
                    i = end_i;
                    continue;
                }
            }
            i = next_i;
            continue;
        }

        i += 1;
    }

    if !top_level_fns.is_empty() {
        let has_same_name = classes.iter().any(|c| c.name == module_stem);
        let mod_name = if has_same_name {
            format!("{module_stem}Functions")
        } else {
            module_stem
        };
        classes.push(BoundClass {
            name: mod_name.clone(),
            qualified_name: format!("{package_name}#{mod_name}"),
            module_path: Some(import_path),
            kind: ClassKind::Module,
            super_class: None,
            interfaces: Vec::new(),
            is_abstract: false,
            type_params: Vec::new(),
            methods: top_level_fns,
        });
    }

    classes
}

enum ExportItem {
    Class(BoundClass),
    Function(BoundMethod),
}

fn parse_export_decl(
    chars: &[char],
    start: usize,
    package_name: &str,
    import_path: &str,
) -> Option<(ExportItem, usize)> {
    let mut i = skip_ws(chars, start);
    let mut is_abstract = false;
    let mut is_async = false;

    loop {
        if i >= chars.len() || !is_ident_start(chars[i]) {
            return None;
        }
        let (kw, next_i) = read_ident(chars, i);
        match kw.as_str() {
            "default" | "declare" => {
                i = skip_ws(chars, next_i);
            }
            "abstract" => {
                is_abstract = true;
                i = skip_ws(chars, next_i);
            }
            "async" => {
                is_async = true;
                i = skip_ws(chars, next_i);
            }
            "class" => {
                return parse_type_decl(
                    chars,
                    next_i,
                    ClassKind::Class,
                    is_abstract,
                    package_name,
                    import_path,
                )
                .map(|(c, end)| (ExportItem::Class(c), end));
            }
            "struct" => {
                return parse_type_decl(
                    chars,
                    next_i,
                    ClassKind::Struct,
                    false,
                    package_name,
                    import_path,
                )
                .map(|(c, end)| (ExportItem::Class(c), end));
            }
            "interface" => {
                return parse_type_decl(
                    chars,
                    next_i,
                    ClassKind::Interface,
                    true,
                    package_name,
                    import_path,
                )
                .map(|(c, end)| (ExportItem::Class(c), end));
            }
            "enum" => {
                return parse_type_decl(
                    chars,
                    next_i,
                    ClassKind::Enum,
                    false,
                    package_name,
                    import_path,
                )
                .map(|(c, end)| (ExportItem::Class(c), end));
            }
            "function" => {
                return parse_top_level_function(chars, next_i, is_async, package_name)
                    .map(|(f, end)| (ExportItem::Function(f), end));
            }
            _ => return None,
        }
    }
}

fn parse_type_decl(
    chars: &[char],
    start: usize,
    kind: ClassKind,
    is_abstract: bool,
    package_name: &str,
    import_path: &str,
) -> Option<(BoundClass, usize)> {
    let i = skip_ws(chars, start);
    if i >= chars.len() || !is_ident_start(chars[i]) {
        return None;
    }
    let (name, mut cursor) = read_ident(chars, i);
    if is_forbidden_decl_name(&name) {
        return None;
    }
    cursor = skip_ws(chars, cursor);

    let mut type_params = Vec::new();
    if chars.get(cursor) == Some(&'<') {
        let (tp_raw, next_c) = read_balanced(chars, cursor, '<', '>')?;
        type_params = parse_type_param_names(&tp_raw);
        cursor = skip_ws(chars, next_c);
    }

    let mut super_class = None;
    let mut interfaces = Vec::new();

    // Parse optional `extends ...` and `implements ...` clauses until `{`.
    while cursor < chars.len() && chars[cursor] != '{' {
        if is_ident_start(chars[cursor]) {
            let (kw, next_c) = read_ident(chars, cursor);
            if kw == "extends" {
                let (clause, end_c) = read_heritage_clause(chars, next_c);
                let items = split_top_level_commas(&clause);
                if kind == ClassKind::Interface {
                    interfaces.extend(items);
                } else if let Some(first) = items.into_iter().next() {
                    super_class = Some(first);
                }
                cursor = end_c;
                continue;
            } else if kw == "implements" {
                let (clause, end_c) = read_heritage_clause(chars, next_c);
                interfaces.extend(split_top_level_commas(&clause));
                cursor = end_c;
                continue;
            }
            cursor = next_c;
        } else {
            cursor += 1;
        }
    }

    if chars.get(cursor) != Some(&'{') {
        return None;
    }
    let (body_inner, end_pos) = read_balanced(chars, cursor, '{', '}')?;
    let methods = if kind == ClassKind::Enum {
        Vec::new()
    } else {
        parse_class_body(&body_inner, &name, kind, package_name)
    };

    Some((
        BoundClass {
            name: name.clone(),
            qualified_name: format!("{package_name}#{name}"),
            module_path: Some(import_path.to_owned()),
            kind,
            super_class,
            interfaces,
            is_abstract,
            type_params,
            methods,
        },
        end_pos,
    ))
}

fn parse_top_level_function(
    chars: &[char],
    start: usize,
    is_async_kw: bool,
    package_name: &str,
) -> Option<(BoundMethod, usize)> {
    let i = skip_ws(chars, start);
    if i >= chars.len() || !is_ident_start(chars[i]) {
        return None;
    }
    let (name, mut cursor) = read_ident(chars, i);
    if is_forbidden_decl_name(&name) {
        return None;
    }
    cursor = skip_ws(chars, cursor);

    let mut type_params = Vec::new();
    if chars.get(cursor) == Some(&'<') {
        let (tp_raw, next_c) = read_balanced(chars, cursor, '<', '>')?;
        type_params = parse_type_param_names(&tp_raw);
        cursor = skip_ws(chars, next_c);
    }

    if chars.get(cursor) != Some(&'(') {
        return None;
    }
    let (params_raw, next_c) = read_balanced(chars, cursor, '(', ')')?;
    cursor = skip_ws(chars, next_c);

    let (ret_raw, next_c) = read_return_type_annotation(chars, cursor);
    cursor = skip_ws(chars, next_c);

    if chars.get(cursor) == Some(&'{') {
        let (_, end_body) = read_balanced(chars, cursor, '{', '}')?;
        cursor = end_body;
    } else if chars.get(cursor) == Some(&';') {
        cursor += 1;
    }

    let params = parse_arkts_params(&params_raw);
    let (return_type, is_promise, native_ret) = parse_arkts_return_type(&ret_raw);
    let is_async = is_async_kw || is_promise;
    let native_signature = format!("({params_raw}): {native_ret}");

    let return_nullable = matches!(
        return_type,
        BoundType::Object { nullable: true, .. }
    );
    Some((
        BoundMethod {
            name: name.clone(),
            openeasy_name: None,
            is_static: true,
            is_constructor: false,
            is_async,
            type_params,
            params,
            return_type,
            return_nullable,
            native_return_type: native_ret,
            native_signature,
            direct_call_path: format!("{package_name}#{name}"),
            call_kind: KotlinCallKind::Normal,
        },
        cursor,
    ))
}

fn parse_class_body(
    body: &str,
    class_name: &str,
    kind: ClassKind,
    package_name: &str,
) -> Vec<BoundMethod> {
    let chars: Vec<char> = body.chars().collect();
    let mut methods = Vec::new();
    let mut i = 0usize;

    while i < chars.len() {
        i = skip_ws(&chars, i);
        if i >= chars.len() {
            break;
        }
        if chars[i] == ';' {
            i += 1;
            continue;
        }
        // Skip decorators like `@Prop`, `@State`, `@Builder`, `@Watch('cb')`
        if chars[i] == '@' {
            i += 1;
            while i < chars.len() && is_ident_continue(chars[i]) {
                i += 1;
            }
            i = skip_ws(&chars, i);
            if chars.get(i) == Some(&'(') {
                if let Some((_, next_i)) = read_balanced(&chars, i, '(', ')') {
                    i = next_i;
                }
            }
            continue;
        }

        // Collect modifiers (`public`, `private`, `protected`, `static`, `async`, `readonly`, etc.)
        let mut is_private = false;
        let mut is_static = false;
        let mut is_async_kw = false;
        let mut is_accessor = false;

        let mut member_name: Option<String> = None;
        loop {
            i = skip_ws(&chars, i);
            if i >= chars.len() || !is_ident_start(chars[i]) {
                break;
            }
            let (word, next_i) = read_ident(&chars, i);
            let after_ws = skip_ws(&chars, next_i);
            let followed_by_member_head = chars
                .get(after_ws)
                .is_some_and(|c| is_ident_start(*c));

            match word.as_str() {
                "private" | "protected" if followed_by_member_head => {
                    is_private = true;
                    i = after_ws;
                }
                "public" | "readonly" | "abstract" | "override" | "declare"
                    if followed_by_member_head =>
                {
                    i = after_ws;
                }
                "static" if followed_by_member_head => {
                    is_static = true;
                    i = after_ws;
                }
                "async" if followed_by_member_head => {
                    is_async_kw = true;
                    i = after_ws;
                }
                "get" | "set" if followed_by_member_head => {
                    is_accessor = true;
                    i = after_ws;
                }
                _ => {
                    member_name = Some(word);
                    i = next_i;
                    break;
                }
            }
        }

        let Some(name) = member_name else {
            i = skip_member_remainder(&chars, i);
            continue;
        };

        // Optional `?` on interface optional method (`foo?(): void`)
        i = skip_ws(&chars, i);
        if chars.get(i) == Some(&'?') {
            i = skip_ws(&chars, i + 1);
        }

        // Optional generic type parameters `<T>`
        let mut type_params = Vec::new();
        if chars.get(i) == Some(&'<') {
            if let Some((tp_raw, next_i)) = read_balanced(&chars, i, '<', '>') {
                type_params = parse_type_param_names(&tp_raw);
                i = skip_ws(&chars, next_i);
            }
        }

        // Method signature starts with `(`
        if chars.get(i) == Some(&'(') {
            let Some((params_raw, next_i)) = read_balanced(&chars, i, '(', ')') else {
                break;
            };
            i = skip_ws(&chars, next_i);
            let (ret_raw, next_i) = read_return_type_annotation(&chars, i);
            i = skip_ws(&chars, next_i);

            // Skip method body `{ ... }` or trailing `;`
            if chars.get(i) == Some(&'{') {
                if let Some((_, end_body)) = read_balanced(&chars, i, '{', '}') {
                    i = end_body;
                } else {
                    break;
                }
            } else if chars.get(i) == Some(&';') {
                i += 1;
            }

            if is_private || is_accessor || is_control_keyword(&name) {
                continue;
            }
            // Preserve public methods; only non-interface, non-struct classes emit constructors.
            let is_constructor = name == "constructor";
            if is_constructor && (kind == ClassKind::Interface || kind == ClassKind::Struct) {
                continue;
            }

            let params = parse_arkts_params(&params_raw);
            let (return_type, is_promise, native_ret) = if is_constructor {
                (
                    BoundType::Object {
                        native_name: class_name.to_owned(),
                        nullable: false,
                    },
                    false,
                    class_name.to_owned(),
                )
            } else {
                parse_arkts_return_type(&ret_raw)
            };
            let is_async = is_async_kw || is_promise;
            let native_signature = format!("({params_raw}): {native_ret}");
            let direct_call_path = format!("{package_name}#{class_name}.{name}");

            let return_nullable = matches!(
                return_type,
                BoundType::Object { nullable: true, .. }
            );
            methods.push(BoundMethod {
                name,
                openeasy_name: None,
                is_static,
                is_constructor,
                is_async,
                type_params,
                params,
                return_type,
                return_nullable,
                native_return_type: native_ret,
                native_signature,
                direct_call_path,
                call_kind: KotlinCallKind::Normal,
            });
        } else {
            // Field or property declaration — skip cleanly to next member.
            i = skip_member_remainder(&chars, i);
        }
    }

    methods
}

fn is_control_keyword(word: &str) -> bool {
    matches!(
        word,
        "if" | "for" | "while" | "switch" | "catch" | "return" | "throw" | "new" | "var"
    )
}

fn is_forbidden_decl_name(word: &str) -> bool {
    matches!(
        word,
        "any" | "unknown" | "var" | "let" | "const" | "class" | "function" | "interface" | "enum"
    )
}

fn skip_member_remainder(chars: &[char], mut i: usize) -> usize {
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;

    while i < chars.len() {
        let ch = chars[i];
        if ch == '\'' || ch == '"' || ch == '`' {
            let (_, next_i) = read_quoted_string(chars, i);
            i = next_i;
            continue;
        }
        match ch {
            '(' => paren += 1,
            ')' if paren > 0 => paren -= 1,
            '[' => bracket += 1,
            ']' if bracket > 0 => bracket -= 1,
            '{' => brace += 1,
            '}' => {
                if brace > 0 {
                    brace -= 1;
                    if brace == 0 && paren == 0 && bracket == 0 {
                        i += 1;
                        // Consume optional trailing `;`
                        let ws = skip_ws(chars, i);
                        if chars.get(ws) == Some(&';') {
                            return ws + 1;
                        }
                        return i;
                    }
                } else {
                    return i + 1;
                }
            }
            ';' if paren == 0 && bracket == 0 && brace == 0 => {
                return i + 1;
            }
            _ => {}
        }
        i += 1;
    }
    i
}

fn read_heritage_clause(chars: &[char], mut i: usize) -> (String, usize) {
    let mut out = String::new();
    let mut angle = 0i32;
    while i < chars.len() {
        let ch = chars[i];
        if ch == '{' && angle == 0 {
            break;
        }
        if angle == 0 && is_ident_start(ch) {
            let (word, _) = read_ident(chars, i);
            if word == "implements" || word == "extends" {
                break;
            }
        }
        match ch {
            '<' => angle += 1,
            '>' if angle > 0 => angle -= 1,
            _ => {}
        }
        out.push(ch);
        i += 1;
    }
    (out.trim().to_owned(), i)
}

fn read_return_type_annotation(chars: &[char], i: usize) -> (String, usize) {
    let mut cursor = skip_ws(chars, i);
    if chars.get(cursor) != Some(&':') {
        return (String::new(), cursor);
    }
    cursor += 1;
    let mut out = String::new();
    let mut angle = 0i32;
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut prev = '\0';

    while cursor < chars.len() {
        let ch = chars[cursor];
        if (ch == '{' || ch == ';') && angle == 0 && paren == 0 && bracket == 0 && brace == 0 {
            break;
        }
        match ch {
            '<' => angle += 1,
            '>' if prev != '=' && angle > 0 => angle -= 1,
            '(' => paren += 1,
            ')' if paren > 0 => paren -= 1,
            '[' => bracket += 1,
            ']' if bracket > 0 => bracket -= 1,
            '{' => brace += 1,
            '}' if brace > 0 => brace -= 1,
            _ => {}
        }
        out.push(ch);
        prev = ch;
        cursor += 1;
    }
    (normalize_ws(&out), cursor)
}
