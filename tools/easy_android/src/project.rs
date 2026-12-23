use crate::aar::parse_placeholder;
use crate::util::{read_text_utf8_sig, resolve_path, sha256_bytes, ToolError, ToolResult};
use crate::xml::{parse_xml_bytes, XmlElement};
use regex::Regex;
use serde_json::Value;
use std::collections::BTreeSet;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone)]
pub struct PackageOptions {
    pub lib: Option<PathBuf>,
    pub project: Option<PathBuf>,
    pub list_devices: bool,
    pub adb_stop: bool,
    pub abi: Option<String>,
    pub toolchain: PathBuf,
    pub source_origin: Option<PathBuf>,
    pub app_id: Option<String>,
    pub label: Option<String>,
    pub default_label: Option<String>,
    pub default_app_id: Option<String>,
    pub icon: Option<PathBuf>,
    pub version_code: Option<i64>,
    pub version_name: Option<String>,
    pub compile_sdk: Option<i64>,
    pub android_config: Option<PathBuf>,
    pub backend: Option<String>,
    pub offline: bool,
    pub gradle_script: Option<PathBuf>,
    pub gradle_file: Vec<PathBuf>,
    pub adb_debug: bool,
    pub source_debug: Option<u16>,
    pub debug_token: Option<String>,
    pub debug_port: Option<u16>,
    pub adb_stop_file: Option<PathBuf>,
    pub manifest_overlay: Vec<PathBuf>,
    pub manifest_placeholder: Vec<(String, String)>,
    pub device: Option<String>,
    pub sdk: PathBuf,
    pub permissions: BTreeSet<String>,
    pub signing: crate::signing::Signing,
    pub debug_key: Option<PathBuf>,
    pub output: Option<PathBuf>,
    // Derived during load_settings:
    pub project_dir: PathBuf,
}

