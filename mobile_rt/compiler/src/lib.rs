//! OpenEasy Mobile Dual-Target Compiler (`openeasy-mobilec`).
//!
//! Compiles Easy (`"standard": "easy"`) mobile projects (`*.eproj` + `src/*.ez` + `*.ui.ez`) and
//! legacy `*.e.txt` mobile programs into both:
//! - Android Jetpack Compose (`GeneratedMobileApp.kt`)
//! - HarmonyOS NEXT strict ArkTS + ArkUI (`GeneratedMobileApp.ets`)

pub mod ast;
pub mod checker;
pub mod ebind;
pub mod emit_arkts;
pub mod emit_kotlin;
pub mod json;
pub mod lexer;
pub mod parser;
pub mod preprocess;
pub mod project;
pub mod span;
pub mod ui_ez;

use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};

use ast::Program;
use checker::{check_program_with_bindings, CoreSpec};
use ebind::{ExternalBinding, ExternalBindings};
use emit_arkts::emit_arkts_with_bindings;
use emit_kotlin::emit_kotlin_with_bindings;
use lexer::tokenize;
use parser::parse;
use preprocess::preprocess;
use project::{discover_paired_ui_ez, is_eproj_path, EasyMobileProject};
use span::{Diagnostic, Severity, Target, TargetSelection};
use ui_ez::parse_ui_ez_for_target;

/// An additional source (`*.ez` / `*.win.ez`) or UI (`*.ui.ez`) file loaded from `sourceDir`
/// of a multi-file OpenEasy project.
#[derive(Debug, Clone)]
pub struct ExtraSourceFile {
    pub path: PathBuf,
    pub label: String,
    pub text: String,
}

/// A resolved compiler input loaded from either a `*.eproj` project or a standalone
/// `*.ez` / `*.win.ez` / `*.e.txt` source file (with optional paired `*.ui.ez`).
#[derive(Debug, Clone)]
pub struct ResolvedInput {
    pub source_path: PathBuf,
    pub source_dir: PathBuf,
    pub source_label: String,
    pub source_text: String,
    pub ui_path: Option<PathBuf>,
    pub ui_text: Option<String>,
    pub extra_sources: Vec<ExtraSourceFile>,
    pub extra_uis: Vec<ExtraSourceFile>,
    pub project: Option<EasyMobileProject>,
    pub default_selection: TargetSelection,
    pub default_ast_target: Target,
    pub preloaded_bindings: ExternalBindings,
}

