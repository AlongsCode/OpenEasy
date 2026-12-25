use crate::aar::{parse_placeholder, read_manifest, AndroidArchives};
use crate::adb;
use crate::gradle;
use crate::signing::{self, Passwords};
use crate::java_libs::JavaLibraries;
use crate::project::{launcher_icon, load_settings, PackageOptions};
use crate::util::{
    classpath_sep, collect_algui_notices, default_sdk_dir, java_tool, native_abi,
    newest_version_dir, relative_posix, replace_file_with_retry, resolve_path, run_cmd,
    run_java_tool, walk_files_sorted, with_exe, write_zip_file_entry, ScratchDir, ToolError,
    ToolResult,
};
use crate::xml::XmlElement;
use regex::Regex;
use std::collections::BTreeSet;
use std::env;
use std::ffi::OsString;
use std::fs;
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::process::Command;
use zip::{CompressionMethod, ZipWriter};

const ACTIVITY: &str = "org.alongscode.openeasy.MainActivity";

fn default_toolchain_root() -> PathBuf {
    if let Ok(exe) = env::current_exe() {
        let exe = resolve_path(&exe);
        if let Some(parent) = exe.parent() {
            if parent.file_name().and_then(|n| n.to_str()) == Some("tools") {
                if let Some(root) = parent.parent() {
                    return root.to_path_buf();
                }
            }
            // During development: tools/easy_android/target/... -> repo/bin
            for ancestor in exe.ancestors() {
                if ancestor.join("bin").join("easycl").is_dir() {
                    return ancestor.join("bin");
                }
            }
        }
    }
    PathBuf::from(".")
}

fn resolve_host_dir(toolchain: &Path) -> PathBuf {
    let installed = toolchain.join("tools").join("android-host");
    if installed.is_dir() {
        return installed;
    }
    toolchain
        .parent()
        .unwrap_or(toolchain)
        .join("ide_algui")
        .join("algui")
        .join("examples")
        .join("mobile")
        .join("android")
}

fn resolve_algui_licenses_root(toolchain: &Path) -> PathBuf {
    let installed = toolchain.join("licenses").join("AlGUI");
    if installed.is_dir() {
        return installed;
    }
    toolchain
        .parent()
        .unwrap_or(toolchain)
        .join("ide_algui")
        .join("algui")
}

fn find_ndk(root: &Path, sdk: &Path) -> ToolResult<PathBuf> {
    for key in ["ANDROID_NDK_HOME", "ANDROID_NDK_ROOT"] {
        if let Some(v) = env::var_os(key).filter(|s| !s.is_empty()) {
            return Ok(resolve_path(&PathBuf::from(v)));
        }
    }
    let bundled = root.join("tools").join("android-ndk");
    if bundled.is_dir() {
        return Ok(resolve_path(&bundled));
    }
    let sdk_ndk = sdk.join("ndk");
    if sdk_ndk.is_dir() {
        let has_side_by_side = fs::read_dir(&sdk_ndk)
            .ok()
            .into_iter()
            .flatten()
            .flatten()
            .any(|e| e.path().join("source.properties").is_file());
        if has_side_by_side {
            return newest_version_dir(&sdk_ndk, "");
        }
    }
    let hint = root.join("tools").join("android-ndk.path");
    if hint.is_file() {
        let text = fs::read_to_string(&hint)?;
        let rel = text.strip_prefix('\u{feff}').unwrap_or(&text).trim();
        return Ok(resolve_path(&hint.parent().unwrap().join(rel)));
    }
    Err(ToolError::msg(
        "Install NDK (Side by side) in Android SDK Manager or set ANDROID_NDK_HOME.",
    ))
}

fn find_llvm_strip(ndk: &Path) -> Option<PathBuf> {
    let prebuilt = ndk.join("toolchains").join("llvm").join("prebuilt");
    let entries = fs::read_dir(&prebuilt).ok()?;
    for entry in entries.flatten() {
        let cand = with_exe(&entry.path().join("bin"), "llvm-strip");
        if cand.is_file() {
            return Some(cand);
        }
    }
    None
}

