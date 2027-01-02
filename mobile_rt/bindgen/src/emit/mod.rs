//! Binding artifact emitters for OpenEasy `openeasy-bindgen`.
//!
//! Produces 3 clean output files per bound library:
//! 1. `<name>.ebind.json` — Machine-readable binding manifest.
//! 2. `<Name>ThinBinding.kt` (Android) or `<Name>ThinBinding.ets` (HarmonyOS strict ArkTS).
//! 3. `<name>.e.d.txt` — Authentic Chinese OpenEasy declaration stub.

mod arkts;
mod decl;
mod kotlin;

#[cfg(test)]
pub(crate) mod tests;

pub use arkts::emit_arkts_thin_wrapper;
pub use decl::emit_openeasy_declaration;
pub use kotlin::emit_kotlin_thin_wrapper;
pub(crate) use kotlin::unique_kotlin_object_name;

use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};

use crate::model::{to_pascal_case, BindgenError, BindingPackage, BoundParam, Platform};

/// Paths of the 3 emitted binding files on disk.
#[derive(Debug, Clone)]
pub struct EmittedFiles {
    pub manifest_json: PathBuf,
    pub thin_wrapper: PathBuf,
    pub declaration_stub: PathBuf,
}

/// Writes `.ebind.json`, `<Name>ThinBinding.{kt,ets}`, and `.e.d.txt` into `out_dir`.
pub fn emit_all(pkg: &BindingPackage, out_dir: &Path) -> Result<EmittedFiles, BindgenError> {
    fs::create_dir_all(out_dir)?;

    let binding_obj = if pkg.binding_object_name.trim().is_empty() {
        format!("{}ThinBinding", to_pascal_case(&pkg.name))
    } else {
        pkg.binding_object_name.trim().to_owned()
    };
    let manifest_path = out_dir.join(format!("{}.ebind.json", pkg.name));
    let wrapper_ext = match pkg.platform {
        Platform::Android => "kt",
        Platform::Harmony => "ets",
    };
    let wrapper_path = out_dir.join(format!("{binding_obj}.{wrapper_ext}"));
    let decl_path = out_dir.join(format!("{}.e.d.txt", pkg.name));

    let json_text = pkg.to_json();
    let wrapper_text = match pkg.platform {
        Platform::Android => emit_kotlin_thin_wrapper(pkg),
        Platform::Harmony => emit_arkts_thin_wrapper(pkg),
    };
    let decl_text = emit_openeasy_declaration(pkg);

    fs::write(&manifest_path, json_text)?;
    fs::write(&wrapper_path, wrapper_text)?;
    fs::write(&decl_path, decl_text)?;

    Ok(EmittedFiles {
        manifest_json: manifest_path,
        thin_wrapper: wrapper_path,
        declaration_stub: decl_path,
    })
}

pub(super) fn pick_receiver_name(params: &[BoundParam]) -> String {
    if !params.iter().any(|p| p.name == "target") {
        "target".to_owned()
    } else if !params.iter().any(|p| p.name == "instance") {
        "instance".to_owned()
    } else {
        "receiverRef".to_owned()
    }
}

pub(super) fn unique_param_name<F>(
    raw: &str,
    idx: usize,
    used: &mut HashSet<String>,
    sanitize: F,
) -> String
where
    F: Fn(&str) -> String,
{
    let raw_non_empty = if raw.is_empty() { "arg" } else { raw };
    let base = sanitize(raw_non_empty);
    if used.insert(base.clone()) {
        return base;
    }
    let stem = base.trim_matches('`');
    let fallback = sanitize(&format!("{stem}_{idx}"));
    if used.insert(fallback.clone()) {
        return fallback;
    }
    let mut n = idx + 1;
    loop {
        let cand = sanitize(&format!("{stem}_{n}"));
        if used.insert(cand.clone()) {
            return cand;
        }
        n += 1;
    }
}
