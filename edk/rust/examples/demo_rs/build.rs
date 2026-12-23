use std::env;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=res/demo_rs.rc");
    println!("cargo:rerun-if-changed=res/rust_badge.bmp");
    println!("cargo:rerun-if-changed=res/rust_edit.bmp");

    let target_os = env::var("CARGO_CFG_TARGET_OS").unwrap_or_default();
    if target_os != "windows" {
        return;
    }

    // Only embed .rc resources into cdylib (.fne); static-lib builds export C symbols only.
    if env::var_os("CARGO_FEATURE_STATIC_LIB").is_some() {
        return;
    }

    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());

    // Compile 24x24 toolbox bitmap resource (ID = 1001) into .res and link into cdylib (.fne)
    let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
    let rc_file = manifest_dir.join("res").join("demo_rs.rc");
    let res_file = out_dir.join("demo_rs.res");

    if let Some(rc_exe) = find_rc_exe() {
        let status = Command::new(&rc_exe)
            .arg("/nologo")
            .arg("/fo")
            .arg(&res_file)
            .arg(&rc_file)
            .status()
            .expect("failed to invoke Windows SDK rc.exe");
        assert!(
            status.success(),
            "rc.exe failed compiling {} with status {status}",
            rc_file.display()
        );
        println!("cargo:rustc-link-arg-cdylib={}", res_file.display());
    } else {
        panic!("Unable to locate Windows SDK rc.exe to compile res/demo_rs.rc");
    }
}

fn find_rc_exe() -> Option<PathBuf> {
    if let Ok(path_var) = env::var("PATH") {
        for dir in env::split_paths(&path_var) {
            let candidate = dir.join("rc.exe");
            if candidate.is_file() {
                return Some(candidate);
            }
        }
    }

    let sdk = env::var_os("WindowsSdkDir").map(PathBuf::from).or_else(|| {
        env::var_os("ProgramFiles(x86)").map(|dir| PathBuf::from(dir).join(r"Windows Kits\10"))
    })?;
    let kits_bin = sdk.join("bin");
    if kits_bin.is_dir() {
        let mut versions: Vec<PathBuf> = std::fs::read_dir(kits_bin)
            .ok()?
            .filter_map(|e| e.ok().map(|e| e.path()))
            .filter(|p| p.is_dir())
            .collect();
        versions.sort();
        versions.reverse();
        for ver in versions {
            for arch in ["x64", "x86"] {
                let candidate = ver.join(arch).join("rc.exe");
                if candidate.is_file() {
                    return Some(candidate);
                }
            }
        }
    }
    None
}
