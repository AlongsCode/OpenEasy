use regex::Regex;
use sha2::{Digest, Sha256, Sha512};
use std::collections::BTreeSet;
use std::env;
use std::ffi::{OsStr, OsString};
use std::fs::{self, File};
use std::io::{self, Read, Write};
use std::path::{Component, Path, PathBuf};
use std::process::{Command, Stdio};
use std::thread;
use std::time::Duration;

#[derive(Debug)]
pub enum ToolError {
    Message(String),
    ExitCode(i32),
}

impl ToolError {
    pub fn msg(s: impl Into<String>) -> Self {
        Self::Message(s.into())
    }
}

impl std::fmt::Display for ToolError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Message(s) => write!(f, "{s}"),
            Self::ExitCode(c) => write!(f, "exit status {c}"),
        }
    }
}

impl From<String> for ToolError {
    fn from(s: String) -> Self {
        Self::Message(s)
    }
}

impl From<&str> for ToolError {
    fn from(s: &str) -> Self {
        Self::Message(s.to_string())
    }
}

impl From<io::Error> for ToolError {
    fn from(e: io::Error) -> Self {
        Self::Message(e.to_string())
    }
}

impl From<serde_json::Error> for ToolError {
    fn from(e: serde_json::Error) -> Self {
        Self::Message(e.to_string())
    }
}

impl From<zip::result::ZipError> for ToolError {
    fn from(e: zip::result::ZipError) -> Self {
        Self::Message(e.to_string())
    }
}

pub type ToolResult<T> = Result<T, ToolError>;

pub const ANDROID_NS: &str = "http://schemas.android.com/apk/res/android";

pub fn exe_suffix() -> &'static str {
    if cfg!(windows) {
        ".exe"
    } else {
        ""
    }
}

pub fn with_exe(base: &Path, name: &str) -> PathBuf {
    base.join(format!("{name}{}", exe_suffix()))
}

pub fn classpath_sep() -> &'static str {
    if cfg!(windows) {
        ";"
    } else {
        ":"
    }
}

pub fn home_dir() -> PathBuf {
    if cfg!(windows) {
        if let Some(p) = env::var_os("USERPROFILE").filter(|v| !v.is_empty()) {
            return PathBuf::from(p);
        }
        if let (Some(d), Some(p)) = (env::var_os("HOMEDRIVE"), env::var_os("HOMEPATH")) {
            let mut s = d;
            s.push(p);
            return PathBuf::from(s);
        }
    }
    if let Some(p) = env::var_os("HOME").filter(|v| !v.is_empty()) {
        return PathBuf::from(p);
    }
    PathBuf::from(".")
}

pub fn default_sdk_dir() -> PathBuf {
    for key in ["ANDROID_HOME", "ANDROID_SDK_ROOT"] {
        if let Some(v) = env::var_os(key).filter(|s| !s.is_empty()) {
            return PathBuf::from(v);
        }
    }
    if cfg!(windows) {
        let base = env::var_os("LOCALAPPDATA")
            .filter(|s| !s.is_empty())
            .map(PathBuf::from)
            .unwrap_or_else(home_dir);
        base.join("Android").join("Sdk")
    } else {
        home_dir().join("Android").join("Sdk")
    }
}

// Match the Windows toolchain manager. Select one complete JDK for the whole
// packaging process, including when the IDE was running during installation.
#[cfg(windows)]
fn windows_jdk() -> Option<PathBuf> {
    fn usable(home: &Path) -> bool {
        let bin = home.join("bin");
        ["java.exe", "javac.exe", "jar.exe", "keytool.exe"].iter().all(|file| bin.join(file).is_file())
            && fs::read_to_string(home.join("release")).ok().is_some_and(|release| {
                release.lines().filter_map(|line| line.strip_prefix("JAVA_VERSION=\"")).any(|version| {
                    version.split(|ch: char| !ch.is_ascii_digit()).next()
                        .and_then(|n| n.parse::<u32>().ok()).is_some_and(|v| v >= 17)
                })
            })
    }
    if let Some(home) = env::var_os("JAVA_HOME").map(PathBuf::from).filter(|dir| dir.is_absolute() && usable(dir)) {
        return Some(home);
    }
    for bin in env::split_paths(&env::var_os("PATH").unwrap_or_default()) {
        if bin.is_absolute() && bin.join("javac.exe").is_file() {
            if let Some(home) = bin.parent().filter(|home| usable(home)) {
                return Some(home.to_path_buf());
            }
        }
    }
    if let Some(base) = env::var_os("LOCALAPPDATA").map(PathBuf::from).filter(|dir| dir.is_absolute()) {
        let home = base.join("OpenEasy/jdk-17");
        if usable(&home) {
            return Some(home);
        }
    }
    let base = env::var_os("ProgramFiles").map(PathBuf::from).filter(|dir| dir.is_absolute())?;
    let studio = base.join("Android/Android Studio/jbr");
    if usable(&studio) {
        return Some(studio);
    }
    for vendor in ["Eclipse Adoptium", "Java", "Microsoft"] {
        if let Ok(entries) = fs::read_dir(base.join(vendor)) {
            if let Some(home) = entries.flatten().map(|e| e.path()).filter(|home| usable(home)).max() {
                return Some(home);
            }
        }
    }
    None
}

