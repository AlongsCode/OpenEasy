//! HarmonyOS NEXT HAR / ArkTS (`.ets` & `oh-package.json5`) binding extractor.
//!
//! Scans exported `class`, `struct`, `interface`, `enum`, and `function` declarations
//! along with public `static` and instance methods and strict ArkTS type annotations,
//! producing the unified `BindingPackage` model.

use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};

use crate::model::{
    split_top_level_commas, to_pascal_case, to_snake_id, BindgenError, BindingPackage, BoundClass,
    BoundMethod, BoundParam, BoundType, ClassKind, KotlinCallKind, Platform,
};

const MAX_DIR_DEPTH: usize = 32;
const MAX_ARKTS_TYPE_DEPTH: usize = 32;

/// Options controlling HAR / `.ets` extraction and filtering.
#[derive(Debug, Clone, Default)]
pub struct HarOptions {
    pub name_override: Option<String>,
    pub filter: Option<String>,
    pub binding_package: Option<String>,
    pub max_classes: Option<usize>,
}

/// Parses a HarmonyOS HAR directory or `.ets` / `Index.ets` barrel file into a `BindingPackage`.
pub fn parse_har_path(path: &Path, options: &HarOptions) -> Result<BindingPackage, BindgenError> {
    if !path.exists() {
        return Err(BindgenError::new(format!(
            "HAR path does not exist: '{}'",
            path.display()
        )));
    }

    let (root_dir, files) = if path.is_dir() {
        let mut collected = Vec::new();
        collect_ets_files(path, 0, &mut collected)?;
        collected.sort();
        (path.to_path_buf(), collected)
    } else {
        let parent = path
            .parent()
            .map(Path::to_path_buf)
            .unwrap_or_else(|| PathBuf::from("."));
        let mut visited = HashSet::new();
        let mut collected = Vec::new();
        collect_ets_with_barrel_follows(path, &mut visited, &mut collected)?;
        (parent, collected)
    };

    let (pkg_name_opt, version) = find_oh_package_meta(&root_dir);
    let package_name = pkg_name_opt.unwrap_or_else(|| {
        root_dir
            .file_name()
            .and_then(|s| s.to_str())
            .unwrap_or("harmony_har")
            .to_owned()
    });

    let mut classes = Vec::new();
    for file in &files {
        let source = fs::read_to_string(file).map_err(|e| {
            BindgenError::new(format!("failed to read '{}': {e}", file.display()))
        })?;
        let rel = file
            .strip_prefix(&root_dir)
            .unwrap_or(file)
            .to_string_lossy()
            .replace('\\', "/");
        let parsed = parse_ets_source(&source, &rel, &package_name);
        for cls in parsed {
            if let Some(prefix) = options.filter.as_deref() {
                if !cls.name.starts_with(prefix) && !cls.qualified_name.starts_with(prefix) {
                    continue;
                }
            }
            classes.push(cls);
        }
    }

    classes.sort_by(|a, b| a.qualified_name.cmp(&b.qualified_name));
    if let Some(limit) = options.max_classes {
        classes.truncate(limit);
    }

    let alias = options
        .name_override
        .as_deref()
        .map(to_snake_id)
        .unwrap_or_else(|| derive_har_alias(&package_name));

    let binding_object_name = format!("{}ThinBinding", to_pascal_case(&alias));
    let binding_package = options
        .binding_package
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_owned)
        .unwrap_or_else(|| format!("./{binding_object_name}"));

    Ok(BindingPackage {
        schema_version: "1.0".to_owned(),
        name: alias,
        package_name,
        binding_package,
        binding_object_name,
        version,
        platform: Platform::Harmony,
        source_path: path.to_string_lossy().replace('\\', "/"),
        classes,
    })
}

fn derive_har_alias(package_name: &str) -> String {
    // `@openeasy/mobile-rt` -> `mobile_rt`
    let tail = package_name.rsplit('/').next().unwrap_or(package_name);
    to_snake_id(tail)
}

