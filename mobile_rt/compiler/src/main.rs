//! CLI entrypoint for `openeasy-mobilec`.

use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

use openeasy_mobilec::project::EasyMobileProject;
use openeasy_mobilec::span::{Target, TargetSelection};
use openeasy_mobilec::{
    check_input, compile_input, parse_input_for_target, resolve_spec, DiagnosticReport,
    ResolvedInput,
};

const USAGE: &str = "\
OpenEasy Mobile Dual-Target Compiler (openeasy-mobilec)

USAGE:
  openeasy-mobilec check <input.eproj|input.ez|input.e.txt> [--spec <spec.json>] [--target android|harmony|both]
  openeasy-mobilec compile <input.eproj|input.ez|input.e.txt> [--spec <spec.json>] [--target android|harmony|both]
                           [--out-android <dir>] [--out-harmony <dir>]
  openeasy-mobilec ast <input.eproj|input.ez|input.e.txt> [--target android|harmony]
  openeasy-mobilec inspect <App.eproj>

OPTIONS:
  --spec <path>         Path to mobile_core.json (auto-discovered if omitted)
  --target <target>     Target platform: android | harmony | both (default: from .eproj or both; ast default: android)
  --out-android <dir>   Output directory (or .kt file path) for GeneratedMobileApp.kt
  --out-harmony <dir>   Output directory (or .ets file path) for GeneratedMobileApp.ets
  -h, --help            Show this help message
  -V, --version         Show compiler version";

fn main() -> ExitCode {
    let args: Vec<String> = env::args().skip(1).collect();
    if args.is_empty() || matches!(args[0].as_str(), "-h" | "--help" | "help") {
        println!("{USAGE}");
        return ExitCode::SUCCESS;
    }
    if matches!(args[0].as_str(), "-V" | "--version") {
        println!("openeasy-mobilec {}", env!("CARGO_PKG_VERSION"));
        return ExitCode::SUCCESS;
    }

    let result = match args[0].as_str() {
        "check" => run_check(&args[1..]),
        "compile" => run_compile(&args[1..]),
        "ast" => run_ast(&args[1..]),
        "inspect" | "inspect-project" => run_inspect(&args[1..]),
        other => Err(format!("未知子命令 '{other}'。\n\n{USAGE}")),
    };

    match result {
        Ok(()) => ExitCode::SUCCESS,
        Err(msg) => {
            eprintln!("{msg}");
            ExitCode::FAILURE
        }
    }
}

struct CliOpts {
    input: PathBuf,
    spec: Option<PathBuf>,
    target: Option<String>,
    out_android: Option<PathBuf>,
    out_harmony: Option<PathBuf>,
}

fn parse_cli_opts(args: &[String], allow_outputs: bool) -> Result<CliOpts, String> {
    let mut input: Option<PathBuf> = None;
    let mut spec: Option<PathBuf> = None;
    let mut target: Option<String> = None;
    let mut out_android: Option<PathBuf> = None;
    let mut out_harmony: Option<PathBuf> = None;

    let mut i = 0;
    while i < args.len() {
        let arg = args[i].as_str();
        match arg {
            "-h" | "--help" => {
                println!("{USAGE}");
                std::process::exit(0);
            }
            "--spec" => {
                i += 1;
                let val = args.get(i).ok_or("--spec 缺少路径参数")?;
                spec = Some(PathBuf::from(val));
            }
            "--target" => {
                i += 1;
                let val = args.get(i).ok_or("--target 缺少目标平台参数")?;
                target = Some(val.clone());
            }
            "--out-android" if allow_outputs => {
                i += 1;
                let val = args.get(i).ok_or("--out-android 缺少输出目录参数")?;
                out_android = Some(PathBuf::from(val));
            }
            "--out-harmony" if allow_outputs => {
                i += 1;
                let val = args.get(i).ok_or("--out-harmony 缺少输出目录参数")?;
                out_harmony = Some(PathBuf::from(val));
            }
            flag if flag.starts_with('-') => {
                return Err(format!("未知参数 '{flag}'。\n\n{USAGE}"));
            }
            positional => {
                if input.is_some() {
                    return Err(format!("重复的输入文件路径 '{positional}'"));
                }
                input = Some(PathBuf::from(positional));
            }
        }
        i += 1;
    }

    let input = input.ok_or_else(|| {
        format!("缺少输入文件 <input.eproj|input.ez|input.e.txt>。\n\n{USAGE}")
    })?;
    Ok(CliOpts {
        input,
        spec,
        target,
        out_android,
        out_harmony,
    })
}