pub fn load_settings(opts: &mut PackageOptions) -> ToolResult<()> {
    let origin = opts
        .source_origin
        .as_ref()
        .or(opts.project.as_ref())
        .or(opts.lib.as_ref())
        .ok_or_else(|| ToolError::msg("Expected --project or --lib"))?
        .clone();
    let settings_path = opts
        .android_config
        .clone()
        .unwrap_or_else(|| origin.with_extension("android.json"));

    let mut cfg = serde_json::Map::new();
    if opts.android_config.is_some() || settings_path.is_file() {
        let raw = read_text_utf8_sig(&settings_path)?;
        let parsed: Value = serde_json::from_str(&raw)
            .map_err(|e| ToolError::msg(format!("{}: {e}", settings_path.display())))?;
        let map = parsed
            .as_object()
            .ok_or_else(|| ToolError::msg(format!("{}: expected an object", settings_path.display())))?;
        let allowed: BTreeSet<&str> = [
            "backend",
            "appId",
            "label",
            "icon",
            "versionCode",
            "versionName",
            "debugPort",
            "compileSdk",
            "manifestOverlays",
            "manifestPlaceholders",
            "gradleFiles",
            "permissions",
            "signing",
        ]
        .into_iter()
        .collect();
        let extra: Vec<&str> = map
            .keys()
            .map(String::as_str)
            .filter(|k| !allowed.contains(k))
            .collect();
        if !extra.is_empty() {
            return Err(ToolError::msg(format!(
                "{}: unknown Android settings {:?}",
                settings_path.display(),
                extra
            )));
        }
        cfg = map.clone();
    }

    let resolved_origin = resolve_path(&origin);
    opts.project_dir = resolved_origin
        .parent()
        .map(Path::to_path_buf)
        .unwrap_or_else(|| PathBuf::from("."));

    let backend = match opts.backend.as_deref() {
        Some(b) => b.to_string(),
        None => match cfg.get("backend") {
            Some(Value::String(s)) => s.clone(),
            Some(_) => return Err(ToolError::msg("Android backend must be auto, light or gradle")),
            None => "auto".to_string(),
        },
    };
    if !matches!(backend.as_str(), "auto" | "light" | "gradle") {
        return Err(ToolError::msg("Android backend must be auto, light or gradle"));
    }
    opts.backend = Some(backend);

    if opts.adb_debug && opts.debug_port.is_none() {
        if let Some(val) = cfg.get("debugPort") {
            if !val.is_null() {
                let p = val
                    .as_i64()
                    .filter(|&v| (1..=65535).contains(&v))
                    .ok_or_else(|| ToolError::msg("debugPort must be an integer in 1..65535"))?;
                opts.debug_port = Some(p as u16);
            }
        }
    }

    let app_id = if let Some(v) = opts.app_id.clone().filter(|s| !s.is_empty()) {
        v
    } else if let Some(val) = cfg.get("appId").filter(|v| !v.is_null()) {
        val.as_str()
            .ok_or_else(|| {
                ToolError::msg("An Android application ID must contain at least two valid segments")
            })?
            .to_string()
    } else if let Some(v) = opts.default_app_id.clone().filter(|s| !s.is_empty()) {
        v
    } else {
        let stem = origin
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("app");
        let digest = sha256_bytes(stem.as_bytes());
        format!("org.alongscode.openeasy.p{}", &digest[..32])
    };
    let app_id_re = Regex::new(r"^[a-zA-Z][a-zA-Z0-9_]*(\.[a-zA-Z][a-zA-Z0-9_]*)+$").unwrap();
    if !app_id_re.is_match(&app_id) {
        return Err(ToolError::msg(
            "An Android application ID must contain at least two valid segments",
        ));
    }
    opts.app_id = Some(app_id);

    let label = if let Some(v) = opts.label.clone().filter(|s| !s.is_empty()) {
        v
    } else if let Some(val) = cfg.get("label").filter(|v| !v.is_null()) {
        val.as_str()
            .ok_or_else(|| ToolError::msg("label and versionName must be nonempty strings"))?
            .to_string()
    } else if let Some(v) = opts.default_label.clone().filter(|s| !s.is_empty()) {
        v
    } else {
        "OpenEasy".to_string()
    };

    let version_name = if let Some(v) = opts.version_name.clone().filter(|s| !s.is_empty()) {
        v
    } else if let Some(val) = cfg.get("versionName").filter(|v| !v.is_null()) {
        val.as_str()
            .ok_or_else(|| ToolError::msg("label and versionName must be nonempty strings"))?
            .to_string()
    } else {
        "1.0".to_string()
    };
    if label.trim().is_empty() || version_name.trim().is_empty() {
        return Err(ToolError::msg("label and versionName must be nonempty strings"));
    }
    opts.label = Some(label);
    opts.version_name = Some(version_name);

    if opts.version_code.is_none() {
        opts.version_code = match cfg.get("versionCode") {
            Some(v) => Some(
                v.as_i64()
                    .ok_or_else(|| ToolError::msg("versionCode must be an integer in 1..2100000000"))?,
            ),
            None => Some(1),
        };
    }
    let vc = opts.version_code.unwrap_or(1);
    if !(1..=2_100_000_000).contains(&vc) {
        return Err(ToolError::msg("versionCode must be an integer in 1..2100000000"));
    }

    if opts.compile_sdk.is_none() {
        if let Some(val) = cfg.get("compileSdk") {
            if !val.is_null() {
                let api = val
                    .as_i64()
                    .ok_or_else(|| ToolError::msg("compileSdk must be an API level >= 28"))?;
                opts.compile_sdk = Some(api);
            }
        }
    }
    if let Some(api) = opts.compile_sdk {
        if api < 28 {
            return Err(ToolError::msg("compileSdk must be an API level >= 28"));
        }
    }

    let settings_parent = settings_path
        .parent()
        .map(Path::to_path_buf)
        .unwrap_or_else(|| PathBuf::from("."));

    if let Some(value) = cfg.get("permissions") {
        for item in value.as_array().ok_or_else(|| ToolError::msg("permissions 必须是字符串数组"))? {
            let permission = item.as_str().ok_or_else(|| ToolError::msg("无效的 Android 权限名"))?;
            opts.permissions.insert(permission.to_owned());
        }
    }
    let permission_re = Regex::new(r"^[a-zA-Z_][a-zA-Z0-9_]*(\.[a-zA-Z_][a-zA-Z0-9_]*)+$").unwrap();
    if let Some(name) = opts.permissions.iter().find(|p| !permission_re.is_match(p)) {
        return Err(ToolError::msg(format!("无效的 Android 权限名：{name}")));
    }
    opts.signing.configure(cfg.get("signing"), &settings_parent, opts.adb_debug)?;

    if opts.icon.is_none() {
        if let Some(val) = cfg.get("icon").filter(|v| !v.is_null()) {
            let s = val
                .as_str()
                .ok_or_else(|| ToolError::msg("icon must be a file path"))?;
            if !s.is_empty() {
                opts.icon = Some(settings_parent.join(s));
            }
        }
    }
    if let Some(icon) = &opts.icon {
        if !icon.is_file() {
            return Err(ToolError::msg(format!(
                "Android launcher icon not found: {}",
                icon.display()
            )));
        }
    }

    if let Some(val) = cfg.get("gradleFiles") {
        let arr = val
            .as_array()
            .ok_or_else(|| ToolError::msg("gradleFiles must be an array of SDK JSON file names"))?;
        let mut prefix = Vec::with_capacity(arr.len());
        for item in arr {
            let s = item.as_str().ok_or_else(|| {
                ToolError::msg("gradleFiles must be an array of SDK JSON file names")
            })?;
            prefix.push(settings_parent.join(s));
        }
        prefix.extend(opts.gradle_file.drain(..));
        opts.gradle_file = prefix;
    }

    if let Some(val) = cfg.get("manifestOverlays") {
        let arr = val
            .as_array()
            .ok_or_else(|| ToolError::msg("manifestOverlays must be an array of file names"))?;
        let mut prefix = Vec::with_capacity(arr.len());
        for item in arr {
            let s = item
                .as_str()
                .ok_or_else(|| ToolError::msg("manifestOverlays must be an array of file names"))?;
            prefix.push(settings_parent.join(s));
        }
        prefix.extend(opts.manifest_overlay.drain(..));
        opts.manifest_overlay = prefix;
    }

    if let Some(val) = cfg.get("manifestPlaceholders") {
        let map = val
            .as_object()
            .ok_or_else(|| ToolError::msg("manifestPlaceholders must map keys to strings"))?;
        let mut prefix = Vec::with_capacity(map.len());
        for (k, v) in map {
            let s = v
                .as_str()
                .ok_or_else(|| ToolError::msg("manifestPlaceholders must map keys to strings"))?;
            if k.contains('=') {
                return Err(ToolError::msg(
                    "manifestPlaceholders must map keys to strings",
                ));
            }
            prefix.push(parse_placeholder(&format!("{k}={s}"))?);
        }
        prefix.extend(opts.manifest_placeholder.drain(..));
        opts.manifest_placeholder = prefix;
    }

    Ok(())
}

