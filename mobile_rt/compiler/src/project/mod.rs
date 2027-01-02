//! Easy Mobile Project (`*.eproj`) JSONC loader & metadata inspector.
//!
//! Aligns with the unified `"standard": "easy"` project manifest specification (silently accepting
//! legacy `"standard": "e26"` on read and optionally tracking incremental editions via `"edition"`)
//! while supporting mobile-specific project targets (`MobileApp` | `AndroidApp` | `HarmonyApp`),
//! `packageName`, `entry.source` / `entry.mobileSource`, paired `entry.ui` (`*.ui.ez`), and
//! `externalBindings` manifests.

use std::fmt::Write as _;
use std::fs;
use std::path::{Path, PathBuf};

use crate::ebind::{ExternalBinding, ExternalBindings};
use crate::json::{escape_json_str, parse_jsonc, JsonValue};
use crate::span::{Target, TargetSelection};

/// Canonical project manifest standard identifier (`"standard": "easy"`).
pub const CANONICAL_STANDARD: &str = "easy";

/// Language specification edition (`e26`, `e27`, ...).
///
/// Manifests unify `"standard"` as `"easy"` (with silent backward compatibility for legacy `"e26"`),
/// while `"edition"` optionally tracks incremental language specification editions.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum LanguageEdition {
    #[default]
    Easy26,
    Easy27,
}

impl LanguageEdition {
    pub fn parse(raw: &str) -> Result<Self, String> {
        let trimmed = raw.trim();
        match trimmed.to_ascii_lowercase().as_str() {
            "e26" | "easy26" | "26" => Ok(LanguageEdition::Easy26),
            "e27" | "easy27" | "27" => Ok(LanguageEdition::Easy27),
            _ => Err(format!(
                "不支持的语言版本 edition '{trimmed}'，可选值: e26 | e27"
            )),
        }
    }

    pub fn as_str(self) -> &'static str {
        match self {
            LanguageEdition::Easy26 => "e26",
            LanguageEdition::Easy27 => "e27",
        }
    }
}

/// Normalize a `.eproj` `"standard"` value to canonical `"easy"`, silently accepting legacy `"e26"`.
pub fn normalize_project_standard(raw: &str) -> Result<&'static str, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty()
        || trimmed.eq_ignore_ascii_case("easy")
        || trimmed.eq_ignore_ascii_case("e26")
    {
        Ok(CANONICAL_STANDARD)
    } else {
        Err(format!(
            "不支持的工程标准 '{trimmed}'，期望 'easy'（兼容历史 'e26'）"
        ))
    }
}

/// Supported mobile targets declared in `*.eproj`'s `"target"` field.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ProjectTarget {
    MobileApp,
    AndroidApp,
    HarmonyApp,
}

impl ProjectTarget {
    pub fn parse(raw: &str) -> Result<Self, String> {
        let trimmed = raw.trim();
        match trimmed.to_ascii_lowercase().as_str() {
            "mobileapp" | "mobile" | "universalapp" | "both" => Ok(ProjectTarget::MobileApp),
            "androidapp" | "android" => Ok(ProjectTarget::AndroidApp),
            "harmonyapp" | "harmony" | "harmonyos" | "harmonyosapp" => {
                Ok(ProjectTarget::HarmonyApp)
            }
            _ => Err(format!(
                "不支持的移动端工程 target '{trimmed}'，可选值: MobileApp | AndroidApp | HarmonyApp"
            )),
        }
    }

    pub fn as_str(self) -> &'static str {
        match self {
            ProjectTarget::MobileApp => "MobileApp",
            ProjectTarget::AndroidApp => "AndroidApp",
            ProjectTarget::HarmonyApp => "HarmonyApp",
        }
    }

    pub fn display_target(self) -> &'static str {
        match self {
            ProjectTarget::AndroidApp => "安卓原生程序 (实验性)",
            ProjectTarget::HarmonyApp => "鸿蒙原生程序 (实验性)",
            ProjectTarget::MobileApp => "安卓 / 鸿蒙原生程序 (实验性)",
        }
    }

    pub fn default_selection(self) -> TargetSelection {
        match self {
            ProjectTarget::MobileApp => TargetSelection::Both,
            ProjectTarget::AndroidApp => TargetSelection::Android,
            ProjectTarget::HarmonyApp => TargetSelection::Harmony,
        }
    }

    pub fn default_ast_target(self) -> Target {
        match self {
            ProjectTarget::HarmonyApp => Target::Harmony,
            ProjectTarget::MobileApp | ProjectTarget::AndroidApp => Target::Android,
        }
    }
}