fn check_stop(opts: &PackageOptions) -> ToolResult<()> {
    if opts.adb_stop_file.as_deref().is_some_and(Path::exists) {
        return Err(ToolError::ExitCode(0));
    }
    Ok(())
}

fn host_manifest(
    opts: &PackageOptions,
    host_dir: &Path,
    work: &Path,
    libraries: &JavaLibraries,
    abi: &str,
    java: &Path,
) -> ToolResult<(AndroidArchives, PathBuf)> {
    let mut xml = read_manifest(&host_dir.join("AndroidManifest.xml"))?;
    xml.set_attr("package", opts.app_id.as_deref().unwrap_or(""));
    xml.set_attr(
        "android:versionCode",
        opts.version_code.unwrap_or(1).to_string(),
    );
    xml.set_attr(
        "android:versionName",
        opts.version_name.as_deref().unwrap_or("1.0"),
    );

    let declared: BTreeSet<String> = xml
        .find_children("uses-permission")
        .into_iter()
        .filter_map(|n| n.get_attr("android:name").map(str::to_string))
        .collect();
    let mut to_insert: Vec<&str> = libraries
        .permissions
        .union(&opts.permissions)
        .map(String::as_str)
        .filter(|p| !declared.contains(*p))
        .collect();
    to_insert.sort();
    // Insert in reverse at index 0 to match Python insert(0, ...) in sorted order or preserve clean order.
    for permission in &to_insert {
        println!("Android permission: {permission}");
        let _ = io::stdout().flush();
        let mut el = XmlElement::new("uses-permission");
        el.set_attr("android:name", *permission);
        xml.insert_child(0, el);
    }

    let mut archives = AndroidArchives::load(&libraries.aars, abi)?;
    {
        let application = xml
            .find_child_mut("application")
            .ok_or_else(|| ToolError::msg("Host AndroidManifest.xml missing application"))?;
        application.set_attr("android:label", opts.label.as_deref().unwrap_or("OpenEasy"));
        if opts.adb_debug {
            application.set_attr("android:debuggable", "true");
        }
        if let Some(activity) = application.find_child_mut("activity") {
            activity.set_attr("android:name", ACTIVITY);
            activity.set_attr("android:configChanges", "orientation|screenSize|keyboardHidden");
        }
        if let Some(icon) = &opts.icon {
            let parent = work.join("icons");
            launcher_icon(icon, &parent.join("res"), application)?;
            if opts.backend.as_deref() == Some("light") {
                let mut res_files = Vec::new();
                for p in walk_files_sorted(&parent)? {
                    if p.file_stem().and_then(|s| s.to_str()) == Some("oe_launcher") {
                        res_files.push(relative_posix(&p, &parent)?);
                    }
                }
                archives.resources.push((parent, res_files));
            }
        }
    }

    let manifest = archives.merge_manifest(
        &xml,
        work,
        &opts.toolchain,
        java,
        &opts.manifest_overlay,
        &opts.manifest_placeholder,
    )?;
    Ok((archives, manifest))
}

