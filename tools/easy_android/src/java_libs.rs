use crate::util::{resolve_path, sha256_bytes, sha256_file, ToolError, ToolResult};
use regex::Regex;
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Default)]
pub struct JavaLibraries {
    pub sources: Vec<PathBuf>,
    pub permissions: BTreeSet<String>,
    pub notices: Vec<(PathBuf, String)>,
    pub gradle_scripts: Vec<PathBuf>,
    pub gradle_sources: Vec<(PathBuf, PathBuf)>,
    pub jars: Vec<PathBuf>,
    /// Preserves priority order: `main` AARs come before dependency AARs.
    pub aars: Vec<(PathBuf, BTreeMap<String, String>)>,
}

fn read_u16_le(buf: &[u8], off: usize) -> ToolResult<u16> {
    let slice = buf
        .get(off..off + 2)
        .ok_or_else(|| ToolError::msg("Invalid ELF header"))?;
    Ok(u16::from_le_bytes([slice[0], slice[1]]))
}

fn read_u32_le(buf: &[u8], off: usize) -> ToolResult<u32> {
    let slice = buf
        .get(off..off + 4)
        .ok_or_else(|| ToolError::msg("Invalid ELF header"))?;
    Ok(u32::from_le_bytes([slice[0], slice[1], slice[2], slice[3]]))
}

fn read_u64_le(buf: &[u8], off: usize) -> ToolResult<u64> {
    let slice = buf
        .get(off..off + 8)
        .ok_or_else(|| ToolError::msg("Invalid ELF header"))?;
    Ok(u64::from_le_bytes([
        slice[0], slice[1], slice[2], slice[3], slice[4], slice[5], slice[6], slice[7],
    ]))
}

pub fn parse_java_records_from_elf(elf: &[u8]) -> ToolResult<Vec<(String, String)>> {
    if elf.len() < 64 {
        return Err(ToolError::msg("Invalid ELF section table"));
    }
    let shoff = read_u64_le(elf, 40)? as usize;
    let shentsize = read_u16_le(elf, 58)? as usize;
    let shnum = read_u16_le(elf, 60)? as usize;
    let shstrndx = read_u16_le(elf, 62)? as usize;
    if shnum == 0 {
        return Ok(Vec::new());
    }
    let table_end = shoff
        .checked_add(shnum.checked_mul(shentsize).ok_or_else(|| ToolError::msg("Invalid ELF section table"))?)
        .ok_or_else(|| ToolError::msg("Invalid ELF section table"))?;
    if shentsize < 64 || shstrndx >= shnum || table_end > elf.len() {
        return Err(ToolError::msg("Invalid ELF section table"));
    }

    let section = |index: usize| -> ToolResult<(usize, usize, usize)> {
        let off = shoff + shentsize * index;
        let name = read_u32_le(elf, off)? as usize;
        let start = read_u64_le(elf, off + 24)? as usize;
        let size = read_u64_le(elf, off + 32)? as usize;
        let end = start
            .checked_add(size)
            .ok_or_else(|| ToolError::msg("Invalid ELF section table"))?;
        Ok((name, start, end))
    };

    let (_, str_base, str_limit) = section(shstrndx)?;
    if str_limit > elf.len() {
        return Err(ToolError::msg("Invalid ELF section table"));
    }

    let entry_re = Regex::new(r"^([A-Za-z_][A-Za-z_0-9]*):([0-9a-f]{64})$").unwrap();
    let mut records = Vec::new();
    let mut dedup = HashSet::new();
    for index in 0..shnum {
        let (name_off, start, end) = section(index)?;
        let name_pos = str_base
            .checked_add(name_off)
            .ok_or_else(|| ToolError::msg("Invalid ELF section table"))?;
        if name_pos > str_limit || !elf[name_pos..str_limit].starts_with(b".openeasy.java\0") {
            continue;
        }
        if end > elf.len() || end == start || elf[end - 1] != 0 {
            return Err(ToolError::msg("Invalid Java EDK section"));
        }
        for raw in elf[start..end - 1].split(|&b| b == 0) {
            let s = std::str::from_utf8(raw)
                .map_err(|_| ToolError::msg("Invalid Java EDK dependency"))?;
            let cap = entry_re
                .captures(s)
                .ok_or_else(|| ToolError::msg("Invalid Java EDK dependency"))?;
            let pair = (cap[1].to_string(), cap[2].to_string());
            if dedup.insert(pair.clone()) {
                records.push(pair);
            }
        }
    }
    Ok(records)
}