impl ResolvedInput {
    /// Load either a `*.eproj` project or a `*.ez` / `*.win.ez` / `*.e.txt` source file.
    pub fn load(input_path: &Path) -> Result<Self, String> {
        if is_eproj_path(input_path) {
            let proj = EasyMobileProject::load_from_file(input_path)?;
            let preloaded_bindings = proj.load_external_bindings()?;
            let source_text = fs::read_to_string(&proj.entry_source_path).map_err(|e| {
                format!(
                    "无法读取工程入口源文件 '{}': {e}",
                    proj.entry_source_path.display()
                )
            })?;
            let ui_text = match &proj.entry_ui_path {
                Some(ui_p) => Some(fs::read_to_string(ui_p).map_err(|e| {
                    format!("无法读取工程界面文件 '{}': {e}", ui_p.display())
                })?),
                None => None,
            };

            let discovered = proj.discover_additional_files()?;
            let mut extra_sources = Vec::with_capacity(discovered.extra_sources.len());
            for path in discovered.extra_sources {
                let text = fs::read_to_string(&path).map_err(|e| {
                    format!("无法读取工程扩展源文件 '{}': {e}", path.display())
                })?;
                let label = path.display().to_string();
                extra_sources.push(ExtraSourceFile { path, label, text });
            }
            let mut extra_uis = Vec::with_capacity(discovered.extra_uis.len());
            for path in discovered.extra_uis {
                let text = fs::read_to_string(&path).map_err(|e| {
                    format!("无法读取工程扩展界面文件 '{}': {e}", path.display())
                })?;
                let label = path.display().to_string();
                extra_uis.push(ExtraSourceFile { path, label, text });
            }

            let source_dir = proj
                .entry_source_path
                .parent()
                .filter(|p| !p.as_os_str().is_empty())
                .map(Path::to_path_buf)
                .unwrap_or_else(|| proj.project_dir.clone());
            let default_selection = proj.target.default_selection();
            let default_ast_target = proj.target.default_ast_target();
            let source_path = proj.entry_source_path.clone();
            let source_label = proj.entry_source_raw.clone();
            let ui_path = proj.entry_ui_path.clone();

            Ok(Self {
                source_path,
                source_dir,
                source_label,
                source_text,
                ui_path,
                ui_text,
                extra_sources,
                extra_uis,
                project: Some(proj),
                default_selection,
                default_ast_target,
                preloaded_bindings,
            })
        } else {
            let source_text = fs::read_to_string(input_path)
                .map_err(|e| format!("无法读取源文件 '{}': {e}", input_path.display()))?;
            let ui_path = discover_paired_ui_ez(input_path);
            let ui_text = match &ui_path {
                Some(ui_p) => Some(fs::read_to_string(ui_p).map_err(|e| {
                    format!("无法读取配对界面文件 '{}': {e}", ui_p.display())
                })?),
                None => None,
            };
            let source_dir = input_path
                .parent()
                .filter(|p| !p.as_os_str().is_empty())
                .map(Path::to_path_buf)
                .unwrap_or_else(|| PathBuf::from("."));
            let source_label = input_path
                .file_name()
                .map(|s| s.to_string_lossy().into_owned())
                .unwrap_or_else(|| input_path.display().to_string());

            Ok(Self {
                source_path: input_path.to_path_buf(),
                source_dir,
                source_label,
                source_text,
                ui_path,
                ui_text,
                extra_sources: Vec::new(),
                extra_uis: Vec::new(),
                project: None,
                default_selection: TargetSelection::Both,
                default_ast_target: Target::Android,
                preloaded_bindings: ExternalBindings::new(),
            })
        }
    }
}

/// Diagnostic batch tagged with the exact source file(s) and text they originated from.
#[derive(Debug, Clone)]
pub struct DiagnosticReport {
    pub file_label: String,
    pub source: String,
    pub ui_file_label: Option<String>,
    pub ui_source: Option<String>,
    pub extra_files: Vec<(String, String)>,
    pub diagnostics: Vec<Diagnostic>,
}

impl DiagnosticReport {
    /// Render all diagnostics against their matching source file (`file_label`, `ui_file_label`,
    /// or any extra discovered project file).
    pub fn render_all(&self) -> String {
        let mut out = String::new();
        for diag in &self.diagnostics {
            if let Some(ref diag_file) = diag.file {
                if let (Some(ref ui_label), Some(ref ui_src)) =
                    (&self.ui_file_label, &self.ui_source)
                {
                    if diag_file == ui_label {
                        out.push_str(&diag.render(ui_label, ui_src));
                        continue;
                    }
                }
                if let Some((label, src)) = self.extra_files.iter().find(|(l, _)| l == diag_file) {
                    out.push_str(&diag.render(label, src));
                    continue;
                }
            }
            out.push_str(&diag.render(&self.file_label, &self.source));
        }
        out
    }
}

/// Resolve the runtime specification (`mobile_core.json`) from an explicit path, auto-discovery,
/// or built-in fallback.
pub fn resolve_spec(
    explicit: Option<&Path>,
    input_path: Option<&Path>,
) -> Result<(CoreSpec, Option<PathBuf>), String> {
    if let Some(path) = explicit {
        let spec = CoreSpec::load_from_file(path)?;
        return Ok((spec, Some(path.to_path_buf())));
    }
    if let Some(found) = CoreSpec::discover(input_path) {
        let spec = CoreSpec::load_from_file(&found)?;
        return Ok((spec, Some(found)));
    }
    Ok((CoreSpec::builtin_fallback(), None))
}

