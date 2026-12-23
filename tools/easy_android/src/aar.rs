use crate::util::{
    native_abi, resolve_path, run_cmd, write_zip_file_entry, ToolError, ToolResult,
};
use crate::xml::{parse_xml_bytes, XmlElement};
use regex::Regex;
use serde_json::json;
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::fs;
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use zip::CompressionMethod;

pub fn parse_placeholder(text: &str) -> ToolResult<(String, String)> {
    let Some((key, value)) = text.split_once('=') else {
        return Err(ToolError::msg(format!(
            "invalid or reserved manifest placeholder: {text:?} (use NAME=VALUE)"
        )));
    };
    let key_re = Regex::new(r"^[^\s{}=]+$").unwrap();
    if !key_re.is_match(key) || matches!(key, "applicationId" | "packageName") {
        return Err(ToolError::msg(format!(
            "invalid or reserved manifest placeholder: {key:?} (use NAME=VALUE)"
        )));
    }
    Ok((key.to_string(), value.to_string()))
}

pub fn read_manifest(path: &Path) -> ToolResult<XmlElement> {
    let data = fs::read(path).map_err(|e| ToolError::msg(format!("{}: {e}", path.display())))?;
    let root = parse_xml_bytes(&data, &path.display().to_string())?;
    if root.tag != "manifest" {
        return Err(ToolError::msg(format!(
            "{}: expected a manifest root element",
            path.display()
        )));
    }
    Ok(root)
}

fn check_providers(application: &XmlElement) -> ToolResult<()> {
    let mut owners: HashMap<String, String> = HashMap::new();
    for provider in application.find_children("provider") {
        let prov_name = provider.get_attr("android:name").unwrap_or("").to_string();
        if let Some(authorities) = provider.get_attr("android:authorities") {
            for authority in authorities.split(';') {
                if authority.is_empty() {
                    continue;
                }
                if let Some(prev) = owners.get(authority) {
                    if prev != &prov_name {
                        return Err(ToolError::msg(format!(
                            "duplicate Android content provider authority {authority}"
                        )));
                    }
                } else {
                    owners.insert(authority.to_string(), prov_name.clone());
                }
            }
        }
    }
    Ok(())
}

#[derive(Debug, Default)]
pub struct AndroidArchives {
    pub manifests: Vec<String>,
    pub packages: BTreeSet<String>,
    pub resources: Vec<(PathBuf, Vec<String>)>,
    pub symbols: HashSet<PathBuf>,
    pub extra: BTreeMap<String, (PathBuf, String, CompressionMethod)>,
}

impl AndroidArchives {
    pub fn load(
        aars: &[(PathBuf, BTreeMap<String, String>)],
        abi: &str,
    ) -> ToolResult<Self> {
        let mut out = Self::default();
        let pkg_re = Regex::new(r"^[A-Za-z_]\w*(\.[A-Za-z_]\w*)*$").unwrap();
        let mut seen: HashSet<Vec<(String, String)>> = HashSet::new();

        for (directory, files) in aars {
            let key: Vec<(String, String)> = files
                .iter()
                .map(|(k, v)| (k.clone(), v.clone()))
                .collect();
            if !seen.insert(key) {
                continue;
            }
            if !files.contains_key("AndroidManifest.xml") {
                return Err(ToolError::msg(format!(
                    "{}: missing AndroidManifest.xml",
                    directory.display()
                )));
            }
            let manifest = resolve_path(&directory.join("AndroidManifest.xml"));
            let root = read_manifest(&manifest)?;
            let package = root.get_attr("package").unwrap_or("");
            if !pkg_re.is_match(package) {
                return Err(ToolError::msg(format!(
                    "{}: expected a library package name",
                    manifest.display()
                )));
            }
            out.packages.insert(package.to_string());
            out.manifests.push(manifest.to_string_lossy().into_owned());

            let mut resources = Vec::new();
            let mut native_abis = BTreeSet::new();
            for (name, digest) in files {
                let path = directory.join(name);
                if name.starts_with("res/") {
                    resources.push(name.clone());
                } else if name == "R.txt" {
                    out.symbols.insert(directory.clone());
                } else if name.starts_with("assets/") {
                    out.add_extra(name, &path, digest, CompressionMethod::Deflated)?;
                } else if let Some(rest) = name.strip_prefix("jni/") {
                    let mut parts = rest.split('/');
                    let (Some(cpu), Some(filename), None) = (parts.next(), parts.next(), parts.next()) else {
                        continue;
                    };
                    native_abis.insert(cpu.to_string());
                    if cpu == abi {
                        if filename == "libeasy_app.so" || native_abi(&path)? != abi {
                            return Err(ToolError::msg(format!(
                                "{}: invalid {abi} library or reserved name",
                                path.display()
                            )));
                        }
                        out.add_extra(
                            &format!("lib/{abi}/{filename}"),
                            &path,
                            digest,
                            CompressionMethod::Stored,
                        )?;
                    }
                }
            }
            if !native_abis.is_empty() && !native_abis.contains(abi) {
                let avail: Vec<&str> = native_abis.iter().map(String::as_str).collect();
                return Err(ToolError::msg(format!(
                    "{}: missing JNI binaries for {abi}, available: {:?}",
                    directory.display(),
                    avail
                )));
            }
            if !resources.is_empty() {
                out.resources.push((directory.clone(), resources));
            }
        }
        Ok(out)
    }