#[allow(clippy::too_many_arguments)]
fn build_light(
    work: &Path,
    libraries: &mut JavaLibraries,
    archives: &AndroidArchives,
    manifest: &Path,
    app: &Path,
    abi: &str,
    java: &Path,
    javac: &Path,
    tools: &Path,
    raw: &Path,
    android_jar: &Path,
    algui_root: &Path,
    payload: &[u8],
) -> ToolResult<()> {
    let aapt2 = with_exe(tools, "aapt2");
    let manifest_name = manifest
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("AndroidManifest.xml");
    let raw_name = raw
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("raw.apk");
    let mut link_args: Vec<OsString> = vec![
        "link".into(),
        "-I".into(),
        android_jar.as_os_str().to_os_string(),
        "--manifest".into(),
        manifest_name.into(),
        "-o".into(),
        raw_name.into(),
    ];
    for opt in archives.link_options(&aapt2, work)? {
        link_args.push(opt.into());
    }
    run_cmd(&aapt2, &link_args, Some(work))?;

    for f in walk_files_sorted(&work.join("generated"))? {
        if f.file_name().and_then(|n| n.to_str()) == Some("R.java") {
            libraries.sources.push(f);
        }
    }

    let classes = work.join("classes");
    let dex = work.join("dex");
    fs::create_dir_all(&classes)?;
    fs::create_dir_all(&dex)?;

    let mut cp_parts = vec![android_jar.to_string_lossy().into_owned()];
    for j in &libraries.jars {
        cp_parts.push(j.to_string_lossy().into_owned());
    }
    let classpath = cp_parts.join(classpath_sep());

    let mut javac_args: Vec<OsString> = vec![
        "--release".into(),
        "8".into(),
        "-proc:none".into(),
        "-processorpath".into(),
        classes.as_os_str().to_os_string(),
        "-encoding".into(),
        "UTF-8".into(),
        "-classpath".into(),
        classpath.into(),
        "-d".into(),
        classes.as_os_str().to_os_string(),
        "-h".into(),
        work.as_os_str().to_os_string(),
        work.join("MainActivity.java").into_os_string(),
    ];
    for s in &libraries.sources {
        javac_args.push(s.as_os_str().to_os_string());
    }
    run_java_tool(
        javac,
        &[OsString::from("-J-Dfile.encoding=UTF-8")],
        &javac_args,
        &work.join("javac.args"),
        true,
    )?;

    let header_path = fs::read_dir(work)?
        .flatten()
        .map(|e| e.path())
        .find(|p| {
            p.file_name()
                .and_then(|n| n.to_str())
                .is_some_and(|n| n.ends_with("MainActivity.h"))
        })
        .ok_or_else(|| ToolError::msg("Missing generated MainActivity JNI header"))?;
    let header_text = fs::read_to_string(&header_path)?;
    let sym_re = Regex::new(r"Java_\w+").unwrap();
    for m in sym_re.find_iter(&header_text) {
        let mut needle = m.as_str().as_bytes().to_vec();
        needle.push(0);
        if !payload.windows(needle.len()).any(|w| w == needle.as_slice()) {
            return Err(ToolError::msg(format!(
                "The application is missing JNI export {}",
                m.as_str()
            )));
        }
    }

    let mut d8_args: Vec<OsString> = vec![
        "--debug".into(),
        "--min-api".into(),
        "28".into(),
        "--lib".into(),
        android_jar.as_os_str().to_os_string(),
        "--output".into(),
        dex.as_os_str().to_os_string(),
    ];
    for c in walk_files_sorted(&classes)? {
        if c.extension().and_then(|e| e.to_str()) == Some("class") {
            d8_args.push(c.into_os_string());
        }
    }
    for j in &libraries.jars {
        d8_args.push(j.as_os_str().to_os_string());
    }
    let d8_jar = tools.join("lib").join("d8.jar");
    run_java_tool(
        java,
        &[
            OsString::from("-cp"),
            d8_jar.into_os_string(),
            OsString::from("com.android.tools.r8.D8"),
        ],
        &d8_args,
        &work.join("d8.args"),
        false,
    )?;

    let assembled = work.join("assembled.apk");
    {
        let mut src_apk = zip::ZipArchive::new(fs::File::open(raw)?)?;
        let mut apk = ZipWriter::new(fs::File::create(&assembled)?);
        for idx in 0..src_apk.len() {
            let entry = src_apk.by_index_raw(idx)?;
            apk.raw_copy_file(entry)?;
        }
        for f in walk_files_sorted(&dex)? {
            if let Some(name) = f.file_name().and_then(|n| n.to_str()) {
                if name.starts_with("classes") && name.ends_with(".dex") {
                    write_zip_file_entry(&mut apk, name, &f, CompressionMethod::Deflated)?;
                }
            }
        }
        for (path, asset) in &libraries.notices {
            write_zip_file_entry(&mut apk, asset, path, CompressionMethod::Deflated)?;
        }
        for (path, asset) in collect_algui_notices(algui_root)? {
            write_zip_file_entry(&mut apk, &asset, &path, CompressionMethod::Deflated)?;
        }
        write_zip_file_entry(
            &mut apk,
            &format!("lib/{abi}/libeasy_app.so"),
            app,
            CompressionMethod::Stored,
        )?;
        archives.write_entries(&mut apk)?;
        apk.finish()?;
    }
    replace_file_with_retry(&assembled, raw)?;
    Ok(())
}