/// Preprocess, lex, and parse source code for a specific [`Target`].
pub fn parse_for_target(source: &str, target: Target) -> Result<Program, Vec<Diagnostic>> {
    let preprocessed = preprocess(source, target)?;
    let tokens = tokenize(&preprocessed)?;
    parse(&tokens)
}

/// Resolve in-source `.引用外部库` declarations relative to each file's directory (falling back
/// to `base_dir`), layered over `preloaded`.
pub fn resolve_program_bindings(
    program: &Program,
    base_dir: Option<&Path>,
    preloaded: &ExternalBindings,
) -> Result<ExternalBindings, Vec<Diagnostic>> {
    let mut merged = preloaded.clone();
    let mut seen_in_source: HashSet<String> = HashSet::new();
    let mut diags: Vec<Diagnostic> = Vec::new();
    let fallback_root = base_dir.unwrap_or_else(|| Path::new("."));

    for decl in &program.external_bindings {
        if !seen_in_source.insert(decl.alias.clone()) {
            let mut diag = Diagnostic::error(
                format!("重复声明外部库别名 '{}'", decl.alias),
                Some(decl.span),
            );
            if let Some(ref f) = decl.source_file {
                diag = diag.with_file(f.clone());
            }
            diags.push(diag);
            continue;
        }
        let manifest_p = Path::new(&decl.manifest_path);
        let resolved = if manifest_p.is_absolute() {
            manifest_p.to_path_buf()
        } else if let Some(ref decl_dir) = decl.base_dir {
            let candidate = decl_dir.join(manifest_p);
            if candidate.is_file() {
                candidate
            } else {
                fallback_root.join(manifest_p)
            }
        } else {
            fallback_root.join(manifest_p)
        };
        match ExternalBinding::load_from_file(&decl.alias, &resolved) {
            Ok(binding) => merged.insert(binding),
            Err(err) => {
                let mut diag = Diagnostic::error(err, Some(decl.span))
                    .with_hint("请检查 .引用外部库 指定的 .ebind.json 路径是否存在且格式正确");
                if let Some(ref f) = decl.source_file {
                    diag = diag.with_file(f.clone());
                }
                diags.push(diag);
            }
        }
    }

    if diags.is_empty() {
        Ok(merged)
    } else {
        Err(diags)
    }
}

fn collect_extra_file_sources(input: &ResolvedInput) -> Vec<(String, String)> {
    let mut files = Vec::with_capacity(input.extra_sources.len() + input.extra_uis.len());
    for f in &input.extra_sources {
        files.push((f.label.clone(), f.text.clone()));
    }
    for f in &input.extra_uis {
        files.push((f.label.clone(), f.text.clone()));
    }
    files
}