fn resolve_android_bundle_dir(root: &Path, name: &str) -> PathBuf {
    let canonical = root.join("libs").join(name).join("android");
    if canonical.join("manifest.json").is_file() {
        canonical
    } else {
        root.join("lib").join("android").join(name)
    }
}

impl JavaLibraries {
    pub fn load(root: &Path, elf: &[u8]) -> ToolResult<Self> {
        let mut out = Self::default();
        let mut seen_digests = HashSet::<String>::new();
        let mut selected_maven = HashMap::<Vec<String>, (String, String, String)>::new();
        let mut archives: Vec<(PathBuf, BTreeMap<String, String>)> = Vec::new();
        let jar_in_aar_re = Regex::new(r"^(?:classes\.jar|libs/[^/]+\.jar)$").unwrap();

        for (name, expected) in parse_java_records_from_elf(elf)? {
            let directory = resolve_android_bundle_dir(root, &name);
            let metadata_path = directory.join("manifest.json");
            let metadata = fs::read(&metadata_path)
                .map_err(|e| ToolError::msg(format!("{}: {e}", metadata_path.display())))?;
            if sha256_bytes(&metadata) != expected {
                return Err(ToolError::msg(format!(
                    "{name}: different Java support library installed, please recompile"
                )));
            }
            let manifest: Value = serde_json::from_slice(&metadata)?;
            if manifest.get("format").and_then(Value::as_i64) != Some(1)
                || manifest.get("id").and_then(Value::as_str) != Some(name.as_str())
            {
                return Err(ToolError::msg(format!("Invalid Java EDK metadata: {name}")));
            }

            if let Some(artifacts) = manifest
                .get("maven")
                .and_then(|m| m.get("artifacts"))
                .and_then(Value::as_object)
            {
                for (coord, checksum_val) in artifacts {
                    let checksum = checksum_val
                        .as_str()
                        .ok_or_else(|| ToolError::msg(format!("Invalid maven checksum in {name}")))?;
                    let (gav, ext) = coord
                        .rsplit_once('@')
                        .ok_or_else(|| ToolError::msg(format!("Invalid maven coordinate {coord}")))?;
                    let parts: Vec<&str> = gav.split(':').collect();
                    if parts.len() < 3 {
                        return Err(ToolError::msg(format!("Invalid maven coordinate {coord}")));
                    }
                    let mut key = vec![parts[0].to_string(), parts[1].to_string()];
                    for c in &parts[3..] {
                        key.push((*c).to_string());
                    }
                    key.push(ext.to_string());
                    match selected_maven.get(&key) {
                        Some((prior_coord, prior_sha, prior_lib)) => {
                            if prior_coord != coord || prior_sha != checksum {
                                return Err(ToolError::msg(format!(
                                    "Maven conflict: {prior_lib} uses {prior_coord}, {name} uses {coord}. Reinstall the libraries with the same version and checksum."
                                )));
                            }
                        }
                        None => {
                            selected_maven.insert(
                                key,
                                (coord.clone(), checksum.to_string(), name.clone()),
                            );
                        }
                    }
                }
            }

            if let Some(perms) = manifest.get("permissions").and_then(Value::as_array) {
                for p in perms {
                    if let Some(s) = p.as_str() {
                        out.permissions.insert(s.to_string());
                    }
                }
            }

            let files_map = manifest
                .get("files")
                .and_then(Value::as_object)
                .ok_or_else(|| ToolError::msg(format!("Invalid Java EDK files map: {name}")))?;
            let dir_resolved = resolve_path(&directory);
            let gradle_src_resolved = resolve_path(&directory.join("gradle-src"));
            let mut local_aars: BTreeMap<String, BTreeMap<String, String>> = BTreeMap::new();

            for (relative, digest_val) in files_map {
                let digest = digest_val
                    .as_str()
                    .ok_or_else(|| ToolError::msg(format!("Invalid file digest in {name}")))?;
                let path = directory.join(relative);
                let path_resolved = resolve_path(&path);
                if !path_resolved.starts_with(&dir_resolved) {
                    return Err(ToolError::msg(format!(
                        "{name}: path escapes library directory: {relative}"
                    )));
                }
                if sha256_file(&path)? != digest {
                    return Err(ToolError::msg(format!(
                        "{name}: modified {relative}, reinstall this support library"
                    )));
                }
                if relative == "plugin.gradle" {
                    if seen_digests.insert(digest.to_string()) {
                        out.gradle_scripts.push(path);
                    }
                    continue;
                }
                if relative.starts_with("gradle-src/") {
                    let rel = path_resolved
                        .strip_prefix(&gradle_src_resolved)
                        .map_err(|_| ToolError::msg(format!("Invalid gradle-src path: {relative}")))?
                        .to_path_buf();
                    out.gradle_sources.push((path, rel));
                    continue;
                }
                if let Some(rest) = relative.strip_prefix("aar/") {
                    let (archive, entry) = rest.split_once('/').ok_or_else(|| {
                        ToolError::msg(format!("{name}: invalid AAR file path {relative}"))
                    })?;
                    if !jar_in_aar_re.is_match(entry) {
                        local_aars
                            .entry(archive.to_string())
                            .or_default()
                            .insert(entry.to_string(), digest.to_string());
                        continue;
                    }
                } else if relative.starts_with("licenses/") {
                    out.notices
                        .push((path, format!("assets/java-edk/{name}/{relative}")));
                    continue;
                } else if relative == &format!("EasyBridge_{name}.java") {
                    out.sources.push(path.clone());
                }

                if path
                    .extension()
                    .and_then(|e| e.to_str())
                    .is_some_and(|e| e.eq_ignore_ascii_case("jar"))
                    && seen_digests.insert(digest.to_string())
                {
                    out.jars.push(path);
                }
            }

            let order: Vec<String> = match manifest.get("aarOrder").and_then(Value::as_array) {
                Some(arr) => arr
                    .iter()
                    .map(|v| {
                        v.as_str()
                            .map(str::to_string)
                            .ok_or_else(|| ToolError::msg(format!("{name}: invalid aarOrder")))
                    })
                    .collect::<ToolResult<Vec<_>>>()?,
                None => local_aars.keys().cloned().collect(),
            };
            let order_set: BTreeSet<&str> = order.iter().map(String::as_str).collect();
            let local_set: BTreeSet<&str> = local_aars.keys().map(String::as_str).collect();
            if order_set != local_set || order.len() != local_aars.len() {
                return Err(ToolError::msg(format!(
                    "{name}: inconsistent AAR order, reinstall the library"
                )));
            }
            for archive in order {
                if let Some(entries) = local_aars.remove(&archive) {
                    archives.push((directory.join("aar").join(&archive), entries));
                }
            }
        }

        // Android's merger consumes higher-priority manifests first (`main` before deps).
        archives.sort_by_key(|(dir, _)| dir.file_name().and_then(|n| n.to_str()) != Some("main"));
        // Deduplicate by directory path while keeping order.
        let mut seen_dirs = HashSet::new();
        for (dir, entries) in archives {
            if seen_dirs.insert(dir.clone()) {
                out.aars.push((dir, entries));
            }
        }
        if !out.jars.is_empty() {
            out.sources.push(
                root.join("tools")
                    .join("java-edk")
                    .join("bridge")
                    .join("EasyAndroid.java"),
            );
        }
        Ok(out)
    }

