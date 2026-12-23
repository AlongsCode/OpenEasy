use crate::edk_install::{resolve_java_edk_dir, verify_lock};
use crate::maven;
use crate::util::{
    classpath_sep, default_sdk_dir, download_https_via_java, home_dir, java_tool, relative_posix,
    resolve_path, run_cmd, sha256_file, walk_files_sorted, with_exe, write_zip_file_entry,
    ScratchDir, ToolError, ToolResult,
};
use std::collections::BTreeMap;
use std::env;
use std::ffi::OsString;
use std::fs::{self, File};
use std::io::Read;
use std::path::{Path, PathBuf};
use zip::{CompressionMethod, ZipArchive, ZipWriter};

const KOTLIN_STDLIB_REL: &str = "org/jetbrains/kotlin/kotlin-stdlib/2.2.21/kotlin-stdlib-2.2.21.jar";
const KOTLIN_STDLIB_SHA256: &str =
    "6558a3d233da56a20934b32159f9db5f86ed5816ef098f78a2c223dc6abb79dd";
const PROTO_VERSION: &str = "3.25.5";
const PROTOC_WIN_SHA256: &str = "b0a77918138b42de5692c94ad5c099c203cede89b1132acc614ddffc82672da9";
const PROTOLITE_SHA256: &str = "79a3ff51ac2a8b1be7fffa228483d64974f17f3effffd966b054d87179e45634";

fn oldest_android_jar(sdk: &Path) -> ToolResult<PathBuf> {
    let mut platforms = BTreeMap::new();
    if let Ok(entries) = fs::read_dir(sdk.join("platforms")) {
        for entry in entries.flatten() {
            let jar = entry.path().join("android.jar");
            if !jar.is_file() {
                continue;
            }
            if let Some(name) = entry.path().file_name().and_then(|n| n.to_str()) {
                if let Some(rest) = name.strip_prefix("android-") {
                    let level_str = rest.split('.').next().unwrap_or("");
                    if let Ok(level) = level_str.parse::<u32>() {
                        if level >= 28 {
                            platforms.insert(level, jar);
                        }
                    }
                }
            }
        }
    }
    platforms
        .into_iter()
        .next()
        .map(|(_, p)| p)
        .ok_or_else(|| ToolError::msg("Install an Android SDK platform >= 28 and pass --sdk <Android SDK>"))
}

fn default_kotlin_home() -> Option<PathBuf> {
    if let Some(v) = env::var_os("KOTLIN_HOME").filter(|s| !s.is_empty()) {
        return Some(PathBuf::from(v));
    }
    if let Some(pf) = env::var_os("ProgramFiles").filter(|s| !s.is_empty()) {
        let base = PathBuf::from(pf);
        for candidate_root in [base.join("JetBrains"), base.join("Android")] {
            if let Ok(entries) = fs::read_dir(candidate_root) {
                let mut dirs: Vec<PathBuf> = entries.flatten().map(|e| e.path()).collect();
                dirs.sort();
                dirs.reverse();
                for dir in dirs {
                    let kotlinc = dir.join("plugins").join("Kotlin").join("kotlinc");
                    if kotlinc.join("lib").join("kotlin-compiler.jar").is_file() {
                        return Some(kotlinc);
                    }
                }
            }
        }
    }
    None
}

fn default_edk_jar(base: &Path) -> PathBuf {
    let parent_jar = base.parent().unwrap_or(base).join("openeasy-edk.jar");
    if parent_jar.is_file() {
        return parent_jar;
    }
    let (here, installed) = resolve_java_edk_dir();
    if installed {
        here.join("openeasy-edk.jar")
    } else {
        here.join("out").join("openeasy-edk.jar")
    }
}