/// Single `externalBindings` entry inside `*.eproj`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ProjectBindingRef {
    pub alias: String,
    pub manifest_raw: String,
    pub manifest_path: PathBuf,
    pub platform: Option<Target>,
}

/// Additional source (`*.ez`, `*.win.ez`) and UI (`*.ui.ez`) files discovered under `sourceDir`,
/// deterministically sorted by relative POSIX path.
#[derive(Debug, Clone, Default)]
pub struct DiscoveredProjectFiles {
    pub extra_sources: Vec<PathBuf>,
    pub extra_uis: Vec<PathBuf>,
}

/// Parsed OpenEasy mobile project manifest (`*.eproj`).
#[derive(Debug, Clone)]
pub struct EasyMobileProject {
    pub standard: String,
    pub edition: LanguageEdition,
    pub name: String,
    pub version: String,
    pub target: ProjectTarget,
    pub package_name: String,
    pub source_dir: String,
    pub entry_source_raw: String,
    pub entry_source_path: PathBuf,
    pub entry_ui_raw: Option<String>,
    pub entry_ui_path: Option<PathBuf>,
    pub external_bindings: Vec<ProjectBindingRef>,
    pub project_dir: PathBuf,
    pub eproj_path: PathBuf,
}

/// Backward-compatible type alias for [`EasyMobileProject`].
pub type E26MobileProject = EasyMobileProject;

/// Returns true when `path` has the `.eproj` extension (case-insensitive).
pub fn is_eproj_path(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("eproj"))
}

/// Auto-discover a paired `<stem>.ui.ez` file adjacent to `<stem>.win.ez`, `<stem>.ez`,
/// or `<stem>.e.txt` (matching `docs/Easy语言语法结构标准.md` Section 2.2 pairing rules).
pub fn discover_paired_ui_ez(source_path: &Path) -> Option<PathBuf> {
    let file_name = source_path.file_name()?.to_str()?;
    if file_name.ends_with(".ui.ez") {
        return None;
    }
    let stem = file_name
        .strip_suffix(".win.ez")
        .or_else(|| file_name.strip_suffix(".ez"))
        .or_else(|| file_name.strip_suffix(".e.txt"))?;
    if stem.is_empty() {
        return None;
    }
    let parent = source_path.parent().unwrap_or_else(|| Path::new("."));
    let candidate = parent.join(format!("{stem}.ui.ez"));
    if candidate.is_file() {
        Some(candidate)
    } else {
        None
    }
}

impl EasyMobileProject {
    /// Load and parse a `*.eproj` JSONC file from disk.
    pub fn load_from_file(path: &Path) -> Result<Self, String> {
        let raw = fs::read_to_string(path)
            .map_err(|e| format!("无法读取工程文件 '{}': {e}", path.display()))?;
        Self::parse_jsonc(&raw, path)
            .map_err(|e| format!("解析工程文件 '{}' 失败: {e}", path.display()))
    }