fn find_oh_package_meta(start_dir: &Path) -> (Option<String>, Option<String>) {
    let mut cur = Some(start_dir);
    for _ in 0..4 {
        let Some(dir) = cur else {
            break;
        };
        let candidate = dir.join("oh-package.json5");
        if candidate.is_file() {
            if let Ok(content) = fs::read_to_string(&candidate) {
                return parse_oh_package_json5(&content);
            }
        }
        cur = dir.parent();
    }
    (None, None)
}

/// Parses `"name"` and `"version"` from an `oh-package.json5` document.
pub fn parse_oh_package_json5(input: &str) -> (Option<String>, Option<String>) {
    let cleaned = strip_comments_preserve_strings(input);
    let name = extract_json5_string_field(&cleaned, "name");
    let version = extract_json5_string_field(&cleaned, "version");
    (name, version)
}

fn extract_json5_string_field(text: &str, key: &str) -> Option<String> {
    let chars: Vec<char> = text.chars().collect();
    let mut i = 0;
    let mut depth = 0i32;

    while i < chars.len() {
        match chars[i] {
            '{' => {
                depth += 1;
                i += 1;
            }
            '}' => {
                if depth > 0 {
                    depth -= 1;
                }
                i += 1;
            }
            '"' | '\'' if depth == 1 => {
                let (token, next_i, key_closed) = read_quoted_string_checked(&chars, i);
                if !key_closed {
                    return None;
                }
                i = skip_ws(&chars, next_i);
                if chars.get(i) == Some(&':') {
                    i = skip_ws(&chars, i + 1);
                    if token == key {
                        if matches!(chars.get(i), Some('"' | '\'')) {
                            let (val, _, val_closed) = read_quoted_string_checked(&chars, i);
                            if val_closed {
                                return Some(val);
                            }
                            return None;
                        }
                    }
                }
            }
            c if depth == 1 && (c.is_alphabetic() || c == '_' || c == '$') => {
                let start = i;
                while i < chars.len()
                    && (chars[i].is_alphanumeric() || chars[i] == '_' || chars[i] == '$')
                {
                    i += 1;
                }
                let ident: String = chars[start..i].iter().collect();
                i = skip_ws(&chars, i);
                if chars.get(i) == Some(&':') {
                    i = skip_ws(&chars, i + 1);
                    if ident == key && matches!(chars.get(i), Some('"' | '\'')) {
                        let (val, _, val_closed) = read_quoted_string_checked(&chars, i);
                        if val_closed {
                            return Some(val);
                        }
                        return None;
                    }
                }
            }
            '"' | '\'' => {
                let (_, next_i) = read_quoted_string(&chars, i);
                i = next_i;
            }
            _ => i += 1,
        }
    }
    None
}

fn collect_ets_files(
    dir: &Path,
    depth: usize,
    out: &mut Vec<PathBuf>,
) -> Result<(), BindgenError> {
    if depth > MAX_DIR_DEPTH {
        return Ok(());
    }
    let entries = fs::read_dir(dir)?;
    for entry in entries {
        let entry = entry?;
        let path = entry.path();
        let name = entry.file_name();
        let name_str = name.to_string_lossy();
        if path.is_dir() {
            if name_str.starts_with('.')
                || matches!(
                    name_str.as_ref(),
                    "node_modules" | "oh_modules" | "build" | "tests" | "test" | "target"
                )
            {
                continue;
            }
            collect_ets_files(&path, depth + 1, out)?;
        } else if path.extension().and_then(|e| e.to_str()) == Some("ets") {
            out.push(path);
        }
    }
    Ok(())
}

fn collect_ets_with_barrel_follows(
    file: &Path,
    visited: &mut HashSet<PathBuf>,
    out: &mut Vec<PathBuf>,
) -> Result<(), BindgenError> {
    let canon = fs::canonicalize(file).unwrap_or_else(|_| file.to_path_buf());
    if !visited.insert(canon) {
        return Ok(());
    }
    out.push(file.to_path_buf());

    let Ok(source) = fs::read_to_string(file) else {
        return Ok(());
    };
    let parent = file.parent().unwrap_or_else(|| Path::new("."));
    for spec in extract_barrel_reexports(&source) {
        if !spec.starts_with('.') {
            continue;
        }
        let candidates = [
            parent.join(&spec),
            parent.join(format!("{spec}.ets")),
            parent.join(&spec).join("Index.ets"),
        ];
        for cand in candidates {
            if cand.is_file() && cand.extension().and_then(|e| e.to_str()) == Some("ets") {
                collect_ets_with_barrel_follows(&cand, visited, out)?;
                break;
            }
        }
    }
    Ok(())
}