pub fn run_build_example(args: &[String]) -> ToolResult<()> {
    let mut dir: Option<PathBuf> = None;
    let mut edk: Option<PathBuf> = None;
    let mut sdk = default_sdk_dir();
    let mut kotlin_home = default_kotlin_home();
    let mut stdlib: Option<PathBuf> = None;
    let mut offline = false;
    let mut repositories = Vec::new();
    let mut cache: Option<PathBuf> = None;
    let mut protoc: Option<PathBuf> = None;

    let mut i = 0;
    while i < args.len() {
        let raw = &args[i];
        let (flag, inline_val) = if raw.starts_with("--") {
            match raw.split_once('=') {
                Some((k, v)) => (k, Some(v)),
                None => (raw.as_str(), None),
            }
        } else {
            (raw.as_str(), None)
        };
        let mut next_val = |name: &str| -> ToolResult<String> {
            if let Some(v) = inline_val {
                return Ok(v.to_string());
            }
            i += 1;
            args.get(i)
                .cloned()
                .ok_or_else(|| ToolError::msg(format!("Missing value for {name}")))
        };
        match flag {
            "--edk" => edk = Some(PathBuf::from(next_val(flag)?)),
            "--sdk" => sdk = PathBuf::from(next_val(flag)?),
            "--kotlin-home" => kotlin_home = Some(PathBuf::from(next_val(flag)?)),
            "--stdlib" => stdlib = Some(PathBuf::from(next_val(flag)?)),
            "--offline" => offline = true,
            "--repository" => repositories.push(next_val(flag)?),
            "--cache" => cache = Some(PathBuf::from(next_val(flag)?)),
            "--protoc" => protoc = Some(PathBuf::from(next_val(flag)?)),
            other if !other.starts_with('-') && dir.is_none() => dir = Some(PathBuf::from(other)),
            other => return Err(ToolError::msg(format!("Unknown build-example option: {other}"))),
        }
        i += 1;
    }

    let base = resolve_path(
        &dir.ok_or_else(|| ToolError::msg("Usage: easy_java_edk build-example <example_dir> [options]"))?,
    );
    let edk_jar = edk.unwrap_or_else(|| default_edk_jar(&base));
    if !edk_jar.is_file() {
        return Err(ToolError::msg(format!(
            "Missing openeasy-edk.jar: {}",
            edk_jar.display()
        )));
    }
    let android_jar = oldest_android_jar(&sdk)?;

    if base.join("gradle-src").join("proto").join("contact.proto").is_file() {
        build_proto_example(&base, &edk_jar, &android_jar, offline, protoc.as_deref())
    } else if base.join("maven.txt").is_file() {
        build_qr_example(&base, &edk_jar, &android_jar, offline, &repositories, cache.as_deref())
    } else if base.join("res").join("values").join("strings.xml").is_file() {
        build_memory_example(&base, &edk_jar, &android_jar, kotlin_home.as_deref(), stdlib.as_deref())
    } else {
        Err(ToolError::msg(format!(
            "Unrecognized Java EDK example directory: {}",
            base.display()
        )))
    }
}