fn package(opts: &mut PackageOptions, work: &Path, passwords: &Passwords) -> ToolResult<String> {
    if opts.icon.is_none() {
        let icon = work.join("default-launcher.png");
        fs::write(&icon, include_bytes!("../../../branding/mark.png"))?;
        opts.icon = Some(icon);
    }
    let sdk = opts.sdk.clone();
    let tools = newest_version_dir(&sdk.join("build-tools"), "")?;
    let java = java_tool("java");
    let javac = java_tool("javac");
    check_stop(opts)?;

    let app = if let Some(project) = &opts.project {
        let abi = opts
            .abi
            .as_deref()
            .ok_or_else(|| ToolError::msg("A project needs --abi x86_64, --abi arm64-v8a or --abi armeabi-v7a"))?;
        let ndk = find_ndk(&opts.toolchain, &sdk)?;
        let out_so = work.join("libeasy_app.so");
        let arch = match abi {
            "x86_64" => "--android-x64",
            "armeabi-v7a" => "--android-armv7a",
            _ => "--android-arm64",
        };
        let easycl = with_exe(&opts.toolchain.join("easycl"), "easycl");
        let mut cmd = Command::new(&easycl);
        cmd.arg("compile")
            .arg(project)
            .arg("--static")
            .arg(arch)
            .arg("--toolchain")
            .arg(&opts.toolchain);
        if let Some(origin) = &opts.source_origin {
            cmd.arg("--source-origin").arg(origin);
        }
        if opts.source_debug.is_some() {
            cmd.arg("--source-debug")
                .arg(opts.debug_token.as_deref().unwrap_or(""));
        }
        cmd.arg("-o")
            .arg(&out_so)
            .env("ANDROID_NDK_HOME", &ndk);
        let status = cmd
            .status()
            .map_err(|e| ToolError::msg(format!("Failed to launch {}: {e}", easycl.display())))?;
        if !status.success() {
            return Err(ToolError::msg(format!(
                "{} exited with status {}",
                easycl.display(),
                status.code().unwrap_or(1)
            )));
        }
        if let Some(strip) = find_llvm_strip(&ndk) {
            run_cmd(&strip, [OsString::from("--strip-debug"), out_so.as_os_str().to_os_string()], None)?;
        }
        out_so
    } else {
        opts.lib
            .clone()
            .ok_or_else(|| ToolError::msg("Expected --project or --lib"))?
    };

    let abi = native_abi(&app)?;
    if let Some(expected) = opts.abi.as_deref() {
        if abi != expected {
            return Err(ToolError::msg(format!("Expected {expected}, found {abi}")));
        }
    }
    let payload = fs::read(&app)?;
    let raw = work.join("raw.apk");
    let aligned = work.join("aligned.apk");
    let signed = work.join("signed.apk");
    check_stop(opts)?;

    let mut libraries = JavaLibraries::load(&opts.toolchain, &payload)?;
    let needs_gradle = !libraries.gradle_scripts.is_empty()
        || opts.gradle_script.is_some()
        || !opts.gradle_file.is_empty();
    if opts.backend.as_deref() == Some("auto") {
        opts.backend = Some(if needs_gradle { "gradle" } else { "light" }.to_string());
    }
    if opts.backend.as_deref() == Some("light") && needs_gradle {
        return Err(ToolError::msg(
            "This project uses a Gradle plugin or SDK file. Choose --backend gradle or auto.",
        ));
    }
    println!(
        "[Android] {} | {abi} | {}",
        opts.backend.as_deref().unwrap_or("light"),
        opts.app_id.as_deref().unwrap_or("")
    );
    let _ = io::stdout().flush();

    if let Some(api) = opts.compile_sdk {
        if !sdk
            .join("platforms")
            .join(format!("android-{api}"))
            .join("android.jar")
            .is_file()
        {
            return Err(ToolError::msg(format!("Missing Android SDK Platform {api}")));
        }
    }

    let host_dir = resolve_host_dir(&opts.toolchain);
    let algui_root = resolve_algui_licenses_root(&opts.toolchain);
    let (archives, manifest) = host_manifest(opts, &host_dir, work, &libraries, abi, &java)?;

    let mut source = fs::read_to_string(host_dir.join("MainActivity.java"))?;
    source = source.replace("org.alongscode.algui.demo", "org.alongscode.openeasy");
    source = source.replace("\"algui_demo\"", "\"easy_app\"");
    let patched = libraries.patch_activity(&source)?;
    fs::write(work.join("MainActivity.java"), &patched)?;

    if opts.backend.as_deref() == Some("gradle") {
        let native_re = Regex::new(r"private static native \S+ (\w+)\(").unwrap();
        let prefix = format!("Java_{}_", ACTIVITY.replace('.', "_"));
        for cap in native_re.captures_iter(&source) {
            let symbol = format!("{prefix}{}", &cap[1]);
            let mut needle = symbol.as_bytes().to_vec();
            needle.push(0);
            if !payload.windows(needle.len()).any(|w| w == needle.as_slice()) {
                return Err(ToolError::msg(format!(
                    "The application is missing JNI export {symbol}"
                )));
            }
        }
        let gradle_parent = env::var_os("EASY_GRADLE_TEMP")
            .filter(|v| !v.is_empty())
            .map(PathBuf::from);
        let stage = ScratchDir::new("oe-gradle-", gradle_parent.as_deref())?;
        gradle::build(
            opts,
            work,
            &libraries,
            &archives,
            &manifest,
            &app,
            abi,
            &java,
            &tools,
            &raw,
            &algui_root,
            stage.path(),
        )?;
    } else {
        let platform_dir = match opts.compile_sdk {
            Some(api) => sdk.join("platforms").join(format!("android-{api}")),
            None => newest_version_dir(&sdk.join("platforms"), "android-")?,
        };
        build_light(
            work,
            &mut libraries,
            &archives,
            &manifest,
            &app,
            abi,
            &java,
            &javac,
            &tools,
            &raw,
            &platform_dir.join("android.jar"),
            &algui_root,
            &payload,
        )?;
    }

    check_stop(opts)?;
    let zipalign = with_exe(&tools, "zipalign");
    run_cmd(
        &zipalign,
        [
            OsString::from("-P"),
            OsString::from("16"),
            OsString::from("4"),
            raw.as_os_str().to_os_string(),
            aligned.as_os_str().to_os_string(),
        ],
        None,
    )?;

    if opts.signing.is_release() {
        // Reject debuggable builds even when introduced by a manifest overlay or a Gradle plugin.
        let dump = Command::new(with_exe(&tools, "aapt2"))
            .args(["dump", "badging"]).arg(&aligned).output()?;
        if !dump.status.success() || String::from_utf8_lossy(&dump.stdout)
            .lines().any(|line| line.starts_with("application-debuggable")) {
            return Err(ToolError::msg("无法确认 APK 已关闭调试，已停止发布签名"));
        }
    }
    signing::sign(&opts.signing, passwords, opts.debug_key.as_deref(), &tools, &aligned, &signed)?;
    run_cmd(
        &zipalign,
        [
            OsString::from("-c"),
            OsString::from("-P"),
            OsString::from("16"),
            OsString::from("4"),
            signed.as_os_str().to_os_string(),
        ],
        None,
    )?;

    let output = opts.output.as_ref().unwrap();
    replace_file_with_retry(&signed, output)?;
    let mode = if opts.signing.is_release() { "release" } else { "debug" };
    println!("{} ({abi}, {mode})", output.display());
    Ok(abi.to_string())
}