fn extract_barrel_reexports(source: &str) -> Vec<String> {
    let cleaned = strip_comments_preserve_strings(source);
    let mut specs = Vec::new();
    let mut rest = cleaned.as_str();
    while let Some(pos) = rest.find("export") {
        rest = &rest[pos + "export".len()..];
        let trimmed = rest.trim_start();
        if !(trimmed.starts_with('{') || trimmed.starts_with('*')) {
            continue;
        }
        let Some(from_pos) = trimmed.find("from") else {
            continue;
        };
        let after_from = trimmed[from_pos + "from".len()..].trim_start();
        let Some(quote) = after_from.chars().next().filter(|c| *c == '\'' || *c == '"') else {
            continue;
        };
        let after_quote = &after_from[1..];
        if let Some(end_q) = after_quote.find(quote) {
            specs.push(after_quote[..end_q].to_owned());
        }
    }
    specs
}

// ============================================================================
// ArkTS Declaration Scanner
// ============================================================================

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

fn parse_type_param_names(raw: &str) -> Vec<String> {
    split_top_level_commas(raw)
        .into_iter()
        .filter_map(|part| {
            let name = part
                .split(|c: char| c.is_whitespace() || c == '=' || c == ':')
                .next()?
                .trim();
            if name.is_empty() {
                None
            } else {
                Some(name.to_owned())
            }
        })
        .collect()
}

fn parse_arkts_params(params_raw: &str) -> Vec<BoundParam> {
    let mut params = Vec::new();
    for part in split_top_level_commas(params_raw) {
        let mut s = part.trim();
        if s.is_empty() {
            continue;
        }
        let mut variadic = false;
        if let Some(rest) = s.strip_prefix("...") {
            variadic = true;
            s = rest.trim_start();
        }

        // Split off top-level `= defaultExpr` (ignoring `=>` in function types).
        let (before_eq, has_default) = split_default_value(s);
        let mut optional = has_default;

        // Split parameter name and `: Type` at first top-level `:`.
        let (name_part, type_part) = match find_top_level_colon(before_eq) {
            Some(colon_idx) => (before_eq[..colon_idx].trim(), before_eq[colon_idx + 1..].trim()),
            None => (before_eq.trim(), "Object"),
        };

        let clean_name = if let Some(stripped) = name_part.strip_suffix('?') {
            optional = true;
            stripped.trim()
        } else {
            name_part
        };
        if clean_name.is_empty() {
            continue;
        }

        let clean_type = normalize_ws(type_part);
        let (bound_type, _) = parse_arkts_type(&clean_type);
        let nullable = matches!(bound_type, BoundType::Object { nullable: true, .. })
            || clean_type.contains("| null")
            || clean_type.contains("| undefined");
        params.push(BoundParam {
            name: clean_name.to_owned(),
            param_type: bound_type,
            native_type: clean_type,
            optional,
            nullable,
            variadic,
        });
    }
    params
}

fn split_default_value(s: &str) -> (&str, bool) {
    let bytes = s.as_bytes();
    let mut angle = 0i32;
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut quote: Option<u8> = None;
    let mut i = 0;
    while i < bytes.len() {
        let b = bytes[i];
        if let Some(q) = quote {
            if b == b'\\' {
                i += 2;
                continue;
            }
            if b == q {
                quote = None;
            }
            i += 1;
            continue;
        }
        match b {
            b'\'' | b'"' | b'`' => quote = Some(b),
            b'<' => angle += 1,
            b'>' if i > 0 && bytes[i - 1] != b'=' && angle > 0 => angle -= 1,
            b'(' => paren += 1,
            b')' if paren > 0 => paren -= 1,
            b'[' => bracket += 1,
            b']' if bracket > 0 => bracket -= 1,
            b'{' => brace += 1,
            b'}' if brace > 0 => brace -= 1,
            b'=' if angle == 0
                && paren == 0
                && bracket == 0
                && brace == 0
                && bytes.get(i + 1) != Some(&b'>')
                && bytes.get(i + 1) != Some(&b'=') =>
            {
                return (s[..i].trim(), true);
            }
            _ => {}
        }
        i += 1;
    }
    (s.trim(), false)
}