fn build_memory_example(
    base: &Path,
    edk_jar: &Path,
    android_jar: &Path,
    kotlin_home: Option<&Path>,
    stdlib_override: Option<&Path>,
) -> ToolResult<()> {
    let home = kotlin_home
        .filter(|h| h.join("lib").join("kotlin-compiler.jar").is_file())
        .ok_or_else(|| ToolError::msg("Set KOTLIN_HOME or pass --kotlin-home <kotlinc>"))?;
    let out = base.join("out");
    let target_stdlib = out.join("deps").join("kotlin-stdlib.jar");
    let candidates: Vec<PathBuf> = if let Some(p) = stdlib_override {
        vec![p.to_path_buf()]
    } else {
        vec![
            target_stdlib.clone(),
            home.join("lib").join("kotlin-stdlib.jar"),
            home_dir().join(".m2").join("repository").join(KOTLIN_STDLIB_REL),
        ]
    };
    let stdlib = match candidates
        .into_iter()
        .find(|p| p.is_file() && sha256_file(p).ok().as_deref() == Some(KOTLIN_STDLIB_SHA256))
    {
        Some(p) => p,
        None => {
            if stdlib_override.is_some() {
                return Err(ToolError::msg(
                    "--stdlib must be the original Kotlin 2.2.21 runtime JAR from Maven Central",
                ));
            }
            println!("Downloading kotlin-stdlib 2.2.21 from Maven Central");
            fs::create_dir_all(target_stdlib.parent().unwrap())?;
            let url = format!("https://repo.maven.apache.org/maven2/{KOTLIN_STDLIB_REL}");
            download_https_via_java(&url, &target_stdlib, 30)?;
            if sha256_file(&target_stdlib)? != KOTLIN_STDLIB_SHA256 {
                let _ = fs::remove_file(&target_stdlib);
                return Err(ToolError::msg("Kotlin standard library SHA-256 mismatch"));
            }
            target_stdlib.clone()
        }
    };

    let cp = [
        edk_jar.to_string_lossy().into_owned(),
        android_jar.to_string_lossy().into_owned(),
        stdlib.to_string_lossy().into_owned(),
    ]
    .join(classpath_sep());
    fs::create_dir_all(&out)?;
    let temp = ScratchDir::new("oe-kt-", Some(&out))?;
    let classes = temp.path().join("classes");
    fs::create_dir_all(&classes)?;

    let mut kt_args: Vec<OsString> = vec![
        "-cp".into(),
        home.join("lib").join("kotlin-compiler.jar").into_os_string(),
        "org.jetbrains.kotlin.cli.jvm.K2JVMCompiler".into(),
        "-jvm-target".into(),
        "1.8".into(),
        "-language-version".into(),
        "2.2".into(),
        "-api-version".into(),
        "2.2".into(),
        "-no-stdlib".into(),
        "-no-reflect".into(),
        "-classpath".into(),
        cp.clone().into(),
        "-d".into(),
        classes.as_os_str().to_os_string(),
    ];
    for f in walk_files_sorted(&base.join("src"))? {
        if f.extension().and_then(|e| e.to_str()) == Some("kt") {
            kt_args.push(f.into_os_string());
        }
    }
    run_cmd(&java_tool("java"), kt_args, None)?;

    let javac_cp = format!("{cp}{}{}", classpath_sep(), classes.to_string_lossy());
    let mut javac_args: Vec<OsString> = vec![
        "-proc:none".into(),
        "-encoding".into(),
        "UTF-8".into(),
        "--release".into(),
        "8".into(),
        "-cp".into(),
        javac_cp.into(),
        "-d".into(),
        classes.as_os_str().to_os_string(),
    ];
    for f in walk_files_sorted(&base.join("src"))? {
        if f.extension().and_then(|e| e.to_str()) == Some("java") {
            javac_args.push(f.into_os_string());
        }
    }
    run_cmd(&java_tool("javac"), javac_args, None)?;

    let classes_jar = temp.path().join("classes.jar");
    {
        let mut jar = ZipWriter::new(File::create(&classes_jar)?);
        let classes_res = resolve_path(&classes);
        for f in walk_files_sorted(&classes_res)? {
            let rel = relative_posix(&f, &classes_res)?;
            write_zip_file_entry(&mut jar, &rel, &f, CompressionMethod::Deflated)?;
        }
        jar.finish()?;
    }
    {
        let mut aar = ZipWriter::new(File::create(out.join("android_memory.aar"))?);
        write_zip_file_entry(&mut aar, "classes.jar", &classes_jar, CompressionMethod::Deflated)?;
        write_zip_file_entry(
            &mut aar,
            "AndroidManifest.xml",
            &base.join("AndroidManifest.xml"),
            CompressionMethod::Deflated,
        )?;
        write_zip_file_entry(
            &mut aar,
            "res/values/strings.xml",
            &base.join("res").join("values").join("strings.xml"),
            CompressionMethod::Deflated,
        )?;
        aar.finish()?;
    }

    fs::create_dir_all(out.join("deps"))?;
    if resolve_path(&stdlib) != resolve_path(&target_stdlib) {
        fs::copy(&stdlib, &target_stdlib)?;
    }
    let notices = out.join("licenses").join("kotlin-stdlib");
    fs::create_dir_all(notices.join("third_party"))?;
    for name in [
        "LICENSE.txt",
        "NOTICE.txt",
        "COPYRIGHT.txt",
        "README.md",
        "third_party/gwt_license.txt",
        "third_party/guava_license.txt",
        "third_party/threetenbp_license.txt",
        "third_party/boost_LICENSE.txt",
    ] {
        fs::copy(home.join("license").join(name), notices.join(name))?;
    }
    Ok(())
}