    pub fn patch_activity(&self, source: &str) -> ToolResult<String> {
        if self.jars.is_empty() {
            return Ok(source.to_string());
        }
        let anchor = "class MainActivity extends Activity";
        if source.matches(anchor).count() != 1 {
            return Err(ToolError::msg(
                "Android Activity template changed. Check Java EDK attachment.",
            ));
        }
        Ok(source.replacen(anchor, "class MainActivity extends EasyActivity", 1))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::util::ScratchDir;

    fn make_elf_with_java_records(entries: &[(&str, &str)]) -> Vec<u8> {
        let shstrtab = b"\0.shstrtab\0.openeasy.java\0";
        let mut payload = Vec::new();
        for (name, sha) in entries {
            payload.extend_from_slice(format!("{name}:{sha}").as_bytes());
            payload.push(0);
        }
        let shoff: u64 = 64;
        let shentsize: u16 = 64;
        let shnum: u16 = 3;
        let shstrndx: u16 = 1;
        let shstr_off: u64 = 64 + 3 * 64;
        let payload_off: u64 = shstr_off + shstrtab.len() as u64;

        let mut elf = vec![0u8; payload_off as usize + payload.len()];
        elf[40..48].copy_from_slice(&shoff.to_le_bytes());
        elf[58..60].copy_from_slice(&shentsize.to_le_bytes());
        elf[60..62].copy_from_slice(&shnum.to_le_bytes());
        elf[62..64].copy_from_slice(&shstrndx.to_le_bytes());

        // Section 1: .shstrtab (name offset = 1)
        let s1 = 64 + 64;
        elf[s1..s1 + 4].copy_from_slice(&1u32.to_le_bytes());
        elf[s1 + 24..s1 + 32].copy_from_slice(&shstr_off.to_le_bytes());
        elf[s1 + 32..s1 + 40].copy_from_slice(&(shstrtab.len() as u64).to_le_bytes());

        // Section 2: .openeasy.java (name offset = 11)
        let s2 = 64 + 128;
        elf[s2..s2 + 4].copy_from_slice(&11u32.to_le_bytes());
        elf[s2 + 24..s2 + 32].copy_from_slice(&payload_off.to_le_bytes());
        elf[s2 + 32..s2 + 40].copy_from_slice(&(payload.len() as u64).to_le_bytes());

        elf[shstr_off as usize..payload_off as usize].copy_from_slice(shstrtab);
        elf[payload_off as usize..].copy_from_slice(&payload);
        elf
    }

    #[test]
    fn loads_canonical_libs_and_falls_back_to_legacy_lib() {
        let tmp = ScratchDir::new("java-libs-layout-", None).unwrap();
        let root = tmp.path();

        // Canonical bundle: libs/canon_mod/android/
        let canon_dir = root.join("libs").join("canon_mod").join("android");
        fs::create_dir_all(&canon_dir).unwrap();
        let canon_jar = canon_dir.join("library.jar");
        fs::write(&canon_jar, b"canon-jar").unwrap();
        let canon_jar_sha = sha256_file(&canon_jar).unwrap();
        let canon_manifest = serde_json::json!({
            "format": 1,
            "id": "canon_mod",
            "permissions": ["android.permission.INTERNET"],
            "files": { "library.jar": canon_jar_sha }
        })
        .to_string();
        fs::write(canon_dir.join("manifest.json"), &canon_manifest).unwrap();
        let canon_sha = sha256_bytes(canon_manifest.as_bytes());

        // Legacy bundle: lib/android/legacy_mod/
        let legacy_dir = root.join("lib").join("android").join("legacy_mod");
        fs::create_dir_all(&legacy_dir).unwrap();
        let legacy_jar = legacy_dir.join("library.jar");
        fs::write(&legacy_jar, b"legacy-jar").unwrap();
        let legacy_jar_sha = sha256_file(&legacy_jar).unwrap();
        let legacy_manifest = serde_json::json!({
            "format": 1,
            "id": "legacy_mod",
            "permissions": ["android.permission.VIBRATE"],
            "files": { "library.jar": legacy_jar_sha }
        })
        .to_string();
        fs::write(legacy_dir.join("manifest.json"), &legacy_manifest).unwrap();
        let legacy_sha = sha256_bytes(legacy_manifest.as_bytes());

        // Canonical takes precedence when both exist for the same name.
        let dup_legacy = root.join("lib").join("android").join("canon_mod");
        fs::create_dir_all(&dup_legacy).unwrap();
        fs::write(dup_legacy.join("manifest.json"), b"{}").unwrap();
        assert_eq!(resolve_android_bundle_dir(root, "canon_mod"), canon_dir);
        assert_eq!(resolve_android_bundle_dir(root, "legacy_mod"), legacy_dir);

        let elf = make_elf_with_java_records(&[
            ("canon_mod", &canon_sha),
            ("legacy_mod", &legacy_sha),
        ]);
        let loaded = JavaLibraries::load(root, &elf).unwrap();
        assert!(loaded.permissions.contains("android.permission.INTERNET"));
        assert!(loaded.permissions.contains("android.permission.VIBRATE"));
        assert_eq!(loaded.jars, vec![canon_jar, legacy_jar]);
    }
}