    fn add_extra(
        &mut self,
        entry: &str,
        path: &Path,
        digest: &str,
        method: CompressionMethod,
    ) -> ToolResult<()> {
        if let Some((prior_path, prior_digest, _)) = self.extra.get(entry) {
            if prior_digest != digest {
                return Err(ToolError::msg(format!(
                    "conflicting APK entry {entry} from {} and {}",
                    prior_path.display(),
                    path.display()
                )));
            }
        } else {
            self.extra.insert(
                entry.to_string(),
                (path.to_path_buf(), digest.to_string(), method),
            );
        }
        Ok(())
    }

    pub fn merge_manifest(
        &self,
        xml: &XmlElement,
        work: &Path,
        toolchain: &Path,
        java: &Path,
        overlays: &[PathBuf],
        placeholders: &[(String, String)],
    ) -> ToolResult<PathBuf> {
        let manifest = work.join("AndroidManifest.xml");
        if self.manifests.is_empty() && overlays.is_empty() && placeholders.is_empty() {
            fs::write(&manifest, xml.to_xml_string(true))?;
            return Ok(manifest);
        }
        let merger_dir = resolve_merger_dir(toolchain);
        let lib_dir = if merger_dir.join("lib").is_dir() {
            merger_dir.join("lib")
        } else {
            merger_dir.join("out").join("lib")
        };
        let has_jar = fs::read_dir(&lib_dir)
            .ok()
            .into_iter()
            .flatten()
            .flatten()
            .any(|e| {
                e.path()
                    .extension()
                    .and_then(|s| s.to_str())
                    .is_some_and(|s| s.eq_ignore_ascii_case("jar"))
            });
        if !has_jar {
            return Err(ToolError::msg(format!(
                "Android manifest merger missing at {}. Refresh the OpenEasy toolchain.",
                lib_dir.display()
            )));
        }

        let sdk = xml
            .find_child("uses-sdk")
            .ok_or_else(|| ToolError::msg("Host AndroidManifest.xml missing uses-sdk"))?;
        let base_min = sdk.get_attr("android:minSdkVersion").unwrap_or("28").to_string();
        let mut minimum = base_min.clone();
        let mut target = sdk
            .get_attr("android:targetSdkVersion")
            .unwrap_or("35")
            .to_string();
        for path in overlays {
            let overlay_root = read_manifest(path)?;
            if let Some(cfg) = overlay_root.find_child("uses-sdk") {
                if let Some(m) = cfg.get_attr("android:minSdkVersion") {
                    minimum = m.to_string();
                }
                if let Some(t) = cfg.get_attr("android:targetSdkVersion") {
                    target = t.to_string();
                }
            }
        }
        if let (Ok(min_v), Ok(base_v)) = (minimum.parse::<i64>(), base_min.parse::<i64>()) {
            if min_v < base_v {
                return Err(ToolError::msg(
                    "manifest overlay cannot lower the native host's minSdkVersion",
                ));
            }
        }

        let overlay_strs: Vec<String> = overlays
            .iter()
            .rev()
            .map(|p| resolve_path(p).to_string_lossy().into_owned())
            .collect();
        let mut ph_map = serde_json::Map::new();
        for (k, v) in placeholders {
            ph_map.insert(k.clone(), json!(v));
        }
        let inputs = json!({
            "applicationId": xml.get_attr("package").unwrap_or(""),
            "libraries": self.manifests,
            "minSdk": minimum,
            "targetSdk": target,
            "overlays": overlay_strs,
            "placeholders": ph_map,
        });
        fs::write(work.join("OpenEasyManifest.xml"), xml.to_xml_string(true))?;

        let cp = format!("{}/*", lib_dir.to_string_lossy());
        let mut child = Command::new(java)
            .arg("-Dfile.encoding=UTF-8")
            .arg("-Djavax.xml.accessExternalDTD=")
            .arg("-Djavax.xml.accessExternalSchema=")
            .arg("-cp")
            .arg(&cp)
            .arg(merger_dir.join("MergeManifest.java"))
            .current_dir(work)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|e| ToolError::msg(format!("Failed to launch manifest merger: {e}")))?;

