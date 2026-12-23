use crate::util::{
    download_https_via_java, home_dir, java_tool, resolve_path, run_cmd, sha512_file, ScratchDir,
    ToolError, ToolResult,
};
use percent_encoding::percent_decode_str;
use regex::Regex;
use std::collections::HashSet;
use std::ffi::OsString;
use std::fs::{self, File};
use std::io::Read;
use std::path::{Path, PathBuf};
use url::Url;
use zip::ZipArchive;

pub const MAVEN_DIR_NAME: &str = "apache-maven-3.9.11";
const CENTRAL: &str = "https://repo.maven.apache.org/maven2/";
const GOOGLE: &str = "https://dl.google.com/dl/android/maven2/";
const MAVEN_SHA512: &str = "03e2d65d4483a3396980629f260e25cac0d8b6f7f2791e4dc20bc83f9514db8d\
0f05b0479e699a5f34679250c49c8e52e961262ded468a20de0be254d8207076";

fn maven_home() -> PathBuf {
    home_dir().join(".openeasy").join("maven")
}

pub fn prepare(destination: &Path, offline: bool) -> ToolResult<PathBuf> {
    let filename = format!("{MAVEN_DIR_NAME}-bin.zip");
    let home = maven_home();
    let archive = home.join(&filename);
    fs::create_dir_all(&home)?;
    if !archive.exists() {
        if offline {
            return Err(ToolError::msg(format!(
                "Missing {} in offline mode",
                archive.display()
            )));
        }
        let url = format!("{CENTRAL}org/apache/maven/apache-maven/3.9.11/{filename}");
        let tmp = ScratchDir::new("oe-mvn-dl-", Some(&home))?;
        let download = tmp.path().join(&filename);
        download_https_via_java(&url, &download, 60)?;
        if sha512_file(&download)? != MAVEN_SHA512 {
            return Err(ToolError::msg(format!("Invalid SHA-512 for {url}")));
        }
        fs::rename(&download, &archive)?;
    }
    if sha512_file(&archive)? != MAVEN_SHA512 {
        return Err(ToolError::msg(format!(
            "Invalid SHA-512 for {}",
            archive.display()
        )));
    }

    let wanted = Regex::new(&format!(
        r"^{}/(LICENSE|NOTICE|lib/[^/]+\.(jar|license))$",
        regex::escape(MAVEN_DIR_NAME)
    ))
    .unwrap();
    let mut zip = ZipArchive::new(File::open(&archive)?)?;
    for i in 0..zip.len() {
        let mut entry = zip.by_index(i)?;
        let name = entry.name()?.into_owned();
        if !wanted.is_match(&name) {
            continue;
        }
        let output = destination.join(&name);
        if let Some(parent) = output.parent() {
            fs::create_dir_all(parent)?;
        }
        let mut data = Vec::new();
        entry.read_to_end(&mut data)?;
        let same = output.is_file() && fs::read(&output).ok().as_deref() == Some(data.as_slice());
        if !same {
            fs::write(&output, &data)?;
        }
    }
    Ok(destination.join(MAVEN_DIR_NAME))
}

pub fn repository_url(value: &str) -> ToolResult<String> {
    let url_str = if !value.starts_with("https:")
        && !value.starts_with("file:")
        && Path::new(value).is_dir()
    {
        let resolved = resolve_path(Path::new(value));
        Url::from_directory_path(&resolved)
            .map_err(|_| ToolError::msg(format!("Invalid directory path: {value}")))?
            .to_string()
    } else {
        value.to_string()
    };

    let parsed = Url::parse(&url_str).map_err(|_| {
        ToolError::msg(format!(
            "Use an HTTPS URL or local directory as Maven repository: {url_str}"
        ))
    })?;
    if parsed.scheme() == "file" && parsed.host_str().is_none() && parsed.path().starts_with('/') {
        let decoded = percent_decode_str(&url_str)
            .decode_utf8()
            .map_err(|e| ToolError::msg(format!("Invalid file URL {url_str}: {e}")))?;
        return Ok(decoded.replace('%', "%25"));
    }
    if parsed.scheme() == "https"
        && parsed.host_str().is_some()
        && parsed.username().is_empty()
        && parsed.password().is_none()
    {
        return Ok(url_str);
    }
    Err(ToolError::msg(format!(
        "Use an HTTPS URL or local directory as Maven repository: {url_str}"
    )))
}

pub fn resolve(
    maven_dir_hint: &Path,
    coordinates: &[String],
    repositories: &[String],
    offline: bool,
    cache: Option<&Path>,
) -> ToolResult<Vec<(String, PathBuf)>> {
    if coordinates.is_empty() {
        return Ok(Vec::new());
    }
    let coord_re = Regex::new(
        r"^(?:[A-Za-z0-9_][A-Za-z0-9_.+-]*:){2}[A-Za-z0-9_][A-Za-z0-9_.+-]*(?:@(?:aar|jar|pom))?$",
    )
    .unwrap();
    for name in coordinates {
        if !coord_re.is_match(name) {
            return Err(ToolError::msg(format!(
                "Expected group:artifact:version[@aar|@jar|@pom], got {name:?}"
            )));
        }
    }

    let raw_repos: Vec<String> = if repositories.is_empty() {
        vec![CENTRAL.to_string(), GOOGLE.to_string()]
    } else {
        repositories.to_vec()
    };
    let mut repos = Vec::new();
    let mut seen_repos = HashSet::new();
    for repo in &raw_repos {
        let normalized = repository_url(repo)?;
        if seen_repos.insert(normalized.clone()) {
            repos.push(normalized);
        }
    }

    let bundled = maven_dir_hint.join(MAVEN_DIR_NAME);
    let maven = if bundled.is_dir() {
        bundled
    } else {
        prepare(&maven_home(), offline)?
    };
    let resolver_java = maven_dir_hint.join("Resolver.java");
    if !resolver_java.is_file() {
        return Err(ToolError::msg(format!(
            "Missing Maven Resolver helper at {}",
            resolver_java.display()
        )));
    }
    let java = java_tool("java");
    let local = resolve_path(
        cache
            .map(Path::to_path_buf)
            .unwrap_or_else(|| maven_home().join("repository"))
            .as_path(),
    );
    let tmp = ScratchDir::new("oe-maven-", None)?;
    let result_path = tmp.path().join("resolved.json");

    let cp = format!("{}/*", maven.join("lib").to_string_lossy());
    let mut cmd_args: Vec<OsString> = vec![
        "-Dfile.encoding=UTF-8".into(),
        "-Dorg.slf4j.simpleLogger.defaultLogLevel=error".into(),
        "-cp".into(),
        cp.into(),
        resolver_java.into_os_string(),
        result_path.as_os_str().to_os_string(),
        local.into_os_string(),
        (if offline { "true" } else { "false" }).into(),
        repos.len().to_string().into(),
    ];
    for r in &repos {
        cmd_args.push(r.into());
    }
    for c in coordinates {
        cmd_args.push(c.into());
    }
    run_cmd(&java, cmd_args, None)?;

    let raw = fs::read_to_string(&result_path)?;
    let pairs: Vec<(String, String)> = serde_json::from_str(&raw)?;
    Ok(pairs
        .into_iter()
        .map(|(coord, path)| (coord, PathBuf::from(path)))
        .collect())
}