fn find_top_level_colon(s: &str) -> Option<usize> {
    let mut paren = 0i32;
    let mut angle = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    for (idx, ch) in s.char_indices() {
        match ch {
            '(' => paren += 1,
            ')' if paren > 0 => paren -= 1,
            '<' => angle += 1,
            '>' if angle > 0 => angle -= 1,
            '[' => bracket += 1,
            ']' if bracket > 0 => bracket -= 1,
            '{' => brace += 1,
            '}' if brace > 0 => brace -= 1,
            ':' if paren == 0 && angle == 0 && bracket == 0 && brace == 0 => return Some(idx),
            _ => {}
        }
    }
    None
}

fn parse_arkts_return_type(raw: &str) -> (BoundType, bool, String) {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return (BoundType::Void, false, "void".to_owned());
    }
    let (ty, is_promise) = parse_arkts_type(trimmed);
    (ty, is_promise, trimmed.to_owned())
}

/// Parses an ArkTS type annotation into `(BoundType, is_promise)`.
pub fn parse_arkts_type(raw: &str) -> (BoundType, bool) {
    parse_arkts_type_depth(raw, 0)
}

fn parse_arkts_type_depth(raw: &str, depth: usize) -> (BoundType, bool) {
    if depth > MAX_ARKTS_TYPE_DEPTH {
        return (
            BoundType::Object {
                native_name: "Object".to_owned(),
                nullable: false,
            },
            false,
        );
    }
    let s = raw.trim().strip_prefix("readonly ").unwrap_or(raw.trim()).trim();
    if s.is_empty() || s == "void" || s == "undefined" {
        return (BoundType::Void, false);
    }

    // Split top-level union `T | undefined | null` before unwrapping generics so
    // `Promise<string> | Promise<number>` is not mis-parsed as a single Promise.
    let union_parts = split_top_level_union(s);
    if union_parts.len() > 1 {
        let mut nullable = false;
        let mut non_null = Vec::new();
        for part in union_parts {
            let p = part.trim();
            if p == "undefined" || p == "null" {
                nullable = true;
            } else {
                non_null.push(p.to_owned());
            }
        }
        if non_null.len() == 1 {
            let (mut base, is_p) = parse_arkts_type_depth(&non_null[0], depth + 1);
            if nullable {
                if let BoundType::Object {
                    nullable: ref mut n,
                    ..
                } = base
                {
                    *n = true;
                }
            }
            return (base, is_p);
        }
        return (
            BoundType::Object {
                native_name: "Object".to_owned(),
                nullable,
            },
            false,
        );
    }

    // Unwrap `Promise<T>`
    if let Some(inner) = strip_generic_wrapper(s, "Promise") {
        let (inner_ty, _) = parse_arkts_type_depth(inner, depth + 1);
        return (inner_ty, true);
    }

    // Array forms: `T[]` or `Array<T>`
    if let Some(elem) = s.strip_suffix("[]") {
        let elem_trimmed = elem.trim();
        let inner_clean = elem_trimmed
            .strip_prefix('(')
            .and_then(|x| x.strip_suffix(')'))
            .unwrap_or(elem_trimmed);
        let (elem_ty, _) = parse_arkts_type_depth(inner_clean, depth + 1);
        return (BoundType::Array(Box::new(elem_ty)), false);
    }
    if let Some(inner) = strip_generic_wrapper(s, "Array") {
        let (elem_ty, _) = parse_arkts_type_depth(inner, depth + 1);
        return (BoundType::Array(Box::new(elem_ty)), false);
    }

    let ty = match s {
        "string" => BoundType::String,
        "number" => BoundType::Double,
        "bigint" => BoundType::Long,
        "boolean" => BoundType::Bool,
        "Uint8Array" | "ArrayBuffer" => BoundType::Bytes,
        "void" | "never" => BoundType::Void,
        other => BoundType::Object {
            native_name: other.to_owned(),
            nullable: false,
        },
    };
    (ty, false)
}