        if let Some(mut stdin) = child.stdin.take() {
            stdin.write_all(inputs.to_string().as_bytes())?;
        }
        let output = child.wait_with_output()?;
        let mut combined = String::from_utf8_lossy(&output.stdout).into_owned();
        if !output.stderr.is_empty() {
            if !combined.is_empty() && !combined.ends_with('\n') {
                combined.push('\n');
            }
            combined.push_str(&String::from_utf8_lossy(&output.stderr));
        }
        if !output.status.success() {
            return Err(ToolError::msg(format!(
                "Android manifest merge failed:\n{}",
                combined.trim()
            )));
        }
        if !combined.trim().is_empty() {
            println!("{}", combined.trim());
        }

        let root = read_manifest(&manifest)?;
        let application = root
            .find_child("application")
            .ok_or_else(|| ToolError::msg("merged manifest has no application"))?;
        check_providers(application)?;
        let original: BTreeSet<&str> = xml
            .find_children("uses-permission")
            .into_iter()
            .filter_map(|n| n.get_attr("android:name"))
            .collect();
        for item in root.child_elements() {
            if item.tag.starts_with("uses-permission") {
                if let Some(name) = item.get_attr("android:name") {
                    if !original.contains(name) {
                        println!("AAR request: {name}");
                    }
                }
            }
        }
        Ok(manifest)
    }

    pub fn link_options(&self, aapt2: &Path, work: &Path) -> ToolResult<Vec<String>> {
        if self.resources.is_empty() {
            return Ok(Vec::new());
        }
        let mut options = vec!["--java".to_string(), "generated".to_string()];
        if !self.packages.is_empty() {
            let joined: Vec<&str> = self.packages.iter().map(String::as_str).collect();
            options.push("--extra-packages".to_string());
            options.push(joined.join(":"));
        }
        for (index, (source, paths)) in self.resources.iter().enumerate() {
            let stage_name = format!("aar{index}");
            let stage = work.join(&stage_name);
            for name in paths {
                let dest = stage.join(name);
                if let Some(parent) = dest.parent() {
                    fs::create_dir_all(parent)?;
                }
                fs::copy(source.join(name), dest)?;
            }
            // AAPT2 on Windows cannot enumerate non-ASCII parent directories via --dir.
            run_cmd(
                aapt2,
                ["compile", "--dir", "res", "-o", "compiled.zip"],
                Some(&stage),
            )?;
            options.push(format!("{stage_name}/compiled.zip"));
        }
        Ok(options)
    }

    pub fn write_entries<W: Write + io::Seek>(
        &self,
        apk: &mut zip::ZipWriter<W>,
    ) -> ToolResult<()> {
        for (entry, (path, _, method)) in &self.extra {
            write_zip_file_entry(apk, entry, path, *method)?;
        }
        Ok(())
    }
}

fn resolve_merger_dir(toolchain: &Path) -> PathBuf {
    let installed = toolchain.join("tools").join("java-edk").join("merger");
    if installed.is_dir() {
        return installed;
    }
    toolchain.join("edk").join("java").join("merger")
}
