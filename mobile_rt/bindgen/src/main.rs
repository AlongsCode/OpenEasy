//! CLI entry point for `openeasy-bindgen`.
//!
//! Usage:
//!   openeasy-bindgen aar <path/to/lib.aar> --out <dir> [--name <alias>] [--package <pkg>] [--filter <pkg_prefix>] [--max-classes <N>]
//!   openeasy-bindgen har <path/to/har_dir_or_ets> --out <dir> [--name <alias>] [--package <spec>] [--filter <prefix>] [--max-classes <N>]

use std::env;
use std::path::PathBuf;
use std::process;

use openeasy_bindgen::aar::AarOptions;
use openeasy_bindgen::har::HarOptions;
use openeasy_bindgen::{generate_aar_binding, generate_har_binding};

fn main() {
    if let Err(err) = run() {
        eprintln!("openeasy-bindgen error: {err}");
        process::exit(1);
    }
}

fn run() -> Result<(), String> {
    let args: Vec<String> = env::args().skip(1).collect();
    if args.is_empty() || args[0] == "-h" || args[0] == "--help" {
        print_usage();
        return Ok(());
    }
    if args[0] == "-V" || args[0] == "--version" {
        println!("openeasy-bindgen {}", env!("CARGO_PKG_VERSION"));
        return Ok(());
    }

    let mode = args[0].as_str();
    if mode != "aar" && mode != "har" {
        return Err(format!(
            "unknown subcommand '{mode}' (expected 'aar' or 'har'); run with --help"
        ));
    }
    if args.len() < 2 {
        return Err(format!("missing input path for '{mode}' subcommand"));
    }

    let input_path = PathBuf::from(&args[1]);
    let mut out_dir: Option<PathBuf> = None;
    let mut name_override: Option<String> = None;
    let mut binding_package: Option<String> = None;
    let mut filter: Option<String> = None;
    let mut max_classes: Option<usize> = None;

    let mut i = 2usize;
    while i < args.len() {
        match args[i].as_str() {
            "--out" | "-o" => {
                i += 1;
                let val = args.get(i).ok_or("missing value after --out")?;
                out_dir = Some(PathBuf::from(val));
            }
            "--name" => {
                i += 1;
                let val = args.get(i).ok_or("missing value after --name")?;
                name_override = Some(val.clone());
            }
            "--package" | "-p" => {
                i += 1;
                let val = args.get(i).ok_or("missing value after --package")?;
                binding_package = Some(val.clone());
            }
            "--filter" => {
                i += 1;
                let val = args.get(i).ok_or("missing value after --filter")?;
                filter = Some(val.clone());
            }
            "--max-classes" => {
                i += 1;
                let val = args.get(i).ok_or("missing value after --max-classes")?;
                let parsed: usize = val
                    .parse()
                    .map_err(|_| format!("invalid integer for --max-classes: '{val}'"))?;
                max_classes = Some(parsed);
            }
            flag => {
                return Err(format!("unknown argument '{flag}'; run with --help"));
            }
        }
        i += 1;
    }

    let out_dir = out_dir.ok_or("missing required '--out <dir>' option")?;

    let (pkg, files) = if mode == "aar" {
        let opts = AarOptions {
            name_override,
            package_filter: filter,
            binding_package,
            max_classes,
        };
        generate_aar_binding(&input_path, &out_dir, &opts).map_err(|e| e.to_string())?
    } else {
        let opts = HarOptions {
            name_override,
            filter,
            binding_package,
            max_classes,
        };
        generate_har_binding(&input_path, &out_dir, &opts).map_err(|e| e.to_string())?
    };

    println!(
        "openeasy-bindgen [{}] {} ({} -> {}.{}) -> {} classes, {} methods",
        pkg.platform.as_str(),
        pkg.name,
        pkg.package_name,
        pkg.binding_package,
        pkg.binding_object_name,
        pkg.classes.len(),
        pkg.total_methods()
    );
    println!("  manifest:    {}", files.manifest_json.display());
    println!("  wrapper:     {}", files.thin_wrapper.display());
    println!("  declaration: {}", files.declaration_stub.display());
    Ok(())
}

fn print_usage() {
    println!(
        "\
openeasy-bindgen — OpenEasy Automatic AAR / HAR Thin-Wrapper Binding Generator

USAGE:
  openeasy-bindgen aar <path/to/lib.aar> --out <dir> [--name <alias>] [--package <pkg>] [--filter <pkg_prefix>] [--max-classes <N>]
  openeasy-bindgen har <path/to/har_dir_or_ets> --out <dir> [--name <alias>] [--package <spec>] [--filter <prefix>] [--max-classes <N>]

OPTIONS:
  --out, -o <dir>       Output directory for .ebind.json, ThinBinding.{{kt,ets}}, and .e.d.txt
  --name <alias>        Override generated library alias name
  --package, -p <pkg>   Override generated Kotlin package (default: com.openeasy.mobile.bindings) or ArkTS module specifier
  --filter <prefix>     Only include classes matching package/symbol prefix
  --max-classes <N>     Limit maximum number of emitted classes
  -h, --help            Show this help message
  -V, --version         Show version"
    );
}