fn strip_generic_wrapper<'a>(s: &'a str, wrapper: &str) -> Option<&'a str> {
    let rest = s.strip_prefix(wrapper)?.trim_start();
    if !rest.starts_with('<') || !rest.ends_with('>') {
        return None;
    }
    // Verify the leading `<` matches the VERY LAST `>` (balanced angle brackets).
    let mut depth = 0i32;
    let mut prev = '\0';
    let last_idx = rest.len() - 1;
    for (idx, ch) in rest.char_indices() {
        if ch == '<' {
            depth += 1;
        } else if ch == '>' && prev != '=' {
            depth -= 1;
            if depth == 0 {
                if idx != last_idx {
                    return None;
                }
                return Some(rest[1..last_idx].trim());
            }
        }
        prev = ch;
    }
    None
}

fn split_top_level_union(s: &str) -> Vec<String> {
    let mut parts = Vec::new();
    let mut cur = String::new();
    let mut angle = 0i32;
    let mut paren = 0i32;
    let mut bracket = 0i32;
    let mut brace = 0i32;
    let mut prev = '\0';

    for ch in s.chars() {
        match ch {
            '<' => {
                angle += 1;
                cur.push(ch);
            }
            '>' => {
                if prev != '=' && angle > 0 {
                    angle -= 1;
                }
                cur.push(ch);
            }
            '(' => {
                paren += 1;
                cur.push(ch);
            }
            ')' => {
                if paren > 0 {
                    paren -= 1;
                }
                cur.push(ch);
            }
            '[' => {
                bracket += 1;
                cur.push(ch);
            }
            ']' => {
                if bracket > 0 {
                    bracket -= 1;
                }
                cur.push(ch);
            }
            '{' => {
                brace += 1;
                cur.push(ch);
            }
            '}' => {
                if brace > 0 {
                    brace -= 1;
                }
                cur.push(ch);
            }
            '|' if angle == 0 && paren == 0 && bracket == 0 && brace == 0 => {
                parts.push(cur.trim().to_owned());
                cur.clear();
            }
            _ => cur.push(ch),
        }
        prev = ch;
    }
    if !cur.trim().is_empty() {
        parts.push(cur.trim().to_owned());
    }
    parts
}

// ============================================================================
// Comment & Balanced-Delimiter Helpers
// ============================================================================

/// Strips `//` and `/* ... */` comments while preserving string, template, and regex literals.
fn strip_comments_preserve_strings(input: &str) -> String {
    let chars: Vec<char> = input.chars().collect();
    let mut out = String::with_capacity(input.len());
    let mut i = 0;
    let mut last_sig: char = '\0';

    while i < chars.len() {
        let ch = chars[i];
        if ch == '\'' || ch == '"' || ch == '`' {
            let (raw_end, _, _) = scan_string_end(&chars, i);
            for &c in &chars[i..raw_end] {
                out.push(c);
            }
            i = raw_end;
            last_sig = ch;
            continue;
        }
        if ch == '/' && chars.get(i + 1) == Some(&'/') {
            i += 2;
            while i < chars.len() && chars[i] != '\n' {
                i += 1;
            }
            out.push(' ');
            continue;
        }
        if ch == '/' && chars.get(i + 1) == Some(&'*') {
            i += 2;
            while i + 1 < chars.len() && !(chars[i] == '*' && chars[i + 1] == '/') {
                if chars[i] == '\n' {
                    out.push('\n');
                }
                i += 1;
            }
            i = (i + 2).min(chars.len());
            out.push(' ');
            continue;
        }
        // Handle JS/ArkTS regex literals (e.g. `/\\/g`) after expression-starting punctuation.
        if ch == '/'
            && matches!(
                last_sig,
                '\0' | '(' | '=' | ',' | ':' | '[' | '!' | '&' | '|' | '?' | ';' | '{' | '}'
            )
        {
            if let Some(regex_end) = try_scan_regex_literal(&chars, i) {
                for _ in i..regex_end {
                    out.push(' ');
                }
                i = regex_end;
                last_sig = '/';
                continue;
            }
        }
        out.push(ch);
        if !ch.is_whitespace() {
            last_sig = ch;
        }
        i += 1;
    }
    out
}