pub fn java_tool(name: &str) -> PathBuf {
    let bin_name = format!("{name}{}", exe_suffix());
    #[cfg(windows)]
    {
        static HOME: std::sync::OnceLock<Option<PathBuf>> = std::sync::OnceLock::new();
        if let Some(home) = HOME.get_or_init(windows_jdk) {
            return home.join("bin").join(bin_name);
        }
    }
    #[cfg(not(windows))]
    if let Some(java_home) = env::var_os("JAVA_HOME").filter(|s| !s.is_empty()) {
        return PathBuf::from(java_home).join("bin").join(bin_name);
    }
    PathBuf::from(bin_name)
}

pub fn strip_utf8_bom(text: &str) -> &str {
    text.strip_prefix('\u{feff}').unwrap_or(text)
}

pub fn read_text_utf8_sig(path: &Path) -> ToolResult<String> {
    let text = fs::read_to_string(path)
        .map_err(|e| ToolError::msg(format!("{}: {e}", path.display())))?;
    Ok(strip_utf8_bom(&text).to_string())
}

pub fn sha256_bytes(data: &[u8]) -> String {
    let mut hasher = Sha256::new();
    hasher.update(data);
    hex_lower(&hasher.finalize())
}

pub fn sha256_file(path: &Path) -> ToolResult<String> {
    let mut file = File::open(path)
        .map_err(|e| ToolError::msg(format!("{}: {e}", path.display())))?;
    let mut hasher = Sha256::new();
    let mut buf = vec![0u8; 1024 * 1024];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    Ok(hex_lower(&hasher.finalize()))
}

pub fn sha512_file(path: &Path) -> ToolResult<String> {
    let mut file = File::open(path)
        .map_err(|e| ToolError::msg(format!("{}: {e}", path.display())))?;
    let mut hasher = Sha512::new();
    let mut buf = vec![0u8; 1024 * 1024];
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    Ok(hex_lower(&hasher.finalize()))
}

pub fn hex_lower(bytes: &[u8]) -> String {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut out = String::with_capacity(bytes.len() * 2);
    for &b in bytes {
        out.push(HEX[(b >> 4) as usize] as char);
        out.push(HEX[(b & 0x0f) as usize] as char);
    }
    out
}

pub fn native_abi(library: &Path) -> ToolResult<&'static str> {
    let mut file = File::open(library)
        .map_err(|e| ToolError::msg(format!("{}: {e}", library.display())))?;
    let mut elf = [0u8; 20];
    let n = file.read(&mut elf)?;
    if n < 20 || &elf[..4] != b"\x7fELF" || elf[5] != 1 || elf[16..18] != [3, 0] {
        return Err(ToolError::msg(
            "Expected an arm64-v8a, armeabi-v7a or x86_64 shared object",
        ));
    }
    let machine = u16::from_le_bytes([elf[18], elf[19]]);
    match (elf[4], machine) {
        (2, 183) => Ok("arm64-v8a"),
        (1, 40) => Ok("armeabi-v7a"),
        (2, 62) => Ok("x86_64"),
        _ => Err(ToolError::msg(
            "Expected an arm64-v8a, armeabi-v7a or x86_64 shared object",
        )),
    }
}

pub fn version_tuple(name: &str) -> Vec<u64> {
    let mut nums = Vec::new();
    let mut cur: Option<u64> = None;
    for b in name.bytes() {
        if b.is_ascii_digit() {
            let d = (b - b'0') as u64;
            cur = Some(cur.unwrap_or(0).saturating_mul(10).saturating_add(d));
        } else if let Some(v) = cur.take() {
            nums.push(v);
        }
    }
    if let Some(v) = cur {
        nums.push(v);
    }
    nums
}

