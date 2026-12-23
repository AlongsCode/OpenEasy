use easy_android::edk_install::{self, default_toolchain_root, resolve_java_edk_dir, InstallOptions};
use easy_android::example_build;
use easy_android::maven;
use easy_android::util::{ToolError, ToolResult};
use std::env;
use std::path::PathBuf;
use std::process;

fn print_usage() {
    println!(
        "OpenEasy Java/Kotlin Android 支持库安装与构建工具 (easy_java_edk)\n\
用法:\n  easy_java_edk <library.jar|library.aar> [--toolchain <目录>] [--dep <JAR/AAR>] [--maven <坐标>] [--maven-lock <文件>] [--gradle-script <文件>] [--gradle-sources <目录>] [--licenses <目录>] [--repository <URL或目录>] [--offline] [--cache <目录>]\n\
  easy_java_edk resolve [--prepare <目录>] [--repository <URL或目录>] [--offline] [--cache <目录>] [坐标...]\n\
  easy_java_edk build-example <示例目录> [--sdk <Android SDK>] [--edk <openeasy-edk.jar>] [--kotlin-home <kotlinc>] [--stdlib <jar>] [--offline]"
    );
}

fn run_resolve(args: &[String]) -> ToolResult<()> {
    let mut prepare_dir: Option<PathBuf> = None;
    let mut repositories = Vec::new();
    let mut offline = false;
    let mut cache: Option<PathBuf> = None;
    let mut coordinates = Vec::new();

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
            "-h" | "--help" => {
                print_usage();
                return Ok(());
            }
            "--prepare" => prepare_dir = Some(PathBuf::from(next_val(flag)?)),
            "--repository" => repositories.push(next_val(flag)?),
            "--offline" => offline = true,
            "--cache" => cache = Some(PathBuf::from(next_val(flag)?)),
            other if !other.starts_with('-') => coordinates.push(other.to_string()),
            other => return Err(ToolError::msg(format!("Unknown resolve option: {other}"))),
        }
        i += 1;
    }

    if let Some(dir) = &prepare_dir {
        maven::prepare(dir, offline)?;
    }
    let (here, _) = resolve_java_edk_dir();
    let maven_dir = here.join("maven");
    for (name, path) in maven::resolve(
        &maven_dir,
        &coordinates,
        &repositories,
        offline,
        cache.as_deref(),
    )? {
        println!("{name} {}", path.display());
    }
    Ok(())
}

fn run_install(args: &[String]) -> ToolResult<()> {
    let mut jar: Option<PathBuf> = None;
    let mut toolchain = default_toolchain_root();
    let mut deps = Vec::new();
    let mut maven = Vec::new();
    let mut repositories = Vec::new();
    let mut offline = false;
    let mut cache: Option<PathBuf> = None;
    let mut maven_lock: Option<PathBuf> = None;
    let mut gradle_script: Option<PathBuf> = None;
    let mut gradle_sources: Option<PathBuf> = None;
    let mut licenses: Option<PathBuf> = None;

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
            "-h" | "--help" => {
                print_usage();
                return Ok(());
            }
            "--toolchain" => toolchain = PathBuf::from(next_val(flag)?),
            "--dep" => deps.push(PathBuf::from(next_val(flag)?)),
            "--maven" => maven.push(next_val(flag)?),
            "--repository" => repositories.push(next_val(flag)?),
            "--offline" => offline = true,
            "--cache" => cache = Some(PathBuf::from(next_val(flag)?)),
            "--maven-lock" => maven_lock = Some(PathBuf::from(next_val(flag)?)),
            "--gradle-script" => gradle_script = Some(PathBuf::from(next_val(flag)?)),
            "--gradle-sources" => gradle_sources = Some(PathBuf::from(next_val(flag)?)),
            "--licenses" => licenses = Some(PathBuf::from(next_val(flag)?)),
            other if !other.starts_with('-') && jar.is_none() => jar = Some(PathBuf::from(other)),
            other => return Err(ToolError::msg(format!("Unknown argument: {other}"))),
        }
        i += 1;
    }

    let jar = jar.ok_or_else(|| ToolError::msg("Expected <library.jar|library.aar>"))?;
    let opts = InstallOptions {
        jar,
        toolchain,
        deps,
        maven,
        repositories,
        offline,
        cache,
        maven_lock,
        gradle_script,
        gradle_sources,
        licenses,
    };
    edk_install::install(&opts)
}

fn run(args: &[String]) -> ToolResult<()> {
    match args.first().map(String::as_str) {
        None | Some("-h") | Some("--help") => {
            print_usage();
            Ok(())
        }
        Some("resolve") => run_resolve(&args[1..]),
        Some("build-example") => example_build::run_build_example(&args[1..]),
        Some("install") => run_install(&args[1..]),
        Some(_) => run_install(args),
    }
}

fn main() {
    let args: Vec<String> = env::args().skip(1).collect();
    if let Err(err) = run(&args) {
        match err {
            ToolError::ExitCode(code) => process::exit(code),
            ToolError::Message(msg) => {
                eprintln!("{msg}");
                process::exit(1);
            }
        }
    }
}