fn print_usage() {
    println!(
        "OpenEasy Android 打包与 ADB 调试工具 (easy_android)\n\
用法:\n  easy_android --project <工程.e> --abi <arm64-v8a|armeabi-v7a|x86_64> -o <输出.apk> [选项]\n\
  easy_android --lib <libeasy_app.so> -o <输出.apk> [选项]\n\
  easy_android --list-devices [--sdk <Android SDK>]\n\
  easy_android --adb-stop --app-id <包名> [--device <序列号>] [--sdk <Android SDK>]\n\
  easy_android --generate-keystore <path.jks|path.p12> --key-alias <alias>\n\
  --release [--keystore <path> --key-alias <alias>] | --debug-sign\n\
  --permission <android.permission.NAME> (repeatable)\n\
  发布密码通过 EASY_ANDROID_STORE_PASSWORD 与 EASY_ANDROID_KEY_PASSWORD（可选）提供"
    );
}

fn parse_args(args: &[String]) -> ToolResult<PackageOptions> {
    let mut opts = PackageOptions {
        lib: None,
        project: None,
        list_devices: false,
        adb_stop: false,
        abi: None,
        toolchain: default_toolchain_root(),
        source_origin: None,
        app_id: None,
        label: None,
        default_label: None,
        default_app_id: None,
        icon: None,
        version_code: None,
        version_name: None,
        compile_sdk: None,
        android_config: None,
        backend: None,
        offline: false,
        gradle_script: None,
        gradle_file: Vec::new(),
        adb_debug: false,
        source_debug: None,
        debug_token: None,
        debug_port: None,
        adb_stop_file: None,
        manifest_overlay: Vec::new(),
        manifest_placeholder: Vec::new(),
        device: None,
        sdk: default_sdk_dir(),
        permissions: BTreeSet::new(),
        signing: signing::Signing::default(),
        debug_key: env::var_os("EASY_ANDROID_DEBUG_KEY")
            .filter(|v| !v.is_empty())
            .map(PathBuf::from),
        output: None,
        project_dir: PathBuf::from("."),
    };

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

        let mut next_val = |flag_name: &str| -> ToolResult<String> {
            if let Some(v) = inline_val {
                return Ok(v.to_string());
            }
            i += 1;
            args.get(i)
                .cloned()
                .ok_or_else(|| ToolError::msg(format!("Missing value for {flag_name}")))
        };

        match flag {
            "-h" | "--help" => {
                print_usage();
                return Err(ToolError::ExitCode(0));
            }
            "--lib" => opts.lib = Some(PathBuf::from(next_val(flag)?)),
            "--project" => opts.project = Some(PathBuf::from(next_val(flag)?)),
            "--list-devices" => opts.list_devices = true,
            "--adb-stop" => opts.adb_stop = true,
            "--abi" => {
                let v = next_val(flag)?;
                if !matches!(v.as_str(), "arm64-v8a" | "armeabi-v7a" | "x86_64") {
                    return Err(ToolError::msg(format!("Invalid --abi {v}: expected arm64-v8a, armeabi-v7a or x86_64")));
                }
                opts.abi = Some(v);
            }
            "--toolchain" => opts.toolchain = PathBuf::from(next_val(flag)?),
            "--source-origin" => opts.source_origin = Some(PathBuf::from(next_val(flag)?)),
            "--app-id" => opts.app_id = Some(next_val(flag)?),
            "--label" => opts.label = Some(next_val(flag)?),
            "--default-label" => opts.default_label = Some(next_val(flag)?),
            "--default-app-id" => opts.default_app_id = Some(next_val(flag)?),
            "--icon" => opts.icon = Some(PathBuf::from(next_val(flag)?)),
            "--version-code" => {
                let s = next_val(flag)?;
                opts.version_code = Some(
                    s.parse::<i64>()
                        .map_err(|_| ToolError::msg(format!("Invalid --version-code: {s}")))?,
                );
            }
            "--version-name" => opts.version_name = Some(next_val(flag)?),
            "--compile-sdk" => {
                let s = next_val(flag)?;
                opts.compile_sdk = Some(
                    s.parse::<i64>()
                        .map_err(|_| ToolError::msg(format!("Invalid --compile-sdk: {s}")))?,
                );
            }
            "--android-config" => opts.android_config = Some(PathBuf::from(next_val(flag)?)),
            "--backend" => {
                let v = next_val(flag)?;
                if !matches!(v.as_str(), "auto" | "light" | "gradle") {
                    return Err(ToolError::msg("Android backend must be auto, light or gradle"));
                }
                opts.backend = Some(v);
            }
            "--offline" => opts.offline = true,
            "--gradle-script" => opts.gradle_script = Some(PathBuf::from(next_val(flag)?)),
            "--gradle-file" => opts.gradle_file.push(PathBuf::from(next_val(flag)?)),
            "--adb-debug" => opts.adb_debug = true,
            "--source-debug" => {
                let s = next_val(flag)?;
                opts.source_debug = Some(
                    s.parse::<u16>()
                        .map_err(|_| ToolError::msg(format!("Invalid --source-debug: {s}")))?,
                );
            }
            "--debug-token" => opts.debug_token = Some(next_val(flag)?),
            "--debug-port" => {
                let s = next_val(flag)?;
                opts.debug_port = Some(
                    s.parse::<u16>()
                        .map_err(|_| ToolError::msg(format!("Invalid --debug-port: {s}")))?,
                );
            }
            "--adb-stop-file" => opts.adb_stop_file = Some(PathBuf::from(next_val(flag)?)),
            "--manifest-overlay" => opts.manifest_overlay.push(PathBuf::from(next_val(flag)?)),
            "--manifest-placeholder" => {
                let s = next_val(flag)?;
                opts.manifest_placeholder.push(parse_placeholder(&s)?);
            }
            "--device" => opts.device = Some(next_val(flag)?),
            "--sdk" => opts.sdk = PathBuf::from(next_val(flag)?),
            "--generate-keystore" | "--keystore" => {
                if opts.signing.keystore.is_some() {
                    return Err(ToolError::msg("只能指定一个密钥库或新建路径"));
                }
                opts.signing.generate = flag == "--generate-keystore";
                opts.signing.keystore = Some(PathBuf::from(next_val(flag)?));
            }
            "--key-alias" => opts.signing.alias = Some(next_val(flag)?),
            "--signing-stdin" => opts.signing.stdin = true,
            "--release" | "--debug-sign" => {
                if opts.signing.release.replace(flag == "--release").is_some() {
                    return Err(ToolError::msg("请只选一种签名方式"));
                }
            }
            "--permission" => { opts.permissions.insert(next_val(flag)?); }
            "--debug-key" => opts.debug_key = Some(PathBuf::from(next_val(flag)?)),
            "-o" | "--output" => opts.output = Some(PathBuf::from(next_val(flag)?)),
            other => {
                return Err(ToolError::msg(format!("Unknown argument: {other}")));
            }
        }
        i += 1;
    }

    let mode_count = usize::from(opts.lib.is_some())
        + usize::from(opts.project.is_some())
        + usize::from(opts.list_devices)
        + usize::from(opts.adb_stop)
        + usize::from(opts.signing.generate);
    if mode_count != 1 {
        return Err(ToolError::msg(
            "Specify exactly one of --project, --lib, --generate-keystore, --list-devices, or --adb-stop",
        ));
    }

    if opts.signing.keystore.is_some() || opts.signing.alias.is_some() {
        if opts.signing.release == Some(false) {
            return Err(ToolError::msg("不能同时指定调试签名和发布密钥库"));
        }
        opts.signing.release = Some(true);
    }
    opts.sdk = resolve_path(&opts.sdk);
    opts.toolchain = resolve_path(&opts.toolchain);
    Ok(opts)
}