fn try_scan_regex_literal(chars: &[char], start: usize) -> Option<usize> {
    let mut i = start + 1;
    let mut in_class = false;
    while i < chars.len() {
        let ch = chars[i];
        if ch == '\n' || ch == '\r' {
            return None;
        }
        if ch == '\\' {
            i += 2;
            continue;
        }
        if ch == '[' {
            in_class = true;
        } else if ch == ']' {
            in_class = false;
        } else if ch == '/' && !in_class {
            i += 1;
            while i < chars.len() && chars[i].is_ascii_alphabetic() {
                i += 1;
            }
            return Some(i);
        }
        i += 1;
    }
    None
}

fn scan_string_end(chars: &[char], start: usize) -> (usize, String, bool) {
    let quote = chars[start];
    let mut i = start + 1;
    let mut val = String::new();
    while i < chars.len() {
        let ch = chars[i];
        if ch == '\\' && i + 1 < chars.len() {
            val.push(chars[i + 1]);
            i += 2;
            continue;
        }
        if ch == quote {
            return (i + 1, val, true);
        }
        val.push(ch);
        i += 1;
    }
    (i, val, false)
}

fn read_quoted_string(chars: &[char], start: usize) -> (String, usize) {
    let (end, val, _) = scan_string_end(chars, start);
    (val, end)
}

fn read_quoted_string_checked(chars: &[char], start: usize) -> (String, usize, bool) {
    let (end, val, closed) = scan_string_end(chars, start);
    (val, end, closed)
}

fn read_balanced(chars: &[char], start: usize, open: char, close: char) -> Option<(String, usize)> {
    if chars.get(start) != Some(&open) {
        return None;
    }
    let mut depth = 0i32;
    let mut i = start;
    let mut prev = '\0';
    while i < chars.len() {
        let ch = chars[i];
        if ch == '\'' || ch == '"' || ch == '`' {
            let (next_i, _, _) = scan_string_end(chars, i);
            i = next_i;
            prev = ch;
            continue;
        }
        if ch == open {
            depth += 1;
        } else if ch == close && !(open == '<' && prev == '=') {
            depth -= 1;
            if depth == 0 {
                let inner: String = chars[start + 1..i].iter().collect();
                return Some((inner, i + 1));
            }
        }
        prev = ch;
        i += 1;
    }
    None
}

fn skip_ws(chars: &[char], mut i: usize) -> usize {
    while i < chars.len() && chars[i].is_whitespace() {
        i += 1;
    }
    i
}

fn is_ident_start(ch: char) -> bool {
    ch.is_alphabetic() || ch == '_' || ch == '$'
}

fn is_ident_continue(ch: char) -> bool {
    ch.is_alphanumeric() || ch == '_' || ch == '$'
}

fn read_ident(chars: &[char], start: usize) -> (String, usize) {
    let mut i = start;
    while i < chars.len() && is_ident_continue(chars[i]) {
        i += 1;
    }
    (chars[start..i].iter().collect(), i)
}