/// Find the newest subdirectory matching `<prefix><digit>*` (empty prefix means `<digit>*`).
pub fn newest_version_dir(parent: &Path, prefix: &str) -> ToolResult<PathBuf> {
    let entries = fs::read_dir(parent)
        .map_err(|_| ToolError::msg(format!("Missing Android SDK component in {}", parent.display())))?;
    let mut best: Option<(Vec<u64>, PathBuf)> = None;
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let Some(name) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        let Some(rest) = name.strip_prefix(prefix) else {
            continue;
        };
        if !rest.bytes().next().is_some_and(|b| b.is_ascii_digit()) {
            continue;
        }
        let key = version_tuple(name);
        if best.as_ref().is_none_or(|(b, _)| key > *b) {
            best = Some((key, path));
        }
    }
    best.map(|(_, p)| p)
        .ok_or_else(|| ToolError::msg(format!("Missing Android SDK component in {}", parent.display())))
}

pub fn resolve_path(path: &Path) -> PathBuf {
    if let Ok(canon) = fs::canonicalize(path) {
        return strip_win_verbatim(&canon);
    }
    let abs = if path.is_absolute() {
        path.to_path_buf()
    } else {
        env::current_dir().unwrap_or_default().join(path)
    };
    normalize_lexical(&abs)
}

pub fn strip_win_verbatim(path: &Path) -> PathBuf {
    #[cfg(windows)]
    {
        if let Some(s) = path.to_str() {
            if let Some(rest) = s.strip_prefix(r"\\?\UNC\") {
                return PathBuf::from(format!(r"\\{rest}"));
            }
            if let Some(rest) = s.strip_prefix(r"\\?\") {
                return PathBuf::from(rest);
            }
        }
    }
    path.to_path_buf()
}

pub fn normalize_lexical(path: &Path) -> PathBuf {
    let mut out = PathBuf::new();
    for comp in path.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => {
                if !out.pop() {
                    out.push(comp.as_os_str());
                }
            }
            other => out.push(other.as_os_str()),
        }
    }
    out
}

pub fn relative_posix(path: &Path, base: &Path) -> ToolResult<String> {
    let rel = path.strip_prefix(base).map_err(|_| {
        ToolError::msg(format!(
            "Path {} is not inside {}",
            path.display(),
            base.display()
        ))
    })?;
    let mut parts = Vec::new();
    for c in rel.components() {
        match c {
            Component::Normal(p) => {
                let s = p.to_str().ok_or_else(|| ToolError::msg("Non-UTF-8 path"))?;
                parts.push(s);
            }
            Component::CurDir => {}
            _ => return Err(ToolError::msg(format!("Invalid relative path: {}", rel.display()))),
        }
    }
    Ok(parts.join("/"))
}

pub fn walk_files_sorted(root: &Path) -> ToolResult<Vec<PathBuf>> {
    let mut out = Vec::new();
    if !root.exists() {
        return Ok(out);
    }
    let mut stack = vec![root.to_path_buf()];
    while let Some(dir) = stack.pop() {
        for entry in fs::read_dir(&dir)? {
            let entry = entry?;
            let path = entry.path();
            let ft = entry.file_type()?;
            if ft.is_dir() {
                stack.push(path);
            } else if ft.is_file() {
                out.push(path);
            }
        }
    }
    out.sort();
    Ok(out)
}

pub fn copy_tree(src: &Path, dst: &Path, reject_symlinks: bool) -> ToolResult<()> {
    if !src.is_dir() {
        return Err(ToolError::msg(format!("Directory not found: {}", src.display())));
    }
    fs::create_dir_all(dst)?;
    let mut stack = vec![(src.to_path_buf(), dst.to_path_buf())];
    while let Some((from, to)) = stack.pop() {
        fs::create_dir_all(&to)?;
        for entry in fs::read_dir(&from)? {
            let entry = entry?;
            let path = entry.path();
            let ft = entry.file_type()?;
            if ft.is_symlink() {
                if reject_symlinks {
                    return Err(ToolError::msg(format!(
                        "Unexpected symbolic link in sources: {}",
                        path.display()
                    )));
                }
                continue;
            }
            let target = to.join(entry.file_name());
            if ft.is_dir() {
                stack.push((path, target));
            } else if ft.is_file() {
                fs::copy(&path, &target)?;
            }
        }
    }
    Ok(())
}

