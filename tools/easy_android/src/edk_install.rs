use crate::bridge_gen::{generate_cpp, generate_java};
use crate::maven;
use crate::util::{
    copy_tree, is_valid_zip, is_windows_reserved_name, java_tool, read_text_utf8_sig,
    relative_posix, resolve_path, run_cmd, sha256_file, walk_files_sorted, ScratchDir, ToolError,
    ToolResult,
};
use regex::Regex;
use serde_json::{json, Map, Value};
use std::collections::{BTreeMap, HashSet};
use std::env;
use std::ffi::OsString;
use std::fs::{self, File, OpenOptions};
use std::io;
use std::path::{Path, PathBuf};
use zip::ZipArchive;

#[derive(Debug, Clone)]
pub struct InstallOptions {
    pub jar: PathBuf,
    pub toolchain: PathBuf,
    pub deps: Vec<PathBuf>,
    pub maven: Vec<String>,
    pub repositories: Vec<String>,
    pub offline: bool,
    pub cache: Option<PathBuf>,
    pub maven_lock: Option<PathBuf>,
    pub gradle_script: Option<PathBuf>,
    pub gradle_sources: Option<PathBuf>,
    pub licenses: Option<PathBuf>,
}

pub fn resolve_java_edk_dir() -> (PathBuf, bool) {
    if let Ok(exe) = env::current_exe() {
        let exe = resolve_path(&exe);
        if let Some(parent) = exe.parent() {
            if parent.file_name().and_then(|n| n.to_str()) == Some("java-edk") {
                return (parent.to_path_buf(), true);
            }
            for ancestor in exe.ancestors() {
                let candidate = ancestor.join("edk").join("java");
                if candidate.join("install.py").is_file() || candidate.join("README.md").is_file() {
                    return (candidate, false);
                }
            }
        }
    }
    (PathBuf::from("."), false)
}

pub fn default_toolchain_root() -> PathBuf {
    let (here, installed) = resolve_java_edk_dir();
    if installed {
        here.parent()
            .and_then(Path::parent)
            .map(Path::to_path_buf)
            .unwrap_or_else(|| PathBuf::from("."))
    } else {
        here.parent()
            .and_then(Path::parent)
            .map(|r| r.join("bin"))
            .unwrap_or_else(|| PathBuf::from("bin"))
    }
}

pub fn verify_lock(pinned: &BTreeMap<String, String>, lock: Option<&Path>) -> ToolResult<()> {
    let Some(lock_path) = lock else {
        return Ok(());
    };
    let text = read_text_utf8_sig(lock_path)?;
    let expected: BTreeMap<String, String> = serde_json::from_str(&text)
        .map_err(|e| ToolError::msg(format!("{}: {e}", lock_path.display())))?;
    if &expected != pinned {
        return Err(ToolError::msg(format!(
            "Maven artifacts differ from {}. Check the selected versions and SHA-256 hashes.",
            lock_path.display()
        )));
    }
    Ok(())
}