fn build_qr_example(
    base: &Path,
    edk_jar: &Path,
    android_jar: &Path,
    offline: bool,
    repositories: &[String],
    cache: Option<&Path>,
) -> ToolResult<()> {
    let out = base.join("out");
    fs::create_dir_all(&out)?;
    let coords: Vec<String> = fs::read_to_string(base.join("maven.txt"))?
        .split_whitespace()
        .map(str::to_string)
        .collect();
    let (here, _) = resolve_java_edk_dir();
    let maven_dir = if base.parent().unwrap_or(base).join("maven").is_dir() {
        base.parent().unwrap_or(base).join("maven")
    } else {
        here.join("maven")
    };
    let deps = maven::resolve(&maven_dir, &coords, repositories, offline, cache)?;
    let mut pinned = BTreeMap::new();
    for (c, p) in &deps {
        pinned.insert(c.clone(), sha256_file(p)?);
    }
    verify_lock(&pinned, Some(&base.join("maven.lock.json")))?;

    let temp = ScratchDir::new("oe-qr-", Some(&out))?;
    let mut cp = vec![edk_jar.to_path_buf(), android_jar.to_path_buf()];
    for (i, (_, artifact)) in deps.iter().enumerate() {
        if artifact.extension().and_then(|e| e.to_str()) == Some("jar") {
            cp.push(artifact.clone());
        } else {
            let mut aar = ZipArchive::new(File::open(artifact)?)?;
            for idx in 0..aar.len() {
                let mut entry = aar.by_index(idx)?;
                let name = entry.name()?.into_owned();
                if name == "classes.jar" || (name.starts_with("libs/") && name.ends_with(".jar")) {
                    let jar = temp.path().join(format!("dep-{i}-{}.jar", cp.len()));
                    let mut buf = Vec::new();
                    entry.read_to_end(&mut buf)?;
                    fs::write(&jar, &buf)?;
                    cp.push(jar);
                }
            }
        }
    }

    let classes = temp.path().join("classes");
    fs::create_dir_all(&classes)?;
    let cp_str = cp
        .iter()
        .map(|p| p.to_string_lossy().into_owned())
        .collect::<Vec<_>>()
        .join(classpath_sep());
    let mut javac_args: Vec<OsString> = vec![
        "-proc:none".into(),
        "-encoding".into(),
        "UTF-8".into(),
        "--release".into(),
        "8".into(),
        "-cp".into(),
        cp_str.into(),
        "-d".into(),
        classes.as_os_str().to_os_string(),
    ];
    for f in walk_files_sorted(&base.join("src"))? {
        if f.extension().and_then(|e| e.to_str()) == Some("java") {
            javac_args.push(f.into_os_string());
        }
    }
    run_cmd(&java_tool("javac"), javac_args, None)?;

    let classes_jar = temp.path().join("classes.jar");
    {
        let mut jar = ZipWriter::new(File::create(&classes_jar)?);
        let classes_res = resolve_path(&classes);
        for f in walk_files_sorted(&classes_res)? {
            if f.extension().and_then(|e| e.to_str()) == Some("class") {
                let rel = relative_posix(&f, &classes_res)?;
                write_zip_file_entry(&mut jar, &rel, &f, CompressionMethod::Deflated)?;
            }
        }
        jar.finish()?;
    }
    {
        let mut aar = ZipWriter::new(File::create(out.join("android_qr.aar"))?);
        write_zip_file_entry(&mut aar, "classes.jar", &classes_jar, CompressionMethod::Deflated)?;
        write_zip_file_entry(
            &mut aar,
            "AndroidManifest.xml",
            &base.join("AndroidManifest.xml"),
            CompressionMethod::Deflated,
        )?;
        aar.finish()?;
    }
    Ok(())
}