fn run_check(args: &[String]) -> Result<(), String> {
    let opts = parse_cli_opts(args, false)?;
    let resolved = ResolvedInput::load(&opts.input)?;
    let selection = match opts.target.as_deref() {
        Some(raw) => TargetSelection::parse(raw)?,
        None => resolved.default_selection,
    };
    let (spec, spec_path) = resolve_spec(opts.spec.as_deref(), Some(&opts.input))?;

    let mut had_error = false;
    for target in selection.targets() {
        match check_input(&resolved, target, &spec) {
            Ok((prog, bindings)) => {
                println!(
                    "[OK] {} | 应用: {} | 状态: {} | 子程序: {} | 页面: {} | 外部库: {}",
                    target.display_name(),
                    prog.app_name,
                    prog.states.len(),
                    prog.subroutines.len(),
                    prog.pages.len(),
                    bindings.len()
                );
            }
            Err(report) => {
                had_error = true;
                print_diagnostic_report(target, &report);
            }
        }
    }

    if let Some(p) = spec_path {
        if !had_error {
            println!("     规范库: {} ({} 条命令)", p.display(), spec.commands.len());
        }
    }

    if had_error {
        Err("静态与跨端检查未通过".to_string())
    } else {
        Ok(())
    }
}

fn run_compile(args: &[String]) -> Result<(), String> {
    let opts = parse_cli_opts(args, true)?;
    let resolved = ResolvedInput::load(&opts.input)?;
    let selection = match opts.target.as_deref() {
        Some(raw) => TargetSelection::parse(raw)?,
        None => resolved.default_selection,
    };
    let (spec, _) = resolve_spec(opts.spec.as_deref(), Some(&opts.input))?;

    let mut had_error = false;
    let mut outputs: Vec<(Target, PathBuf, String)> = Vec::new();

    for target in selection.targets() {
        match compile_input(&resolved, target, &spec) {
            Ok(code) => {
                let out_path = match target {
                    Target::Android => {
                        let base = opts
                            .out_android
                            .clone()
                            .unwrap_or_else(|| PathBuf::from("out/android"));
                        resolve_output_file(&base, "GeneratedMobileApp.kt", "kt")
                    }
                    Target::Harmony => {
                        let base = opts
                            .out_harmony
                            .clone()
                            .unwrap_or_else(|| PathBuf::from("out/harmony"));
                        resolve_output_file(&base, "GeneratedMobileApp.ets", "ets")
                    }
                };
                outputs.push((target, out_path, code));
            }
            Err(report) => {
                had_error = true;
                print_diagnostic_report(target, &report);
            }
        }
    }

    if had_error {
        return Err("编译失败，未写入输出文件".to_string());
    }

    for (target, out_path, code) in outputs {
        if let Some(parent) = out_path.parent() {
            if !parent.as_os_str().is_empty() {
                fs::create_dir_all(parent).map_err(|e| {
                    format!("创建输出目录 '{}' 失败: {e}", parent.display())
                })?;
            }
        }
        fs::write(&out_path, &code)
            .map_err(|e| format!("写入输出文件 '{}' 失败: {e}", out_path.display()))?;
        println!(
            "[EMIT] {:<9} -> {} ({} bytes)",
            target.display_name(),
            out_path.display(),
            code.len()
        );
    }

    Ok(())
}

fn run_ast(args: &[String]) -> Result<(), String> {
    let opts = parse_cli_opts(args, false)?;
    let resolved = ResolvedInput::load(&opts.input)?;
    let target = match opts.target.as_deref() {
        Some(raw) => Target::parse_loose(raw)
            .ok_or_else(|| format!("无效的目标平台 '{raw}'，ast 子命令可选: android | harmony"))?,
        None => resolved.default_ast_target,
    };

    match parse_input_for_target(&resolved, target) {
        Ok((program, _)) => {
            println!("; Target: {}", target.display_name());
            print!("{}", program.format_ast());
            Ok(())
        }
        Err(report) => {
            print_diagnostic_report(target, &report);
            Err("AST 解析失败".to_string())
        }
    }
}

fn run_inspect(args: &[String]) -> Result<(), String> {
    let mut path: Option<PathBuf> = None;
    for arg in args {
        match arg.as_str() {
            "-h" | "--help" => {
                println!("{USAGE}");
                return Ok(());
            }
            flag if flag.starts_with('-') => {
                return Err(format!("inspect 子命令不支持参数 '{flag}'。\n\n{USAGE}"));
            }
            positional => {
                if path.is_some() {
                    return Err(format!("重复的工程文件路径 '{positional}'"));
                }
                path = Some(PathBuf::from(positional));
            }
        }
    }

    let eproj_path =
        path.ok_or_else(|| format!("缺少工程文件 <App.eproj>。\n\n{USAGE}"))?;
    let project = EasyMobileProject::load_from_file(&eproj_path)?;
    print!("{}", project.to_inspect_json());
    Ok(())
}

fn resolve_output_file(base: &Path, default_name: &str, ext: &str) -> PathBuf {
    if base.extension().and_then(|e| e.to_str()) == Some(ext) {
        base.to_path_buf()
    } else {
        base.join(default_name)
    }
}

fn print_diagnostic_report(target: Target, report: &DiagnosticReport) {
    eprintln!(
        "=== {} 目标诊断 ({} 条) ===",
        target.display_name(),
        report.diagnostics.len()
    );
    eprint!("{}", report.render_all());
}