pub fn launcher_icon(source: &Path, res: &Path, application: &mut XmlElement) -> ToolResult<()> {
    let ext = source
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| format!(".{}", s.to_ascii_lowercase()))
        .unwrap_or_default();
    if !matches!(ext.as_str(), ".png" | ".webp" | ".jpg" | ".jpeg" | ".xml") {
        return Err(ToolError::msg(
            "Use a PNG, WebP, JPEG or Android vector drawable XML launcher icon",
        ));
    }
    if ext == ".xml" {
        let raw = fs::read(source)?;
        let root = parse_xml_bytes(&raw, &source.display().to_string()).map_err(|_| {
            ToolError::msg("Expected a vector drawable, not SVG or an arbitrary XML file")
        })?;
        if root.tag != "vector" {
            return Err(ToolError::msg(
                "Expected a vector drawable, not SVG or an arbitrary XML file",
            ));
        }
    }
    let folder = res.join(if ext == ".xml" {
        "mipmap-anydpi"
    } else {
        "mipmap-xxxhdpi"
    });
    fs::create_dir_all(&folder)?;
    let out_ext = if ext == ".jpeg" { ".jpg" } else { ext.as_str() };
    fs::copy(source, folder.join(format!("oe_launcher{out_ext}")))?;
    application.set_attr("android:icon", "@mipmap/oe_launcher");
    application.set_attr("android:roundIcon", "@mipmap/oe_launcher");
    Ok(())
}