fn fetch_proto_tool(out: &Path, artifact: &str, suffix: &str, checksum: &str, offline: bool) -> ToolResult<PathBuf> {
    let name = format!("{artifact}-{PROTO_VERSION}{suffix}");
    let cache = out.join(&name);
    if !cache.is_file() {
        if offline {
            return Err(ToolError::msg(format!(
                "Missing {} in offline mode",
                cache.display()
            )));
        }
        let url = format!(
            "https://repo.maven.apache.org/maven2/com/google/protobuf/{artifact}/{PROTO_VERSION}/{name}"
        );
        download_https_via_java(&url, &cache, 60)?;
    }
    if sha256_file(&cache)? != checksum {
        let _ = fs::remove_file(&cache);
        return Err(ToolError::msg(format!("Unexpected SHA-256 for {name}")));
    }
    Ok(cache)
}

fn build_proto_example(
    base: &Path,
    edk_jar: &Path,
    android_jar: &Path,
    offline: bool,
    protoc_override: Option<&Path>,
) -> ToolResult<()> {
    if protoc_override.is_none() && !cfg!(windows) {
        return Err(ToolError::msg("Pass --protoc <path to protoc 25.5>"));
    }
    let out = base.join("out");
    fs::create_dir_all(&out)?;
    let protoc = match protoc_override {
        Some(p) => resolve_path(p),
        None => fetch_proto_tool(&out, "protoc", "-windows-x86_64.exe", PROTOC_WIN_SHA256, offline)?,
    };
    let lite = fetch_proto_tool(&out, "protobuf-javalite", ".jar", PROTOLITE_SHA256, offline)?;

    let temp = ScratchDir::new("oe-proto-", Some(&out))?;
    let java_out = format!("--java_out=lite:{}", temp.path().display());
    let proto_dir = base.join("gradle-src").join("proto");
    run_cmd(
        &protoc,
        ["--proto_path=.", &java_out, "contact.proto"],
        Some(&proto_dir),
    )?;

    let classes = temp.path().join("classes");
    fs::create_dir_all(&classes)?;
    let cp = [
        edk_jar.to_string_lossy().into_owned(),
        android_jar.to_string_lossy().into_owned(),
        lite.to_string_lossy().into_owned(),
    ]
    .join(classpath_sep());
    let mut javac_args: Vec<OsString> = vec![
        "-proc:none".into(),
        "-encoding".into(),
        "UTF-8".into(),
        "--release".into(),
        "8".into(),
        "-cp".into(),
        cp.into(),
        "-d".into(),
        classes.as_os_str().to_os_string(),
    ];
    for f in walk_files_sorted(temp.path())? {
        if f.extension().and_then(|e| e.to_str()) == Some("java") {
            javac_args.push(f.into_os_string());
        }
    }
    for f in walk_files_sorted(&base.join("src"))? {
        if f.extension().and_then(|e| e.to_str()) == Some("java") {
            javac_args.push(f.into_os_string());
        }
    }
    let javac = with_exe(
        java_tool("javac").parent().unwrap_or(Path::new("")),
        "javac",
    );
    let _ = javac;
    run_cmd(&java_tool("javac"), javac_args, None)?;

    let entry = "org/alongscode/example/ContactCardStore.class";
    let mut jar = ZipWriter::new(File::create(out.join("android_proto.jar"))?);
    write_zip_file_entry(&mut jar, entry, &classes.join(entry), CompressionMethod::Deflated)?;
    jar.finish()?;
    Ok(())
}