    /// Parse JSONC content of a `*.eproj` file anchored at `eproj_path`.
    pub fn parse_jsonc(jsonc_text: &str, eproj_path: &Path) -> Result<Self, String> {
        let root = parse_jsonc(jsonc_text)?;
        let obj = root
            .as_object()
            .ok_or_else(|| ".eproj 根节点必须是 JSON 对象".to_string())?;

        let standard = match obj.get("standard") {
            Some(JsonValue::String(s)) => normalize_project_standard(s)?.to_string(),
            Some(JsonValue::Null) | None => CANONICAL_STANDARD.to_string(),
            Some(_) => {
                return Err("工程标准 'standard' 必须是字符串（期望 'easy'）".to_string());
            }
        };

        let edition = match obj.get("edition") {
            Some(JsonValue::String(s)) if !s.trim().is_empty() => LanguageEdition::parse(s)?,
            Some(JsonValue::String(_)) | Some(JsonValue::Null) | None => LanguageEdition::default(),
            Some(_) => {
                return Err("语言版本 'edition' 必须是字符串（可选值: e26 | e27）".to_string());
            }
        };

        let project_dir = eproj_path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .map(Path::to_path_buf)
            .unwrap_or_else(|| PathBuf::from("."));

        let fallback_name = eproj_path
            .file_stem()
            .and_then(|s| s.to_str())
            .filter(|s| !s.is_empty())
            .unwrap_or("OpenEasyMobileApp")
            .to_string();

        let name = obj
            .get("name")
            .and_then(JsonValue::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(str::to_string)
            .unwrap_or(fallback_name);

        let version = parse_version_field(obj.get("version"));

        let target = match obj.get("target").and_then(JsonValue::as_str) {
            Some(raw) => ProjectTarget::parse(raw)?,
            None => ProjectTarget::MobileApp,
        };

        let package_name = obj
            .get("packageName")
            .and_then(JsonValue::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(str::to_string)
            .unwrap_or_else(|| "com.openeasy.mobile.generated".to_string());

        let source_dir = obj
            .get("sourceDir")
            .and_then(JsonValue::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(str::to_string)
            .unwrap_or_else(|| "src".to_string());

        let (entry_source_raw, entry_source_path) =
            resolve_entry_source(obj.get("entry"), &project_dir, &source_dir)?;

        let (entry_ui_raw, entry_ui_path) =
            resolve_entry_ui(obj.get("entry"), &project_dir, &source_dir, &entry_source_path);

        let mut external_bindings = Vec::new();
        if let Some(arr) = obj.get("externalBindings").and_then(JsonValue::as_array) {
            for (idx, item) in arr.iter().enumerate() {
                let b_obj = item
                    .as_object()
                    .ok_or_else(|| format!("externalBindings[{idx}] 必须是 JSON 对象"))?;
                let alias = b_obj
                    .get("alias")
                    .and_then(JsonValue::as_str)
                    .map(str::trim)
                    .filter(|s| !s.is_empty())
                    .ok_or_else(|| format!("externalBindings[{idx}] 缺少 'alias' 字段"))?
                    .to_string();
                let manifest_raw = b_obj
                    .get("manifest")
                    .and_then(JsonValue::as_str)
                    .map(str::trim)
                    .filter(|s| !s.is_empty())
                    .ok_or_else(|| format!("externalBindings[{idx}] 缺少 'manifest' 字段"))?
                    .to_string();
                let platform = match b_obj.get("platform").and_then(JsonValue::as_str) {
                    Some(p) if !p.trim().is_empty() => Some(
                        Target::parse_loose(p).ok_or_else(|| {
                            format!(
                                "externalBindings[{idx}].platform '{p}' 无效，期望 android 或 harmony"
                            )
                        })?,
                    ),
                    _ => None,
                };
                let manifest_path = resolve_rel_path(&project_dir, &manifest_raw);
                external_bindings.push(ProjectBindingRef {
                    alias,
                    manifest_raw,
                    manifest_path,
                    platform,
                });
            }
        }

        Ok(Self {
            standard,
            edition,
            name,
            version,
            target,
            package_name,
            source_dir,
            entry_source_raw,
            entry_source_path,
            entry_ui_raw,
            entry_ui_path,
            external_bindings,
            project_dir,
            eproj_path: eproj_path.to_path_buf(),
        })
    }

    /// Load all external `.ebind.json` manifests declared in `externalBindings`.
    pub fn load_external_bindings(&self) -> Result<ExternalBindings, String> {
        let mut table = ExternalBindings::new();
        for binding_ref in &self.external_bindings {
            let loaded =
                ExternalBinding::load_from_file(&binding_ref.alias, &binding_ref.manifest_path)?;
            if let Some(expected_platform) = binding_ref.platform {
                if loaded.platform != expected_platform {
                    return Err(format!(
                        "工程外部绑定 '{}' 声明的平台 '{}' 与清单 '{}' 中的平台 '{}' 不一致",
                        binding_ref.alias,
                        expected_platform.as_str(),
                        binding_ref.manifest_path.display(),
                        loaded.platform.as_str()
                    ));
                }
            }
            table.insert(loaded);
        }
        Ok(table)
    }

    /// Scan `sourceDir` recursively (sorted deterministically by relative path) for any additional
    /// `*.ez`, `*.win.ez`, and `*.ui.ez` files beyond `entry.source` and `entry.ui`, skipping hidden
    /// directories such as `.easy`, `.git`, and `.openeasy_backup`.
    pub fn discover_additional_files(&self) -> Result<DiscoveredProjectFiles, String> {
        let scan_root = resolve_rel_path(&self.project_dir, &self.source_dir);
        if !scan_root.is_dir() {
            return Ok(DiscoveredProjectFiles::default());
        }

        let mut raw_sources: Vec<(String, PathBuf)> = Vec::new();
        let mut raw_uis: Vec<(String, PathBuf)> = Vec::new();
        collect_source_dir_files(
            &scan_root,
            &scan_root,
            &self.entry_source_path,
            self.entry_ui_path.as_deref(),
            &mut raw_sources,
            &mut raw_uis,
        )?;

        raw_sources.sort_by(|a, b| a.0.cmp(&b.0));
        raw_uis.sort_by(|a, b| a.0.cmp(&b.0));

        Ok(DiscoveredProjectFiles {
            extra_sources: raw_sources.into_iter().map(|(_, p)| p).collect(),
            extra_uis: raw_uis.into_iter().map(|(_, p)| p).collect(),
        })
    }

    /// Serialize a canonical `*.eproj` manifest JSON string, always emitting `"standard": "easy"`.
    pub fn to_eproj_json(&self) -> String {
        let mut out = String::with_capacity(512);
        out.push_str("{\n");
        let _ = writeln!(out, "  \"standard\": \"{CANONICAL_STANDARD}\",");
        if self.edition != LanguageEdition::Easy26 {
            let _ = writeln!(out, "  \"edition\": \"{}\",", self.edition.as_str());
        }
        let _ = writeln!(out, "  \"name\": \"{}\",", escape_json_str(&self.name));
        let _ = writeln!(out, "  \"version\": \"{}\",", escape_json_str(&self.version));
        let _ = writeln!(out, "  \"target\": \"{}\",", self.target.as_str());
        let _ = writeln!(
            out,
            "  \"packageName\": \"{}\",",
            escape_json_str(&self.package_name)
        );
        let _ = writeln!(
            out,
            "  \"sourceDir\": \"{}\",",
            escape_json_str(&self.source_dir)
        );
        out.push_str("  \"entry\": {\n");
        if let Some(ref ui_raw) = self.entry_ui_raw {
            let _ = writeln!(
                out,
                "    \"source\": \"{}\",",
                escape_json_str(&self.entry_source_raw)
            );
            let _ = writeln!(out, "    \"ui\": \"{}\"", escape_json_str(ui_raw));
        } else {
            let _ = writeln!(
                out,
                "    \"source\": \"{}\"",
                escape_json_str(&self.entry_source_raw)
            );
        }
        if self.external_bindings.is_empty() {
            out.push_str("  }\n");
        } else {
            out.push_str("  },\n");
            out.push_str("  \"externalBindings\": [\n");
            for (idx, b) in self.external_bindings.iter().enumerate() {
                out.push_str("    {\n");
                let _ = writeln!(out, "      \"alias\": \"{}\",", escape_json_str(&b.alias));
                match b.platform {
                    Some(p) => {
                        let _ = writeln!(
                            out,
                            "      \"manifest\": \"{}\",",
                            escape_json_str(&b.manifest_raw)
                        );
                        let _ = writeln!(out, "      \"platform\": \"{}\"", p.as_str());
                    }
                    None => {
                        let _ = writeln!(
                            out,
                            "      \"manifest\": \"{}\"",
                            escape_json_str(&b.manifest_raw)
                        );
                    }
                }
                if idx + 1 < self.external_bindings.len() {
                    out.push_str("    },\n");
                } else {
                    out.push_str("    }\n");
                }
            }
            out.push_str("  ]\n");
        }
        out.push_str("}\n");
        out
    }

    /// Render clean RFC 8259 JSON metadata for `openeasy-mobilec inspect <App.eproj>`.
    pub fn to_inspect_json(&self) -> String {
        let resolved_entry = self
            .entry_source_path
            .to_string_lossy()
            .replace('\\', "/");
        let mut out = String::with_capacity(512);
        out.push_str("{\n");
        let _ = writeln!(out, "  \"standard\": \"{}\",", escape_json_str(&self.standard));
        let _ = writeln!(out, "  \"edition\": \"{}\",", self.edition.as_str());
        let _ = writeln!(out, "  \"name\": \"{}\",", escape_json_str(&self.name));
        let _ = writeln!(out, "  \"version\": \"{}\",", escape_json_str(&self.version));
        let _ = writeln!(out, "  \"target\": \"{}\",", self.target.as_str());
        let _ = writeln!(
            out,
            "  \"displayTarget\": \"{}\",",
            escape_json_str(self.target.display_target())
        );
        out.push_str("  \"experimental\": true,\n");
        let _ = writeln!(
            out,
            "  \"packageName\": \"{}\",",
            escape_json_str(&self.package_name)
        );
        let _ = writeln!(
            out,
            "  \"sourceDir\": \"{}\",",
            escape_json_str(&self.source_dir)
        );
        let _ = writeln!(
            out,
            "  \"entrySource\": \"{}\",",
            escape_json_str(&self.entry_source_raw)
        );
        let _ = writeln!(
            out,
            "  \"resolvedEntrySource\": \"{}\",",
            escape_json_str(&resolved_entry)
        );
        match (&self.entry_ui_raw, &self.entry_ui_path) {
            (Some(ui_raw), Some(ui_path)) => {
                let resolved_ui = ui_path.to_string_lossy().replace('\\', "/");
                let _ = writeln!(out, "  \"entryUi\": \"{}\",", escape_json_str(ui_raw));
                let _ = writeln!(
                    out,
                    "  \"resolvedEntryUi\": \"{}\",",
                    escape_json_str(&resolved_ui)
                );
            }
            _ => {
                out.push_str("  \"entryUi\": null,\n");
                out.push_str("  \"resolvedEntryUi\": null,\n");
            }
        }
        let _ = writeln!(
            out,
            "  \"externalBindingsCount\": {},",
            self.external_bindings.len()
        );
        if self.external_bindings.is_empty() {
            out.push_str("  \"externalBindings\": []\n");
        } else {
            out.push_str("  \"externalBindings\": [\n");
            for (idx, b) in self.external_bindings.iter().enumerate() {
                out.push_str("    {\n");
                let _ = writeln!(out, "      \"alias\": \"{}\",", escape_json_str(&b.alias));
                let _ = writeln!(
                    out,
                    "      \"manifest\": \"{}\",",
                    escape_json_str(&b.manifest_raw)
                );
                match b.platform {
                    Some(p) => {
                        let _ = writeln!(out, "      \"platform\": \"{}\"", p.as_str());
                    }
                    None => {
                        out.push_str("      \"platform\": null\n");
                    }
                }
                if idx + 1 < self.external_bindings.len() {
                    out.push_str("    },\n");
                } else {
                    out.push_str("    }\n");
                }
            }
            out.push_str("  ]\n");
        }
        out.push_str("}\n");
        out
    }
}

fn parse_version_field(val: Option<&JsonValue>) -> String {
    match val {
        Some(JsonValue::String(s)) if !s.trim().is_empty() => s.trim().to_string(),
        Some(JsonValue::Object(map)) => {
            let major = map.get("major").and_then(JsonValue::as_i64).unwrap_or(1);
            let minor = map.get("minor").and_then(JsonValue::as_i64).unwrap_or(0);
            let build = map.get("build").and_then(JsonValue::as_i64).unwrap_or(0);
            let rev = map.get("revision").and_then(JsonValue::as_i64).unwrap_or(0);
            format!("{major}.{minor}.{build}.{rev}")
        }
        _ => "1.0.0.0".to_string(),
    }
}

fn resolve_entry_source(
    entry_val: Option<&JsonValue>,
    project_dir: &Path,
    source_dir: &str,
) -> Result<(String, PathBuf), String> {
    if let Some(entry_obj) = entry_val.and_then(JsonValue::as_object) {
        let explicit = entry_obj
            .get("source")
            .and_then(JsonValue::as_str)
            .or_else(|| entry_obj.get("mobileSource").and_then(JsonValue::as_str))
            .map(str::trim)
            .filter(|s| !s.is_empty());

        if let Some(raw) = explicit {
            let direct = resolve_rel_path(project_dir, raw);
            if direct.is_file() {
                return Ok((raw.replace('\\', "/"), direct));
            }
            let under_src = project_dir.join(source_dir).join(raw);
            if under_src.is_file() {
                return Ok((raw.replace('\\', "/"), under_src));
            }
            return Ok((raw.replace('\\', "/"), direct));
        }

        // Support standard `entry.window` pairing: `<sourceDir>/<window>.win.ez` or `<window>.ez`
        if let Some(win) = entry_obj
            .get("window")
            .and_then(JsonValue::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty())
        {
            for suffix in [".win.ez", ".ez"] {
                let candidate = project_dir.join(source_dir).join(format!("{win}{suffix}"));
                if candidate.is_file() {
                    let rel = format!("{}/{win}{suffix}", source_dir.trim_end_matches('/'));
                    return Ok((rel, candidate));
                }
            }
        }
    }

    // Default conventional entry lookup under `sourceDir`
    for candidate_name in [
        "主程序.ez",
        "主页面.win.ez",
        "主程序.win.ez",
        "主程序.e.txt",
        "main.ez",
        "main.e.txt",
    ] {
        let candidate = project_dir.join(source_dir).join(candidate_name);
        if candidate.is_file() {
            let rel = format!("{}/{candidate_name}", source_dir.trim_end_matches('/'));
            return Ok((rel, candidate));
        }
    }

    Err(format!(
        ".eproj 缺少 'entry.source'（或 'entry.mobileSource'），且在 '{}' 下未找到默认入口 主程序.ez",
        source_dir
    ))
}

fn resolve_entry_ui(
    entry_val: Option<&JsonValue>,
    project_dir: &Path,
    source_dir: &str,
    entry_source_path: &Path,
) -> (Option<String>, Option<PathBuf>) {
    if let Some(entry_obj) = entry_val.and_then(JsonValue::as_object) {
        let explicit = entry_obj
            .get("ui")
            .and_then(JsonValue::as_str)
            .or_else(|| entry_obj.get("uiSource").and_then(JsonValue::as_str))
            .map(str::trim)
            .filter(|s| !s.is_empty());

        if let Some(raw) = explicit {
            let direct = resolve_rel_path(project_dir, raw);
            if direct.is_file() {
                return (Some(raw.replace('\\', "/")), Some(direct));
            }
            let under_src = project_dir.join(source_dir).join(raw);
            if under_src.is_file() {
                return (Some(raw.replace('\\', "/")), Some(under_src));
            }
            return (Some(raw.replace('\\', "/")), Some(direct));
        }
    }

    // Auto-discover `<stem>.ui.ez` adjacent to `<stem>.win.ez` / `<stem>.ez`
    if let Some(paired) = discover_paired_ui_ez(entry_source_path) {
        let rel = paired
            .strip_prefix(project_dir)
            .unwrap_or(&paired)
            .to_string_lossy()
            .replace('\\', "/");
        return (Some(rel), Some(paired));
    }

    (None, None)
}

fn resolve_rel_path(base_dir: &Path, raw: &str) -> PathBuf {
    let p = Path::new(raw);
    if p.is_absolute() {
        p.to_path_buf()
    } else {
        base_dir.join(p)
    }
}

fn collect_source_dir_files(
    scan_root: &Path,
    dir: &Path,
    entry_source: &Path,
    entry_ui: Option<&Path>,
    out_sources: &mut Vec<(String, PathBuf)>,
    out_uis: &mut Vec<(String, PathBuf)>,
) -> Result<(), String> {
    let entries = fs::read_dir(dir)
        .map_err(|e| format!("无法扫描工程源码目录 '{}': {e}", dir.display()))?;

    for entry_res in entries {
        let entry = entry_res
            .map_err(|e| format!("读取源码目录项失败 '{}': {e}", dir.display()))?;
        let path = entry.path();
        let Some(name) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };

        // Skip hidden directories/files (`.easy`, `.git`, `.openeasy_backup`, etc.)
        if name.starts_with('.') {
            continue;
        }

        if path.is_dir() {
            collect_source_dir_files(
                scan_root,
                &path,
                entry_source,
                entry_ui,
                out_sources,
                out_uis,
            )?;
            continue;
        }

        if !path.is_file() {
            continue;
        }

        if same_file_path(&path, entry_source)
            || entry_ui.is_some_and(|ui| same_file_path(&path, ui))
        {
            continue;
        }

        let lower = name.to_ascii_lowercase();
        let rel_key = path
            .strip_prefix(scan_root)
            .unwrap_or(&path)
            .to_string_lossy()
            .replace('\\', "/");

        if lower.ends_with(".ui.ez") {
            out_uis.push((rel_key, path));
        } else if lower.ends_with(".win.ez") || lower.ends_with(".ez") {
            out_sources.push((rel_key, path));
        }
    }

    Ok(())
}

fn same_file_path(a: &Path, b: &Path) -> bool {
    if a == b {
        return true;
    }
    if let (Ok(ca), Ok(cb)) = (fs::canonicalize(a), fs::canonicalize(b)) {
        return ca == cb;
    }
    let norm = |p: &Path| {
        let s = p.to_string_lossy().replace('\\', "/");
        if cfg!(windows) {
            s.to_ascii_lowercase()
        } else {
            s
        }
    };
    norm(a) == norm(b)
}

#[cfg(test)]
mod tests;
