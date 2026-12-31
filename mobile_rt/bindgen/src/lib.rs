//! `openeasy-bindgen` — Zero-dependency automatic Android AAR & HarmonyOS HAR
//! thin-wrapper binding generator for OpenEasy Mobile Runtime.

pub mod aar;
pub mod emit;
pub mod har;
pub mod jvm_class;
pub mod model;
pub mod zip_reader;

use std::path::Path;

use aar::{parse_aar_file, AarOptions};
use emit::{emit_all, EmittedFiles};
use har::{parse_har_path, HarOptions};
use model::{BindgenError, BindingPackage};

/// End-to-end helper: parses an Android `.aar` and emits `.ebind.json`, `.kt`, and `.e.d.txt`.
pub fn generate_aar_binding(
    aar_path: &Path,
    out_dir: &Path,
    options: &AarOptions,
) -> Result<(BindingPackage, EmittedFiles), BindgenError> {
    let pkg = parse_aar_file(aar_path, options)?;
    let files = emit_all(&pkg, out_dir)?;
    Ok((pkg, files))
}

/// End-to-end helper: parses a HarmonyOS HAR directory or `.ets` barrel and emits
/// `.ebind.json`, strict `.ets`, and `.e.d.txt`.
pub fn generate_har_binding(
    har_path: &Path,
    out_dir: &Path,
    options: &HarOptions,
) -> Result<(BindingPackage, EmittedFiles), BindgenError> {
    let pkg = parse_har_path(har_path, options)?;
    let files = emit_all(&pkg, out_dir)?;
    Ok((pkg, files))
}