pub fn is_windows_reserved_name(segment: &str) -> bool {
    let stem = segment
        .split('.')
        .next()
        .unwrap_or("")
        .to_ascii_uppercase();
    matches!(
        stem.as_str(),
        "CON"
            | "PRN"
            | "AUX"
            | "NUL"
            | "COM1"
            | "COM2"
            | "COM3"
            | "COM4"
            | "COM5"
            | "COM6"
            | "COM7"
            | "COM8"
            | "COM9"
            | "LPT1"
            | "LPT2"
            | "LPT3"
            | "LPT4"
            | "LPT5"
            | "LPT6"
            | "LPT7"
            | "LPT8"
            | "LPT9"
    )
}

pub fn is_valid_zip(path: &Path) -> bool {
    File::open(path)
        .ok()
        .and_then(|f| zip::ZipArchive::new(f).ok())
        .is_some()
}

pub fn run_cmd<I, S>(program: &Path, args: I, cwd: Option<&Path>) -> ToolResult<()>
where
    I: IntoIterator<Item = S>,
    S: AsRef<OsStr>,
{
    let mut cmd = Command::new(program);
    cmd.args(args);
    if let Some(dir) = cwd {
        cmd.current_dir(dir);
    }
    let status = cmd
        .status()
        .map_err(|e| ToolError::msg(format!("Failed to launch {}: {e}", program.display())))?;
    if !status.success() {
        let code = status.code().unwrap_or(1);
        return Err(ToolError::msg(format!(
            "{} exited with status {code}",
            program.display()
        )));
    }
    Ok(())
}

pub fn run_java_tool(
    program: &Path,
    prefix: &[OsString],
    args: &[OsString],
    argfile: &Path,
    javac: bool,
) -> ToolResult<()> {
    let mut total_utf16_bytes = program.as_os_str().to_string_lossy().encode_utf16().count() * 2;
    for a in prefix.iter().chain(args.iter()) {
        total_utf16_bytes += a.to_string_lossy().encode_utf16().count() * 2 + 8;
    }
    if total_utf16_bytes < 60_000 {
        let mut all = Vec::with_capacity(prefix.len() + args.len());
        all.extend(prefix.iter().cloned());
        all.extend(args.iter().cloned());
        return run_cmd(program, all, None);
    }
    let mut lines = Vec::with_capacity(args.len());
    for a in args {
        let s = a.to_string_lossy().into_owned();
        if s.contains('\n') || s.contains('\r') {
            return Err(ToolError::msg("A Java tool argument contains a newline"));
        }
        if javac {
            lines.push(serde_json::to_string(&s)?);
        } else {
            lines.push(s);
        }
    }
    fs::write(argfile, format!("{}\n", lines.join("\n")))?;
    let mut all = Vec::with_capacity(prefix.len() + 1);
    all.extend(prefix.iter().cloned());
    let mut at = OsString::from("@");
    at.push(argfile.as_os_str());
    all.push(at);
    run_cmd(program, all, None)
}

pub fn replace_file_with_retry(src: &Path, dst: &Path) -> ToolResult<()> {
    if let Some(parent) = dst.parent() {
        fs::create_dir_all(parent)?;
    }
    for attempt in 0..10 {
        match fs::rename(src, dst) {
            Ok(()) => return Ok(()),
            Err(e) => {
                // On Windows rename over existing file can fail with AlreadyExists/PermissionDenied;
                // try removing dst first if it exists, then retry.
                if dst.exists() {
                    let _ = fs::remove_file(dst);
                    if fs::rename(src, dst).is_ok() {
                        return Ok(());
                    }
                }
                if attempt == 9 {
                    return Err(ToolError::msg(format!(
                        "Failed to publish {}: {e}",
                        dst.display()
                    )));
                }
                thread::sleep(Duration::from_millis(200));
            }
        }
    }
    Ok(())
}

/// Temporary directory with Windows retry cleanup so scanners/Gradle daemon locks
/// don't hide the build result.
pub struct ScratchDir {
    path: PathBuf,
}

impl ScratchDir {
    pub fn new(prefix: &str, parent: Option<&Path>) -> ToolResult<Self> {
        let mut builder = tempfile::Builder::new();
        builder.prefix(prefix);
        let dir = match parent {
            Some(p) => {
                fs::create_dir_all(p)?;
                builder.tempdir_in(p)?
            }
            None => builder.tempdir()?,
        };
        let path = resolve_path(&dir.keep());
        Ok(Self { path })
    }

    pub fn path(&self) -> &Path {
        &self.path
    }
}

impl Drop for ScratchDir {
    fn drop(&mut self) {
        if !self.path.exists() {
            return;
        }
        for attempt in 0..10 {
            match fs::remove_dir_all(&self.path) {
                Ok(()) => return,
                Err(error) => {
                    if attempt == 9 {
                        eprintln!("Cannot clean temporary files {}: {error}", self.path.display());
                        return;
                    }
                    thread::sleep(Duration::from_millis(200));
                }
            }
        }
    }
}