fn unpack_aar(path: &Path, bundle: &Path, primary: bool, filename: &str) -> ToolResult<()> {
    let directory = bundle.join("aar").join(if primary { "main" } else { filename });
    fs::create_dir_all(&directory)?;
    let mut expanded: u64 = 0;
    let bad_chars = Regex::new(r#"[\\:*?"<>|\x00-\x1f]"#).unwrap();
    let wanted_lib_or_so = Regex::new(r"^(?:libs/[^/]+\.jar|jni/[^/]+/[^/]+\.so)$").unwrap();

    let mut archive = ZipArchive::new(File::open(path)?)?;
    for i in 0..archive.len() {
        let mut entry = archive.by_index(i)?;
        let name = entry.name()?.into_owned();
        let trimmed = name.strip_suffix('/').unwrap_or(&name);
        let parts: Vec<&str> = trimmed.split('/').collect();
        let is_symlink = entry
            .unix_mode()
            .is_some_and(|m| (m & 0o170000) == 0o120000);
        let invalid_part = parts.iter().any(|p| {
            p.is_empty() || p.ends_with(' ') || p.ends_with('.') || is_windows_reserved_name(p)
        });
        if bad_chars.is_match(&name) || invalid_part || is_symlink {
            return Err(ToolError::msg(format!(
                "Invalid path in {}: {name:?}",
                path.file_name().and_then(|n| n.to_str()).unwrap_or("")
            )));
        }
        let wanted = matches!(name.as_str(), "AndroidManifest.xml" | "classes.jar" | "R.txt")
            || name.starts_with("assets/")
            || name.starts_with("res/")
            || wanted_lib_or_so.is_match(&name);
        if entry.is_dir() || !wanted {
            continue;
        }
        expanded = expanded.saturating_add(entry.size());
        if expanded > 1024 * 1024 * 1024 {
            return Err(ToolError::msg(format!(
                "{}: uncompressed AAR contents exceed 1 GiB",
                path.file_name().and_then(|n| n.to_str()).unwrap_or("")
            )));
        }
        let out = if primary && name == "classes.jar" {
            bundle.join("library.jar")
        } else {
            directory.join(&name)
        };
        if let Some(parent) = out.parent() {
            fs::create_dir_all(parent)?;
        }
        let mut dest = OpenOptions::new().write(true).create_new(true).open(&out)?;
        io::copy(&mut entry, &mut dest)?;
        drop(dest);
        if (name == "classes.jar" || name.starts_with("libs/")) && !is_valid_zip(&out) {
            return Err(ToolError::msg(format!(
                "{}: invalid {name}",
                path.file_name().and_then(|n| n.to_str()).unwrap_or("")
            )));
        }
    }
    if !directory.join("AndroidManifest.xml").is_file() {
        return Err(ToolError::msg(format!(
            "{}: missing AndroidManifest.xml",
            path.file_name().and_then(|n| n.to_str()).unwrap_or("")
        )));
    }
    if primary && !bundle.join("library.jar").is_file() {
        return Err(ToolError::msg(format!(
            "{}: expected EDK commands in classes.jar",
            path.file_name().and_then(|n| n.to_str()).unwrap_or("")
        )));
    }
    Ok(())
}

fn stage_archive(path: &Path, bundle: &Path, primary: bool, filename: Option<&str>) -> ToolResult<()> {
    let fname = filename
        .map(str::to_string)
        .or_else(|| path.file_name().and_then(|n| n.to_str()).map(str::to_string))
        .ok_or_else(|| ToolError::msg(format!("Invalid archive path: {}", path.display())))?;
    let suffix = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| format!(".{}", s.to_ascii_lowercase()))
        .unwrap_or_default();
    if suffix == ".aar" {
        unpack_aar(path, bundle, primary, &fname)
    } else if suffix == ".jar" && is_valid_zip(path) {
        let dest = if primary {
            bundle.join("library.jar")
        } else {
            bundle.join("deps").join(&fname)
        };
        if let Some(parent) = dest.parent() {
            fs::create_dir_all(parent)?;
        }
        if dest.exists() {
            return Err(ToolError::msg(format!("Duplicate dependency: {fname}")));
        }
        fs::copy(path, &dest)?;
        Ok(())
    } else {
        Err(ToolError::msg(format!("Expected a JAR or AAR: {}", path.display())))
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum PackageLayout {
    Canonical,
    Legacy,
}

fn detect_package_layout(root: &Path) -> Option<PackageLayout> {
    let libs_dir = root.join("libs");
    if ["win32", "win64"]
        .iter()
        .all(|arch| libs_dir.join("ert").join("native").join(arch).join("ert.fne").is_file())
    {
        return Some(PackageLayout::Canonical);
    }
    let legacy_lib_dir = root.join("lib");
    if ["win32", "win64"]
        .iter()
        .all(|arch| legacy_lib_dir.join(arch).join("ert.fne").is_file())
    {
        return Some(PackageLayout::Legacy);
    }
    None
}

fn check_duplicate_guid(
    root: &Path,
    layout: PackageLayout,
    target: &Path,
    guid: &str,
) -> ToolResult<()> {
    match layout {
        PackageLayout::Canonical => {
            let libs_dir = root.join("libs");
            if libs_dir.is_dir() {
                for entry in fs::read_dir(&libs_dir)?.flatten() {
                    let pkg_dir = entry.path();
                    if !pkg_dir.is_dir() {
                        continue;
                    }
                    let other_dir = pkg_dir.join("android");
                    if other_dir == target || !other_dir.is_dir() {
                        continue;
                    }
                    let other_manifest = other_dir.join("manifest.json");
                    if other_manifest.is_file() {
                        if let Ok(other_json) =
                            serde_json::from_str::<Value>(&fs::read_to_string(&other_manifest)?)
                        {
                            if other_json.get("guid").and_then(Value::as_str) == Some(guid) {
                                return Err(ToolError::msg(format!(
                                    "GUID already registered by {}",
                                    pkg_dir.file_name().and_then(|n| n.to_str()).unwrap_or("")
                                )));
                            }
                        }
                    }
                }
            }
        }
        PackageLayout::Legacy => {
            let android_lib_dir = root.join("lib").join("android");
            if android_lib_dir.is_dir() {
                for entry in fs::read_dir(&android_lib_dir)?.flatten() {
                    let other_dir = entry.path();
                    if other_dir == target || !other_dir.is_dir() {
                        continue;
                    }
                    let other_manifest = other_dir.join("manifest.json");
                    if other_manifest.is_file() {
                        if let Ok(other_json) =
                            serde_json::from_str::<Value>(&fs::read_to_string(&other_manifest)?)
                        {
                            if other_json.get("guid").and_then(Value::as_str) == Some(guid) {
                                return Err(ToolError::msg(format!(
                                    "GUID already registered by {}",
                                    other_dir.file_name().and_then(|n| n.to_str()).unwrap_or("")
                                )));
                            }
                        }
                    }
                }
            }
        }
    }
    Ok(())
}

pub fn install(opts: &InstallOptions) -> ToolResult<()> {
    let (here, installed) = resolve_java_edk_dir();
    let root = resolve_path(&opts.toolchain);
    let layout = detect_package_layout(&root).ok_or_else(|| {
        ToolError::msg(format!(
            "Expected an OpenEasy distribution in {}",
            opts.toolchain.display()
        ))
    })?;
    let libs_dir = root.join("libs");
    let legacy_lib_dir = root.join("lib");
    let stage_parent = match layout {
        PackageLayout::Canonical => &libs_dir,
        PackageLayout::Legacy => &legacy_lib_dir,
    };

    let java_edk_in_tc = root.join("tools").join("java-edk");
    let scanner = if installed {
        here.join("openeasy-scan.jar")
    } else if java_edk_in_tc.join("openeasy-scan.jar").is_file() {
        java_edk_in_tc.join("openeasy-scan.jar")
    } else {
        here.join("out").join("openeasy-scan.jar")
    };
    let templates = if installed {
        here.join("proxy")
    } else if java_edk_in_tc.join("proxy").is_dir() {
        java_edk_in_tc.join("proxy")
    } else {
        here.join("proxy").join("out")
    };
    let maven_dir = if installed {
        here.join("maven")
    } else if java_edk_in_tc.join("maven").is_dir() {
        java_edk_in_tc.join("maven")
    } else {
        here.join("maven")
    };

    let resolved = maven::resolve(
        &maven_dir,
        &opts.maven,
        &opts.repositories,
        opts.offline,
        opts.cache.as_deref(),
    )?;
    let mut pinned = BTreeMap::new();
    for (coord, path) in &resolved {
        pinned.insert(coord.clone(), sha256_file(path)?);
    }
    verify_lock(&pinned, opts.maven_lock.as_deref())?;

    let stage = ScratchDir::new(".java-install-", Some(stage_parent))?;
    let bundle = stage.path().join("bundle");
    fs::create_dir_all(&bundle)?;
    stage_archive(&opts.jar, &bundle, true, None)?;
    let metadata = bundle.join("manifest.json");

    let java = java_tool("java");
    run_cmd(
        &java,
        [
            OsString::from("-jar"),
            scanner.as_os_str().to_os_string(),
            bundle.join("library.jar").into_os_string(),
            metadata.as_os_str().to_os_string(),
        ],
        None,
    )?;

    let mut manifest: Value = serde_json::from_str(&fs::read_to_string(&metadata)?)?;
    let name = manifest
        .get("id")
        .and_then(Value::as_str)
        .ok_or_else(|| ToolError::msg("Missing library id in scanned manifest"))?
        .to_string();
    if matches!(name.to_ascii_lowercase().as_str(), "ert" | "krnln" | "win32" | "algui")
        || is_windows_reserved_name(&name)
    {
        return Err(ToolError::msg(format!("Reserved library ID: {name}")));
    }
    let guid = manifest
        .get("guid")
        .and_then(Value::as_str)
        .unwrap_or("")
        .to_string();

    let target = match layout {
        PackageLayout::Canonical => libs_dir.join(&name).join("android"),
        PackageLayout::Legacy => legacy_lib_dir.join("android").join(&name),
    };
    check_duplicate_guid(&root, layout, &target, &guid)?;

    if target.exists() {
        let old: Value = serde_json::from_str(&fs::read_to_string(target.join("manifest.json"))?)?;
        if old.get("guid").and_then(Value::as_str) != Some(guid.as_str())
            || old.get("id").and_then(Value::as_str) != Some(name.as_str())
        {
            return Err(ToolError::msg(format!("Library ID already registered: {name}")));
        }
        let new_ver = (
            manifest.get("major").and_then(Value::as_i64).unwrap_or(0),
            manifest.get("minor").and_then(Value::as_i64).unwrap_or(0),
        );
        let old_ver = (
            old.get("major").and_then(Value::as_i64).unwrap_or(0),
            old.get("minor").and_then(Value::as_i64).unwrap_or(0),
        );
        if new_ver < old_ver {
            return Err(ToolError::msg(format!("Cannot downgrade {name} implicitly")));
        }
        let new_types = manifest
            .get("types")
            .and_then(Value::as_array)
            .map(Vec::as_slice)
            .unwrap_or(&[]);
        if let Some(old_types) = old.get("types").and_then(Value::as_array) {
            for obj in old_types {
                let slot = obj.get("slot").and_then(Value::as_u64).unwrap_or(u64::MAX) as usize;
                if slot >= new_types.len()
                    || new_types[slot].get("name") != obj.get("name")
                {
                    return Err(ToolError::msg(format!(
                        "Incompatible object type at slot {slot}"
                    )));
                }
            }
        }
        let new_cmds = manifest
            .get("commands")
            .and_then(Value::as_array)
            .map(Vec::as_slice)
            .unwrap_or(&[]);
        if let Some(old_cmds) = old.get("commands").and_then(Value::as_array) {
            let keys = ["name", "descriptor", "kind", "type", "eventDescriptor", "eventIndex", "fallible"];
            for cmd in old_cmds {
                let slot = cmd.get("slot").and_then(Value::as_u64).unwrap_or(u64::MAX) as usize;
                if slot >= new_cmds.len()
                    || keys.iter().any(|k| cmd.get(*k) != new_cmds[slot].get(*k))
                {
                    return Err(ToolError::msg(format!(
                        "Incompatible command at slot {slot}. Preserve the published ABI or use a new ID."
                    )));
                }
            }
        }
    }

    let mut seen = HashSet::new();
    seen.insert(sha256_file(&opts.jar)?);
    let mut order: Vec<String> = if opts
        .jar
        .extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("aar"))
    {
        vec!["main".to_string()]
    } else {
        Vec::new()
    };

    for dep in &opts.deps {
        let key = sha256_file(dep)?;
        if seen.insert(key) {
            stage_archive(dep, &bundle, false, None)?;
            if dep
                .extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("aar"))
            {
                if let Some(fname) = dep.file_name().and_then(|n| n.to_str()) {
                    order.push(fname.to_string());
                }
            }
        }
    }

    for (coord, path) in &resolved {
        let key = pinned.get(coord).cloned().unwrap_or_default();
        if !seen.insert(key.clone()) {
            continue;
        }
        let base_name = path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("artifact");
        let filename = format!("{}-{base_name}", &key[..16]);
        stage_archive(path, &bundle, false, Some(&filename))?;
        if path
            .extension()
            .and_then(|e| e.to_str())
            .is_some_and(|e| e.eq_ignore_ascii_case("aar"))
        {
            order.push(filename);
        }
        println!("Maven {coord}");
    }

    if let Some(obj) = manifest.as_object_mut() {
        if !opts.maven.is_empty() {
            obj.insert(
                "maven".to_string(),
                json!({ "roots": opts.maven, "artifacts": pinned }),
            );
        }
        if !order.is_empty() {
            obj.insert("aarOrder".to_string(), json!(order));
        }
    }

    if opts.gradle_sources.is_some() && opts.gradle_script.is_none() {
        return Err(ToolError::msg("--gradle-sources requires --gradle-script"));
    }
    if let Some(gradle_script) = &opts.gradle_script {
        let script = read_text_utf8_sig(gradle_script)?;
        if script.trim().is_empty() {
            return Err(ToolError::msg(format!(
                "Empty Gradle script: {}",
                gradle_script.display()
            )));
        }
        fs::write(bundle.join("plugin.gradle"), script)?;
        if let Some(gradle_sources) = &opts.gradle_sources {
            copy_tree(gradle_sources, &bundle.join("gradle-src"), true)?;
        }
    }
    if let Some(notices) = &opts.licenses {
        copy_tree(notices, &bundle.join("licenses"), false)?;
    }

    let java_bridge = generate_java(&manifest)?;
    fs::write(bundle.join(format!("EasyBridge_{name}.java")), java_bridge)?;

    let mut files_map = Map::new();
    let bundle_resolved = resolve_path(&bundle);
    let metadata_resolved = resolve_path(&metadata);
    for p in walk_files_sorted(&bundle_resolved)? {
        if p == metadata_resolved {
            continue;
        }
        let rel = relative_posix(&p, &bundle_resolved)?;
        files_map.insert(rel, Value::String(sha256_file(&p)?));
    }
    if let Some(obj) = manifest.as_object_mut() {
        obj.insert("files".to_string(), Value::Object(files_map));
    }
    let manifest_text = format!("{}\n", serde_json::to_string_pretty(&manifest)?);
    fs::write(&metadata, &manifest_text)?;
    if fs::metadata(&metadata)?.len() > 8 * 1024 * 1024 {
        return Err(ToolError::msg(
            "Java EDK metadata exceeds the FNE reader limit (8 MiB)",
        ));
    }

    let record = format!("{name}:{}", sha256_file(&metadata)?);
    let adapter_cpp = format!(
        "{}\n__attribute__((used,retain,section(\".openeasy.java\"),aligned(1)))\nstatic const char package_identity[] = \"{record}\";\n",
        generate_cpp(&manifest)?
    );
    fs::write(bundle.join("adapter.cpp"), adapter_cpp)?;

    let mut changes: Vec<(PathBuf, PathBuf)> = vec![(bundle.clone(), target.clone())];
    for arch in ["win32", "win64"] {
        let dest = match layout {
            PackageLayout::Canonical => libs_dir
                .join(&name)
                .join("native")
                .join(arch)
                .join(format!("{name}.fne")),
            PackageLayout::Legacy => legacy_lib_dir.join(arch).join(format!("{name}.fne")),
        };
        if dest.exists() && !target.exists() {
            return Err(ToolError::msg(format!(
                "Refusing to overwrite an existing support library: {}",
                dest.display()
            )));
        }
        let template = templates.join(arch).join("java_proxy.fne");
        if dest.exists() && sha256_file(&template)? == sha256_file(&dest)? {
            continue;
        }
        let staged = stage.path().join(arch);
        fs::copy(&template, &staged)?;
        changes.push((staged, dest));
    }

    for (_, dest) in &changes {
        if let Some(parent) = dest.parent() {
            fs::create_dir_all(parent)?;
        }
    }
    let mut moved: Vec<(PathBuf, PathBuf, PathBuf)> = Vec::new();
    let publish = (|| -> io::Result<()> {
        for (src, dest) in &changes {
            let backup_name = format!(
                "{}.old",
                src.file_name().and_then(|n| n.to_str()).unwrap_or("item")
            );
            let backup = stage.path().join(backup_name);
            if dest.exists() {
                fs::rename(dest, &backup)?;
            }
            moved.push((src.clone(), dest.clone(), backup));
            fs::rename(src, dest)?;
        }
        Ok(())
    })();

    if let Err(err) = publish {
        for (src, dest, backup) in moved.into_iter().rev() {
            if dest.exists() {
                let _ = fs::rename(&dest, &src);
            }
            if backup.exists() {
                let _ = fs::rename(&backup, &dest);
            }
        }
        return Err(ToolError::from(err));
    }

    let major = manifest.get("major").and_then(Value::as_i64).unwrap_or(1);
    let minor = manifest.get("minor").and_then(Value::as_i64).unwrap_or(0);
    let cmd_count = manifest
        .get("commands")
        .and_then(Value::as_array)
        .map(Vec::len)
        .unwrap_or(0);
    println!("Installed {name} {major}.{minor} ({cmd_count} commands)");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn detects_canonical_and_legacy_layouts_and_checks_guid_duplicates() {
        let tmp = ScratchDir::new("edk-install-layout-", None).unwrap();
        let root = tmp.path();

        assert_eq!(detect_package_layout(root), None);

        // Legacy layout detection & duplicate GUID check
        for arch in ["win32", "win64"] {
            let p = root.join("lib").join(arch).join("ert.fne");
            fs::create_dir_all(p.parent().unwrap()).unwrap();
            fs::write(&p, b"ert").unwrap();
        }
        assert_eq!(detect_package_layout(root), Some(PackageLayout::Legacy));

        let legacy_existing = root.join("lib").join("android").join("existing");
        fs::create_dir_all(&legacy_existing).unwrap();
        fs::write(
            legacy_existing.join("manifest.json"),
            r#"{"id":"existing","guid":"0102030405060708090a0b0c0d0e0f10"}"#,
        )
        .unwrap();
        let legacy_other = root.join("lib").join("android").join("other");
        let err = check_duplicate_guid(
            root,
            PackageLayout::Legacy,
            &legacy_other,
            "0102030405060708090a0b0c0d0e0f10",
        )
        .unwrap_err();
        assert!(err.to_string().contains("GUID already registered by existing"));
        assert!(check_duplicate_guid(
            root,
            PackageLayout::Legacy,
            &legacy_existing,
            "0102030405060708090a0b0c0d0e0f10",
        )
        .is_ok());

        // Canonical layout takes precedence once libs/ert/native/{win32,win64}/ert.fne exists
        for arch in ["win32", "win64"] {
            let p = root.join("libs").join("ert").join("native").join(arch).join("ert.fne");
            fs::create_dir_all(p.parent().unwrap()).unwrap();
            fs::write(&p, b"ert").unwrap();
        }
        assert_eq!(detect_package_layout(root), Some(PackageLayout::Canonical));

        let canon_existing = root.join("libs").join("sample").join("android");
        fs::create_dir_all(&canon_existing).unwrap();
        fs::write(
            canon_existing.join("manifest.json"),
            r#"{"id":"sample","guid":"aaaabbbbccccddddeeeeffff00001111"}"#,
        )
        .unwrap();
        let canon_other = root.join("libs").join("other").join("android");
        let err = check_duplicate_guid(
            root,
            PackageLayout::Canonical,
            &canon_other,
            "aaaabbbbccccddddeeeeffff00001111",
        )
        .unwrap_err();
        assert!(err.to_string().contains("GUID already registered by sample"));
        assert!(check_duplicate_guid(
            root,
            PackageLayout::Canonical,
            &canon_existing,
            "aaaabbbbccccddddeeeeffff00001111",
        )
        .is_ok());
    }
}