pub fn run_cli(args: &[String], env_passwords: ToolResult<Passwords>) -> ToolResult<()> {
    let mut opts = parse_args(args)?;
    let read_passwords = |stdin| if stdin { Passwords::read(true) } else { env_passwords };
    if opts.signing.generate {
        return opts.signing.generate_key(&read_passwords(opts.signing.stdin)?);
    }
    if opts.list_devices {
        return adb::print_devices(&opts.sdk);
    }
    if opts.adb_stop {
        return adb::stop(&opts.sdk, opts.app_id.as_deref(), opts.device.as_deref());
    }
    if let Some(p) = opts.debug_port {
        if !opts.adb_debug || p == 0 {
            return Err(ToolError::msg(
                "--debug-port requires --adb-debug and a port in 1..65535",
            ));
        }
    }
    if opts.source_debug.is_some() || opts.debug_token.is_some() {
        let tok_re = Regex::new(r"^[0-9a-f]{32}$").unwrap();
        let ok = opts.project.is_some()
            && opts.adb_debug
            && opts.source_debug.unwrap_or(0) >= 1
            && tok_re.is_match(opts.debug_token.as_deref().unwrap_or(""));
        if !ok {
            return Err(ToolError::msg(
                "Source debugging requires a project, --adb-debug and a valid IDE session",
            ));
        }
    }
    let output_path = opts
        .output
        .as_ref()
        .filter(|p| {
            p.extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("apk"))
        })
        .ok_or_else(|| ToolError::msg("Expected an APK output path"))?
        .clone();
    if let Some(parent) = output_path.parent() {
        fs::create_dir_all(parent)?;
    }

    load_settings(&mut opts).map_err(|e| ToolError::msg(format!("Android: {e}")))?;
    let passwords = if opts.signing.is_release() {
        read_passwords(opts.signing.stdin)?
    } else {
        Passwords::debug()
    };
    let work_parent = resolve_path(&output_path)
        .parent()
        .map(Path::to_path_buf);
    let abi = {
        let work = ScratchDir::new(".oe-apk-", work_parent.as_deref())?;
        package(&mut opts, work.path(), &passwords).map_err(|e| match e {
            ToolError::ExitCode(c) => ToolError::ExitCode(c),
            ToolError::Message(m) => ToolError::Message(format!("Android: {m}")),
        })?
    };

    if opts.device.is_some() || opts.adb_debug {
        adb::deploy(
            &opts.sdk,
            &output_path,
            opts.app_id.as_deref().unwrap_or(""),
            ACTIVITY,
            &abi,
            opts.device.as_deref(),
            opts.adb_debug,
            opts.debug_port,
            opts.adb_stop_file.as_deref(),
            opts.source_debug,
            opts.debug_token.as_deref(),
        )?;
    }
    Ok(())
}