fn normalize_ws(s: &str) -> String {
    s.split_whitespace().collect::<Vec<_>>().join(" ")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parse_oh_package_json5_with_comments() {
        let json5 = r#"
        {
          // HarmonyOS library package metadata
          name: '@openeasy/mobile-rt',
          "version": "0.1.0",
          /* block comment */
          "main": "Index.ets",
        }
        "#;
        let (name, version) = parse_oh_package_json5(json5);
        assert_eq!(name.as_deref(), Some("@openeasy/mobile-rt"));
        assert_eq!(version.as_deref(), Some("0.1.0"));
    }

    #[test]
    fn parse_ets_classes_structs_interfaces_and_functions() {
        let sample = r#"
        export interface E主题色板 {
          readonly BgCanvas: string;
          取主色(): string;
        }

        @Component
        export struct ELiquidGlassCard {
          @Prop 圆角: number = 24;
          private 内部辅助(): void {}
          build(): void {}
        }

        export class EBytes {
          private static 隐藏方法(): void {}
          constructor(初始: Uint8Array) {}
          static 到字节集(文本: string): Uint8Array {
            const x: string = 文本.replace(/\\/g, '/');
            return new Uint8Array(0);
          }
          async 计算摘要(数据: Uint8Array, 大写: boolean = false): Promise<string> {
            return '';
          }
        }

        export function 夹紧(数值: number, 最小: number, 最大: number): number {
          return 数值;
        }
        "#;

        let classes = parse_ets_source(sample, "src/main/ets/core/EBytes.ets", "@openeasy/demo");
        assert_eq!(classes.len(), 4);

        let iface = classes.iter().find(|c| c.name == "E主题色板").expect("iface");
        assert_eq!(iface.kind, ClassKind::Interface);
        assert_eq!(iface.methods.len(), 1);
        assert_eq!(iface.methods[0].name, "取主色");
        assert_eq!(iface.methods[0].return_type, BoundType::String);

        let st = classes
            .iter()
            .find(|c| c.name == "ELiquidGlassCard")
            .expect("struct");
        assert_eq!(st.kind, ClassKind::Struct);
        assert_eq!(st.methods.len(), 1);
        assert_eq!(st.methods[0].name, "build");

        let cls = classes.iter().find(|c| c.name == "EBytes").expect("class");
        assert_eq!(cls.kind, ClassKind::Class);
        // private 隐藏方法 must be excluded; constructor + 到字节集 + 计算摘要 included
        assert_eq!(cls.methods.len(), 3);
        let to_bytes = cls.methods.iter().find(|m| m.name == "到字节集").unwrap();
        assert!(to_bytes.is_static);
        assert_eq!(to_bytes.return_type, BoundType::Bytes);
        let digest = cls.methods.iter().find(|m| m.name == "计算摘要").unwrap();
        assert!(digest.is_async);
        assert_eq!(digest.return_type, BoundType::String);
        assert!(digest.params[1].optional);

        let module = classes
            .iter()
            .find(|c| c.kind == ClassKind::Module)
            .expect("module");
        assert_eq!(module.methods.len(), 1);
        assert_eq!(module.methods[0].name, "夹紧");
    }

    #[test]
    fn parse_malformed_oh_package_json5_never_panics() {
        // Empty / garbage / unclosed block comment
        assert_eq!(parse_oh_package_json5(""), (None, None));
        assert_eq!(parse_oh_package_json5("not json5 at all {{{"), (None, None));
        assert_eq!(parse_oh_package_json5("/* unclosed comment { name: 'x'"), (None, None));

        // Unclosed string values must be rejected cleanly (not returned as garbage).
        assert_eq!(parse_oh_package_json5("{ \"name\": \"unclosed"), (None, None));
        assert_eq!(parse_oh_package_json5("{ name: 'trailing_slash\\"), (None, None));

        // Non-string values for name/version return None.
        assert_eq!(parse_oh_package_json5("{ name: 123, version: true }"), (None, None));

        // Stray closing braces before valid object must not underflow depth.
        let recovered = parse_oh_package_json5("}}} { name: '@demo/recovered', version: '1.2.3' }");
        assert_eq!(recovered.0.as_deref(), Some("@demo/recovered"));
        assert_eq!(recovered.1.as_deref(), Some("1.2.3"));

        // Nested objects with "name" should not shadow top-level "name".
        let nested = r#"{
            "dependencies": { "name": "wrong-inner", "version": "9.9.9" },
            "name": "@demo/top",
            "version": "0.2.0"
        }"#;
        let (n, v) = parse_oh_package_json5(nested);
        assert_eq!(n.as_deref(), Some("@demo/top"));
        assert_eq!(v.as_deref(), Some("0.2.0"));
    }

    #[test]
    fn parse_ets_handles_unclosed_comments_strings_regexes_and_delimiters() {
        let hostile_inputs = [
            "/* unclosed block comment",
            "export class A { foo(): void { const s = \"unclosed string",
            "export class B { bar(): void { const s = 'unclosed with backslash\\",
            "export class C { baz(): void { const t = `unclosed template ${x}",
            "export class D { re(): void { const r = /unclosed_regex\n const y = 1; } }",
            "export class E { re2(): void { const r = /unclosed[charclass\\",
            "export class F { re3(): void { const r = /trailing_escape\\",
            "export class G<T extends Map<string, number { m(x: string",
            "export class H { @Watch('unclosed(\n foo<T(a: number): void {",
            "export function broken(a: string, b: Map<string,",
            "export class any { foo(): void {} }\nexport function var(): void {}",
            "// line comment at EOF without newline",
        ];
        for (idx, src) in hostile_inputs.iter().enumerate() {
            let classes = parse_ets_source(src, &format!("hostile_{idx}.ets"), "@test/fuzz");
            // Forbidden names `any`/`var` must never be emitted.
            for cls in &classes {
                assert_ne!(cls.name, "any");
                assert_ne!(cls.name, "var");
                assert_ne!(cls.name, "unknown");
            }
        }

        // Valid class before an unclosed comment at tail is still extracted cleanly.
        let partial = r#"
        export class GoodBeforeTail {
          static ping(x: number): string {
            const re = /unclosed_single_line
            return "ok";
          }
        }
        /* unclosed trailing comment
        "#;
        let parsed = parse_ets_source(partial, "GoodBeforeTail.ets", "@test/ok");
        assert_eq!(parsed.len(), 1);
        assert_eq!(parsed[0].name, "GoodBeforeTail");
        assert_eq!(parsed[0].methods.len(), 1);
        assert_eq!(parsed[0].methods[0].name, "ping");
    }

    #[test]
    fn parse_ets_handles_deep_generic_types_and_unions() {
        let src = r#"
        export class DeepGenericService {
          static fetchTable(
            matrix: Map<string, Array<Promise<number>>>,
            items: Array<Promise<number>>,
            opt?: Promise<string> | Promise<number>
          ): Promise<Map<string, Array<Promise<number>>>> {
            return Promise.resolve(matrix);
          }
        }
        "#;
        let classes = parse_ets_source(src, "DeepGenericService.ets", "@openeasy/deep");
        assert_eq!(classes.len(), 1);
        assert_eq!(classes[0].methods.len(), 1);
        let m = &classes[0].methods[0];
        assert_eq!(m.name, "fetchTable");
        assert!(m.is_async);
        assert_eq!(m.params.len(), 3);

        // Param 0: Map<string, Array<Promise<number>>>
        assert_eq!(
            m.params[0].param_type,
            BoundType::Object {
                native_name: "Map<string, Array<Promise<number>>>".to_owned(),
                nullable: false,
            }
        );
        // Param 1: Array<Promise<number>> -> Array(Double)
        assert_eq!(
            m.params[1].param_type,
            BoundType::Array(Box::new(BoundType::Double))
        );
        // Param 2: Promise<string> | Promise<number> -> union Object (NOT mis-unwrapped!)
        assert!(m.params[2].optional);
        assert_eq!(
            m.params[2].param_type,
            BoundType::Object {
                native_name: "Object".to_owned(),
                nullable: false,
            }
        );
        // Return: unwrapped Promise -> Map<string, Array<Promise<number>>>
        assert_eq!(
            m.return_type,
            BoundType::Object {
                native_name: "Map<string, Array<Promise<number>>>".to_owned(),
                nullable: false,
            }
        );

        // Deeply nested generics (60 layers) must cap cleanly without stack overflow.
        let deep_type = format!("{}number{}", "Array<".repeat(60), ">".repeat(60));
        let (ty, is_p) = parse_arkts_type(&deep_type);
        assert!(!is_p);
        assert!(matches!(ty, BoundType::Array(_)));
    }

    #[test]
    fn parse_har_path_errors_cleanly_on_missing_path() {
        let missing = Path::new("nonexistent_har_dir_123456789");
        assert!(parse_har_path(missing, &HarOptions::default()).is_err());
    }
}