/// Collect AlGUI license and third_party notice files to write under `assets/...`.
pub fn collect_algui_notices(algui_root: &Path) -> ToolResult<Vec<(PathBuf, String)>> {
    let notices = algui_root.join("third_party").join("NOTICES.md");
    let text = fs::read_to_string(&notices)
        .map_err(|e| ToolError::msg(format!("{}: {e}", notices.display())))?;
    let link_re = Regex::new(r"\]\(([^)]+)\)").unwrap();
    let notices_parent = resolve_path(notices.parent().unwrap());
    let root_resolved = resolve_path(algui_root);
    let mut files = BTreeSet::new();
    files.insert(resolve_path(&algui_root.join("LICENSE")));
    files.insert(resolve_path(&notices));
    for cap in link_re.captures_iter(&text) {
        let link = &cap[1];
        if link.contains(':') {
            continue;
        }
        let path = resolve_path(&notices_parent.join(link));
        if !path.starts_with(&notices_parent) {
            return Err(ToolError::msg(format!("Invalid notice path: {link}")));
        }
        files.insert(path);
    }
    let mut out = Vec::with_capacity(files.len());
    for p in files {
        let rel = relative_posix(&p, &root_resolved)?;
        out.push((p, format!("assets/{rel}")));
    }
    Ok(out)
}

/// Download an HTTPS URL to a file using JDK 17's built-in HttpClient so the native
/// binaries stay 100% pure Rust without OpenSSL or external TLS dependencies.
pub fn download_https_via_java(url: &str, dest: &Path, timeout_secs: u64) -> ToolResult<()> {
    if !url.starts_with("https://") {
        return Err(ToolError::msg(format!("Refusing non-HTTPS download URL: {url}")));
    }
    let scratch = ScratchDir::new("oe-dl-", None)?;
    let helper = scratch.path().join("Download.java");
    let code = r#"import java.io.InputStream;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.time.Duration;

public final class Download {
    public static void main(String[] args) throws Exception {
        String url = args[0];
        Path out = Path.of(args[1]);
        long secs = Long.parseLong(args[2]);
        HttpClient client = HttpClient.newBuilder()
                .followRedirects(HttpClient.Redirect.NORMAL)
                .connectTimeout(Duration.ofSeconds(secs))
                .build();
        HttpRequest req = HttpRequest.newBuilder(URI.create(url))
                .timeout(Duration.ofSeconds(secs))
                .GET()
                .build();
        HttpResponse<InputStream> res = client.send(req, HttpResponse.BodyHandlers.ofInputStream());
        if (res.statusCode() < 200 || res.statusCode() >= 300) {
            throw new IllegalStateException("HTTP " + res.statusCode() + " for " + url);
        }
        try (InputStream in = res.body()) {
            Files.copy(in, out, StandardCopyOption.REPLACE_EXISTING);
        }
    }
}
"#;
    fs::write(&helper, code)?;
    let java = java_tool("java");
    let status = Command::new(&java)
        .arg("-Dfile.encoding=UTF-8")
        .arg(&helper)
        .arg(url)
        .arg(dest)
        .arg(timeout_secs.to_string())
        .stdout(Stdio::inherit())
        .stderr(Stdio::inherit())
        .status()
        .map_err(|e| ToolError::msg(format!("Failed to launch {} for download: {e}", java.display())))?;
    if !status.success() {
        return Err(ToolError::msg(format!("Failed to download {url}")));
    }
    Ok(())
}

pub fn write_zip_file_entry<W: Write + io::Seek>(
    zip: &mut zip::ZipWriter<W>,
    entry_name: &str,
    source: &Path,
    method: zip::CompressionMethod,
) -> ToolResult<()> {
    let opts = zip::write::SimpleFileOptions::default().compression_method(method);
    zip.start_file(entry_name, opts)?;
    let mut f = File::open(source)
        .map_err(|e| ToolError::msg(format!("{}: {e}", source.display())))?;
    io::copy(&mut f, zip)?;
    Ok(())
}

pub fn write_zip_bytes_entry<W: Write + io::Seek>(
    zip: &mut zip::ZipWriter<W>,
    entry_name: &str,
    data: &[u8],
    method: zip::CompressionMethod,
) -> ToolResult<()> {
    let opts = zip::write::SimpleFileOptions::default().compression_method(method);
    zip.start_file(entry_name, opts)?;
    zip.write_all(data)?;
    Ok(())
}