/// Parse a [`ResolvedInput`] (`.eproj`, `.ez`/`.win.ez` + optional `.ui.ez`, or `.e.txt`)
/// for a concrete [`Target`], applying `.eproj` metadata defaults, merging discovered multi-file
/// modules, and loading all external bindings.
pub fn parse_input_for_target(
    input: &ResolvedInput,
    target: Target,
) -> Result<(Program, ExternalBindings), DiagnosticReport> {
    let main_label = input.source_path.display().to_string();
    let mut program = parse_for_target(&input.source_text, target).map_err(|diagnostics| {
        DiagnosticReport {
            file_label: main_label.clone(),
            source: input.source_text.clone(),
            ui_file_label: None,
            ui_source: None,
            extra_files: Vec::new(),
            diagnostics,
        }
    })?;

    if let Some(ref proj) = input.project {
        if !program.has_explicit_app_name && !proj.name.is_empty() {
            program.app_name = proj.name.clone();
        }
        if !program.has_explicit_package_name && !proj.package_name.is_empty() {
            program.package_name = proj.package_name.clone();
        }
    }

    if let (Some(ui_path), Some(ui_text)) = (&input.ui_path, &input.ui_text) {
        let ui_label = ui_path.display().to_string();
        let ui_doc = parse_ui_ez_for_target(ui_text, target).map_err(|diagnostics| {
            DiagnosticReport {
                file_label: ui_label.clone(),
                source: ui_text.clone(),
                ui_file_label: None,
                ui_source: None,
                extra_files: Vec::new(),
                diagnostics,
            }
        })?;
        if program.assembly_name.is_none() {
            program.assembly_name = ui_doc.assembly;
        }
        for lib in ui_doc.uses {
            if !program.imports.contains(&lib) {
                program.imports.push(lib);
            }
        }
        for mut page in ui_doc.pages {
            page.source_file = Some(ui_label.clone());
            program.pages.push(page);
        }
    }

    // Merge additional `*.ez` / `*.win.ez` modules discovered under `sourceDir`
    for extra in &input.extra_sources {
        let extra_prog = parse_for_target(&extra.text, target).map_err(|diagnostics| {
            DiagnosticReport {
                file_label: extra.label.clone(),
                source: extra.text.clone(),
                ui_file_label: None,
                ui_source: None,
                extra_files: Vec::new(),
                diagnostics,
            }
        })?;
        let extra_dir = extra
            .path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .map(Path::to_path_buf);

        for mut asm in extra_prog.assemblies {
            asm.source_file = Some(extra.label.clone());
            if program.assembly_name.is_none() {
                program.assembly_name = Some(asm.name.clone());
            }
            program.assemblies.push(asm);
        }
        for lib in extra_prog.imports {
            if !program.imports.contains(&lib) {
                program.imports.push(lib);
            }
        }
        for mut eb in extra_prog.external_bindings {
            eb.source_file = Some(extra.label.clone());
            eb.base_dir = extra_dir.clone();
            program.external_bindings.push(eb);
        }
        for mut g in extra_prog.globals {
            g.source_file = Some(extra.label.clone());
            program.globals.push(g);
        }
        for mut av in extra_prog.assembly_vars {
            av.source_file = Some(extra.label.clone());
            program.assembly_vars.push(av);
        }
        for mut c in extra_prog.constants {
            c.source_file = Some(extra.label.clone());
            program.constants.push(c);
        }
        for mut dt in extra_prog.data_types {
            dt.source_file = Some(extra.label.clone());
            program.data_types.push(dt);
        }
        for mut state in extra_prog.states {
            state.source_file = Some(extra.label.clone());
            program.states.push(state);
        }
        for mut sub in extra_prog.subroutines {
            sub.source_file = Some(extra.label.clone());
            program.subroutines.push(sub);
        }
        for mut page in extra_prog.pages {
            page.source_file = Some(extra.label.clone());
            program.pages.push(page);
        }
    }

    // Merge additional `*.ui.ez` pages discovered under `sourceDir`
    for extra_ui in &input.extra_uis {
        let ui_doc = parse_ui_ez_for_target(&extra_ui.text, target).map_err(|diagnostics| {
            DiagnosticReport {
                file_label: extra_ui.label.clone(),
                source: extra_ui.text.clone(),
                ui_file_label: None,
                ui_source: None,
                extra_files: Vec::new(),
                diagnostics,
            }
        })?;
        for lib in ui_doc.uses {
            if !program.imports.contains(&lib) {
                program.imports.push(lib);
            }
        }
        for mut page in ui_doc.pages {
            page.source_file = Some(extra_ui.label.clone());
            program.pages.push(page);
        }
    }

    let bindings = resolve_program_bindings(
        &program,
        Some(&input.source_dir),
        &input.preloaded_bindings,
    )
    .map_err(|diagnostics| DiagnosticReport {
        file_label: main_label,
        source: input.source_text.clone(),
        ui_file_label: input.ui_path.as_ref().map(|p| p.display().to_string()),
        ui_source: input.ui_text.clone(),
        extra_files: collect_extra_file_sources(input),
        diagnostics,
    })?;

    Ok((program, bindings))
}

