use crate::aar::{read_manifest, AndroidArchives};
use crate::java_libs::JavaLibraries;
use crate::project::PackageOptions;
use crate::util::{
    collect_algui_notices, copy_tree, home_dir, read_text_utf8_sig, sha256_file,
    write_zip_bytes_entry, write_zip_file_entry, ToolError, ToolResult,
};
use serde_json::json;
use std::env;
use std::fs::{self, File};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::thread;
use std::time::Duration;
use zip::{CompressionMethod, ZipArchive, ZipWriter};

const WRAPPER_SHA256: &str = "81a82aaea5abcc8ff68b3dfcb58b3c3c429378efd98e7433460610fecd7ae45f";

fn copy_checked(source: &Path, dest: &Path) -> ToolResult<()> {
    if let Some(parent) = dest.parent() {
        fs::create_dir_all(parent)?;
    }
    if dest.exists() {
        if fs::read(dest)? != fs::read(source)? {
            return Err(ToolError::msg(format!(
                "Conflicting Gradle input {} from {}",
                dest.file_name().and_then(|n| n.to_str()).unwrap_or(""),
                source.display()
            )));
        }
        return Ok(());
    }
    fs::copy(source, dest)?;
    Ok(())
}

fn stage_resources(archives: &AndroidArchives, libs: &Path) -> ToolResult<()> {
    for (index, (directory, resources)) in archives.resources.iter().enumerate() {
        let root = read_manifest(&directory.join("AndroidManifest.xml"))?;
        let package = root
            .get_attr("package")
            .ok_or_else(|| ToolError::msg(format!("{}: missing package attribute", directory.display())))?;
        let aar_path = libs.join(format!("resources-{index}.aar"));
        let file = File::create(&aar_path)?;
        let mut aar = ZipWriter::new(file);
        write_zip_bytes_entry(
            &mut aar,
            "AndroidManifest.xml",
            format!("<manifest package=\"{package}\"/>").as_bytes(),
            CompressionMethod::Deflated,
        )?;
        for name in resources {
            write_zip_file_entry(&mut aar, name, &directory.join(name), CompressionMethod::Deflated)?;
        }
        if archives.symbols.contains(directory) {
            write_zip_file_entry(
                &mut aar,
                "R.txt",
                &directory.join("R.txt"),
                CompressionMethod::Deflated,
            )?;
        }
        aar.finish()?;
    }
    Ok(())
}

fn resolve_gradle_template(toolchain: &Path) -> PathBuf {
    let installed = toolchain.join("tools").join("gradle");
    if installed.is_dir() {
        return installed;
    }
    toolchain.join("scripts").join("gradle")
}