#[cfg(test)]
mod android_settings_tests {
    use super::*;

    fn settings(dir: &Path, json: &str, flags: &[&str]) -> ToolResult<PackageOptions> {
        fs::write(dir.join("demo.android.json"), json)?;
        let mut args = vec!["--project".to_owned(), dir.join("demo.e").display().to_string()];
        args.extend(flags.iter().map(|s| s.to_string()));
        let mut opts = parse_args(&args)?;
        load_settings(&mut opts)?;
        Ok(opts)
    }

    #[test]
    fn project_release_and_adb_use_different_keys() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path();
        let cfg = r#"{"signing":{"mode":"release","keystore":"app.jks","alias":"app"}}"#;
        assert!(settings(root, cfg, &[]).is_err());
        let adb = settings(root, cfg, &["--adb-debug"]).unwrap();
        assert!(!adb.signing.is_release());
        assert!(settings(root, cfg, &["--adb-debug", "--release"]).is_err());
        fs::write(root.join("app.jks"), b"test").unwrap();
        assert!(settings(root, cfg, &[]).unwrap().signing.is_release());
        assert!(!settings(root, cfg, &["--debug-sign"]).unwrap().signing.is_release());
    }

    #[test]
    fn merge_permissions_and_reject_unsafe_settings() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path();
        let opts = settings(
            root,
            r#"{"permissions":["android.permission.CAMERA","org.example.READ"]}"#,
            &["--permission", "android.permission.CAMERA", "--permission", "android.permission.NFC"],
        ).unwrap();
        assert_eq!(opts.permissions.len(), 3);
        assert!(!opts.signing.is_release());
        for invalid in [
            r#"{"permissions":["CAMERA"]}"#,
            r#"{"permissions":"android.permission.CAMERA"}"#,
            r#"{"signing":{"mode":"debug","storePassword":"forbidden"}}"#,
            r#"{"signing":{"mode":"releas"}}"#,
        ] {
            assert!(settings(root, invalid, &[]).is_err());
        }
    }
}