/// Run the full frontend pipeline (parse + merge multi-file modules & `.ui.ez` + resolve bindings
/// + semantic check) on a [`ResolvedInput`].
pub fn check_input(
    input: &ResolvedInput,
    target: Target,
    spec: &CoreSpec,
) -> Result<(Program, ExternalBindings), DiagnosticReport> {
    let (program, bindings) = parse_input_for_target(input, target)?;
    let diagnostics = check_program_with_bindings(&program, target, spec, &bindings);
    let has_errors = diagnostics.iter().any(|d| d.severity == Severity::Error);
    if has_errors {
        Err(DiagnosticReport {
            file_label: input.source_path.display().to_string(),
            source: input.source_text.clone(),
            ui_file_label: input.ui_path.as_ref().map(|p| p.display().to_string()),
            ui_source: input.ui_text.clone(),
            extra_files: collect_extra_file_sources(input),
            diagnostics,
        })
    } else {
        Ok((program, bindings))
    }
}

/// Compile a [`ResolvedInput`] to Kotlin Compose (Android) or strict ArkTS (HarmonyOS).
pub fn compile_input(
    input: &ResolvedInput,
    target: Target,
    spec: &CoreSpec,
) -> Result<String, DiagnosticReport> {
    let (program, bindings) = check_input(input, target, spec)?;
    let output = match target {
        Target::Android => {
            emit_kotlin_with_bindings(&program, spec, &bindings, &input.source_label)
        }
        Target::Harmony => {
            emit_arkts_with_bindings(&program, spec, &bindings, &input.source_label)
        }
    };
    Ok(output)
}

/// Run the full frontend pipeline on an in-memory source string with optional base directory
/// (for `.引用外部库`) and preloaded external bindings.
pub fn check_source_with_context(
    source: &str,
    target: Target,
    spec: &CoreSpec,
    base_dir: Option<&Path>,
    preloaded_bindings: &ExternalBindings,
) -> Result<(Program, ExternalBindings), Vec<Diagnostic>> {
    let program = parse_for_target(source, target)?;
    let bindings = resolve_program_bindings(&program, base_dir, preloaded_bindings)?;
    let diagnostics = check_program_with_bindings(&program, target, spec, &bindings);
    let has_errors = diagnostics.iter().any(|d| d.severity == Severity::Error);
    if has_errors {
        Err(diagnostics)
    } else {
        Ok((program, bindings))
    }
}

/// Compile an in-memory source string with optional base directory and preloaded external bindings.
pub fn compile_source_with_context(
    source: &str,
    target: Target,
    spec: &CoreSpec,
    base_dir: Option<&Path>,
    preloaded_bindings: &ExternalBindings,
    source_label: &str,
) -> Result<String, Vec<Diagnostic>> {
    let (program, bindings) =
        check_source_with_context(source, target, spec, base_dir, preloaded_bindings)?;
    let output = match target {
        Target::Android => emit_kotlin_with_bindings(&program, spec, &bindings, source_label),
        Target::Harmony => emit_arkts_with_bindings(&program, spec, &bindings, source_label),
    };
    Ok(output)
}

/// Run the full frontend pipeline (preprocess + lex + parse + semantic/platform check).
pub fn check_source(
    source: &str,
    target: Target,
    spec: &CoreSpec,
) -> Result<Program, Vec<Diagnostic>> {
    let empty = ExternalBindings::new();
    check_source_with_context(source, target, spec, None, &empty).map(|(p, _)| p)
}

/// Compile `.e.txt` / `.ez` source code to Kotlin Compose (Android) or strict ArkTS (HarmonyOS).
pub fn compile_source(
    source: &str,
    target: Target,
    spec: &CoreSpec,
    source_label: &str,
) -> Result<String, Vec<Diagnostic>> {
    let empty = ExternalBindings::new();
    compile_source_with_context(source, target, spec, None, &empty, source_label)
}
