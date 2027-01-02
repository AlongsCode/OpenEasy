//! HarmonyOS NEXT HAR / ArkTS (`.ets` & `oh-package.json5`) binding extractor.
//!
//! Scans exported `class`, `struct`, `interface`, `enum`, and `function` declarations
//! along with public `static` and instance methods and strict ArkTS type annotations,
//! producing the unified `BindingPackage` model.

mod parser;
mod scanner;
mod types;

#[cfg(test)]
mod tests;

pub use parser::parse_ets_source;
pub use types::parse_arkts_type;

use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};

use scanner::{
    read_quoted_string, read_quoted_string_checked, skip_ws, strip_comments_preserve_strings,
};
use crate::model::{to_pascal_case, to_snake_id, BindgenError, BindingPackage, Platform};

const MAX_DIR_DEPTH: usize = 32;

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