#[allow(clippy::too_many_arguments)]
pub fn build(
    opts: &mut PackageOptions,
    work: &Path,
    libraries: &JavaLibraries,
    archives: &AndroidArchives,
    manifest: &Path,
    app: &Path,
    abi: &str,
    java: &Path,
    tools: &Path,
    raw: &Path,
    algui_root: &Path,
    project: &Path,
) -> ToolResult<()> {
    let template = resolve_gradle_template(&opts.toolchain);
    let wrapper = template.join("gradle-wrapper.jar");
    if sha256_file(&wrapper)? != WRAPPER_SHA256 {
        return Err(ToolError::msg(
            "Unexpected Gradle wrapper checksum. Refresh the OpenEasy toolchain.",
        ));
    }
    if opts.offline {
        let gradle_home = env::var_os("GRADLE_USER_HOME")
            .filter(|v| !v.is_empty())
            .map(PathBuf::from)
            .unwrap_or_else(|| home_dir().join(".gradle"));
        let dists = gradle_home.join("wrapper").join("dists").join("gradle-8.13-bin");
        let cached = fs::read_dir(&dists)
            .ok()
            .into_iter()
            .flatten()
            .flatten()
            .any(|e| e.path().join("gradle-8.13-bin.zip.ok").is_file());
        if !cached {
            return Err(ToolError::msg(
                "Gradle 8.13 is not cached. Build once without --offline.",
            ));
        }
    }

    if opts.compile_sdk.is_none() {
        let mut best: Option<i64> = None;
        if let Ok(entries) = fs::read_dir(opts.sdk.join("platforms")) {
            for entry in entries.flatten() {
                let path = entry.path();
                if !path.join("android.jar").is_file() {
                    continue;
                }
                if let Some(name) = path.file_name().and_then(|n| n.to_str()) {
                    if let Some(ver) = name.strip_prefix("android-") {
                        if let Ok(v) = ver.parse::<i64>() {
                            if (28..=36).contains(&v) && best.is_none_or(|b| v > b) {
                                best = Some(v);
                            }
                        }
                    }
                }
            }
        }
        opts.compile_sdk = Some(best.ok_or_else(|| {
            ToolError::msg("Install Android SDK platform 28–36, or specify --compile-sdk.")
        })?);
    }

    let main_dir = project.join("src").join("main");
    let libs_dir = project.join("libs");
    fs::create_dir_all(&libs_dir)?;

    if opts.icon.is_some() {
        copy_tree(&work.join("icons").join("res"), &main_dir.join("res"), false)?;
    }

    for source in &opts.gradle_file {
        let is_json = source
            .extension()
            .and_then(|e| e.to_str())
            .is_some_and(|e| e.eq_ignore_ascii_case("json"));
        let fname = source
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("");
        if !is_json || fname.eq_ignore_ascii_case("openeasy.json") {
            return Err(ToolError::msg("--gradle-file expects an SDK JSON file"));
        }
        copy_checked(source, &project.join(fname))?;
    }

    for (index, jar) in libraries.jars.iter().enumerate() {
        copy_checked(jar, &libs_dir.join(format!("library-{index}.jar")))?;
    }

    // Place generated org.alongscode.openeasy Java sources under the matching package path.
    let java_pkg_dir = main_dir
        .join("java")
        .join("org")
        .join("alongscode")
        .join("openeasy");
    copy_checked(&work.join("MainActivity.java"), &java_pkg_dir.join("MainActivity.java"))?;
    for source in &libraries.sources {
        let fname = source
            .file_name()
            .ok_or_else(|| ToolError::msg("Invalid Java source file"))?;
        copy_checked(source, &java_pkg_dir.join(fname))?;
    }

    for (source, relative) in &libraries.gradle_sources {
        copy_checked(source, &main_dir.join(relative))?;
    }

    copy_checked(app, &main_dir.join("jniLibs").join(abi).join("libeasy_app.so"))?;
    for (name, (source, _, _)) in &archives.extra {
        let target_rel = if let Some(rest) = name.strip_prefix("lib/") {
            format!("jniLibs/{rest}")
        } else {
            name.clone()
        };
        copy_checked(source, &main_dir.join(target_rel))?;
    }

    stage_resources(archives, &libs_dir)?;

    for (source, asset) in collect_algui_notices(algui_root)? {
        copy_checked(&source, &main_dir.join(asset))?;
    }
    for (source, asset) in &libraries.notices {
        copy_checked(source, &main_dir.join(asset))?;
    }

    let mut root = read_manifest(manifest)?;
    root.remove_attr("package");
    if let Some(application) = root.find_child_mut("application") {
        application.remove_attr("android:extractNativeLibs");
        application.remove_attr("android:debuggable");
    }
    let sdk_node = root.remove_child_tag("uses-sdk");
    let min_sdk = sdk_node
        .as_ref()
        .and_then(|s| s.get_attr("android:minSdkVersion"))
        .and_then(|v| v.parse::<i64>().ok())
        .unwrap_or(28);
    let target_sdk = sdk_node
        .as_ref()
        .and_then(|s| s.get_attr("android:targetSdkVersion"))
        .and_then(|v| v.parse::<i64>().ok())
        .unwrap_or(35);

    let mut placeholders = serde_json::Map::new();
    for (k, v) in &opts.manifest_placeholder {
        placeholders.insert(k.clone(), json!(v));
    }
    let build_tools_name = tools
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("");
    let cfg = json!({
        "projectDir": opts.project_dir.to_string_lossy(),
        "appId": opts.app_id.as_deref().unwrap_or(""),
        "abi": abi,
        "compileSdk": opts.compile_sdk.unwrap_or(35),
        "buildTools": build_tools_name,
        "debuggable": opts.adb_debug,
        "minSdk": min_sdk,
        "targetSdk": target_sdk,
        "versionCode": opts.version_code.unwrap_or(1),
        "versionName": opts.version_name.as_deref().unwrap_or("1.0"),
        "placeholders": placeholders,
    });
    fs::create_dir_all(&main_dir)?;
    fs::write(main_dir.join("AndroidManifest.xml"), root.to_xml_string(true))?;
    fs::write(project.join("openeasy.json"), cfg.to_string())?;
    fs::write(
        project.join("settings.gradle"),
        "rootProject.name = 'OpenEasy'\n",
    )?;
    fs::write(
        project.join("gradle.properties"),
        "android.overridePathCheck=true\nandroid.useAndroidX=true\norg.gradle.daemon.idletimeout=120000\norg.gradle.jvmargs=-Xmx2048m -Dfile.encoding=UTF-8\n",
    )?;

    let mut script = fs::read_to_string(template.join("build.gradle"))?;
    let mut plugins: Vec<&Path> = libraries.gradle_scripts.iter().map(PathBuf::as_path).collect();
    if let Some(p) = opts.gradle_script.as_deref() {
        plugins.push(p);
    }
    for plugin in plugins {
        let parent_name = plugin
            .parent()
            .and_then(|p| p.file_name())
            .and_then(|n| n.to_str())
            .unwrap_or("");
        let file_name = plugin
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("");
        println!("[Gradle] {parent_name}/{file_name}");
        script.push('\n');
        script.push_str(&read_text_utf8_sig(plugin)?);
        script.push('\n');
    }
    fs::write(project.join("build.gradle"), script)?;

    let mut cmd = Command::new(java);
    cmd.arg("-Dfile.encoding=UTF-8")
        .arg("-cp")
        .arg(&wrapper)
        .arg("org.gradle.wrapper.GradleWrapperMain")
        .arg("--console=plain")
        .arg("--max-workers=4");
    if opts.offline {
        cmd.arg("--offline");
    }
    let (task, variant) = if opts.signing.is_release() {
        ("assembleRelease", "release")
    } else {
        ("assembleDebug", "debug")
    };
    cmd.arg(task)
        .current_dir(project)
        .env("ANDROID_HOME", &opts.sdk)
        .env("ANDROID_SDK_ROOT", &opts.sdk);

    let mut child = cmd
        .spawn()
        .map_err(|e| ToolError::msg(format!("Failed to start Gradle: {e}")))?;

    let status = loop {
        if let Some(stop) = &opts.adb_stop_file {
            if stop.exists() {
                let _ = child.kill();
                let _ = child.wait();
                return Err(ToolError::ExitCode(0));
            }
        }
        if let Some(st) = child.try_wait()? {
            break st;
        }
        thread::sleep(Duration::from_millis(400));
    };
    if !status.success() {
        return Err(ToolError::msg(format!(
            "Gradle {task} failed ({})",
            status.code().unwrap_or(1)
        )));
    }

    let apk_dir = project.join("build").join("outputs").join("apk").join(variant);
    let apks: Vec<PathBuf> = fs::read_dir(&apk_dir)
        .ok()
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| {
            p.extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("apk"))
        })
        .collect();
    if apks.len() != 1 {
        return Err(ToolError::msg(
            "Expected one Gradle APK. Check custom plugins and split settings.",
        ));
    }
    {
        let mut apk = ZipArchive::new(File::open(&apks[0])?)?;
        let needed_so = format!("lib/{abi}/libeasy_app.so");
        for required in ["classes.dex", needed_so.as_str()] {
            if apk.by_name(required).is_err() {
                return Err(ToolError::msg(format!("Gradle APK missing {required}")));
            }
        }
    }
    fs::copy(&apks[0], raw)?;
    Ok(())
}
