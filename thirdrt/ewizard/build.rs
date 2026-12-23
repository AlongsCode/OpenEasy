use std::env;
use std::path::{Path, PathBuf};
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");

    let top=PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
    let parser=top.join("eobjparse");
    println!("cargo:rerun-if-changed={}",parser.display());
    println!("cargo:rerun-if-changed=writer.cpp");
    let mut b=cc::Build::new();
    b.cpp(true).include(parser.join("include")).include(top.join("edk/include"))
     .define("NOMINMAX",None).define("WIN32_LEAN_AND_MEAN",None)
     .flag("/std:c++latest").flag("/utf-8").flag("/EHsc").flag("/permissive-")
     .warnings(false).static_crt(true);
    for name in std::fs::read_to_string(parser.join("CMakeLists.txt")).unwrap().lines().map(str::trim)
        .filter(|s|s.starts_with("src/")&&s.ends_with(".cpp")){
      b.file(parser.join(name));
    }
    b.compile("ewizard_parser");
    b=cc::Build::new();
    b.cpp(true).include(parser.join("include")).include(top.join("edk/include"))
     .define("NOMINMAX",None).define("WIN32_LEAN_AND_MEAN",None)
     .flag("/std:c++latest").flag("/utf-8").flag("/EHsc").flag("/permissive-")
     .warnings(false).static_crt(true).file("writer.cpp").compile("ewizard_writer");

    let target_os = env::var("CARGO_CFG_TARGET_OS").unwrap_or_default();
    if target_os != "windows" {
        return;
    }

    // 静态编译模式（--features static-lib）仅产出 .lib 符号归档，不链接动态库资源。
    if env::var_os("CARGO_FEATURE_STATIC_LIB").is_some() {
        return;
    }

    // 可选：如需为窗体组件或命令嵌入工具箱位图资源，创建 res/library.rc 后自动编译并链接到 .fne。
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let rc_file = manifest_dir.join("res").join("library.rc");
    if rc_file.is_file() {
        println!("cargo:rerun-if-changed=res/library.rc");
        let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
        let res_file = out_dir.join("library.res");
        let rc_exe = find_rc_exe()
            .expect("未能定位 Windows SDK rc.exe，请在 VS 开发者命令行运行或在 PATH 中加入 rc.exe");
        let status = Command::new(&rc_exe)
            .arg("/nologo")
            .arg("/fo")
            .arg(&res_file)
            .arg(&rc_file)
            .status()
            .expect("调用 Windows SDK rc.exe 失败");
        assert!(
            status.success(),
            "rc.exe 编译 {} 失败，退出码: {status}",
            rc_file.display()
        );
        println!("cargo:rustc-link-arg-cdylib={}", res_file.display());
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

    let kits_bin = Path::new(r"C:\Program Files (x86)\Windows Kits\10\bin");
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
