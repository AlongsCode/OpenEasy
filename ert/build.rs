#[path = "build/commands.rs"]
mod commands;

use std::env;
use std::path::{Path, PathBuf};
use std::process::Command;

const YYJSON: &str = "../easycl/third_party/yyjson";
const YYJSON_SRC: &str = "../easycl/third_party/yyjson/yyjson.c";
const JSON_BRIDGE: &str = "src/runtime/json/yyjson_bridge.c";
const JSON_PREFIX_HDR: &str = "src/runtime/json/yyjson_ert_prefix.h";

fn msvc_arch_and_crt() -> (&'static str, &'static str) {
    let arch = match env::var("CARGO_CFG_TARGET_ARCH").unwrap().as_str() {
        "x86" => "x86",
        "x86_64" => "x64",
        "aarch64" => "arm64",
        other => panic!("unsupported MSVC architecture {other}"),
    };
    let features = env::var("CARGO_CFG_TARGET_FEATURE").unwrap_or_default();
    let crt = if features.split(',').any(|f| f == "crt-static") { "/MT" } else { "/MD" };
    (arch, crt)
}

fn build_native_runtime() {
    println!("cargo:rerun-if-changed={JSON_BRIDGE}");
    println!("cargo:rerun-if-changed={JSON_PREFIX_HDR}");
    for file in ["yyjson.c", "yyjson.h"] {
        println!("cargo:rerun-if-changed={YYJSON}/{file}");
    }
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        let (arch, crt) = msvc_arch_and_crt();
        println!("cargo:rerun-if-changed=build/json-msvc.cmd");
        let status = Command::new("cmd.exe")
            .args(["/d", "/c", "build\\json-msvc.cmd", arch, crt])
            .status().expect("launch MSVC native build");
        assert!(status.success(), "compile yyjson for {arch}");
    } else {
        build_with_cc(&out);
    }
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static:+bundle=krnln_native");
}

fn build_com_variant() {
    for path in [
        "build/com_variant-msvc.cmd",
        "native/com_variant/com_variant_capi.h",
        "native/com_variant/com_variant_internal.hpp",
        "native/com_variant/com_object_internal.hpp",
        "native/com_variant/variant_impl.cpp",
        "native/com_variant/variant_host.cpp",
        "native/com_variant/variant_safearray.cpp",
        "native/com_variant/com_object_impl.cpp",
        "native/com_variant/com_object_media.cpp",
        "native/com_variant/com_object_marshal.cpp",
        "native/com_variant/com_object_dispatch.cpp",
    ] {
        println!("cargo:rerun-if-changed={path}");
    }
    assert_eq!(
        env::var("CARGO_CFG_TARGET_ENV").as_deref(),
        Ok("msvc"),
        "krnln_com_variant requires MSVC toolchain on Windows"
    );
    let (arch, crt) = msvc_arch_and_crt();
    let status = Command::new("cmd.exe")
        .args(["/d", "/c", "build\\com_variant-msvc.cmd", arch, crt])
        .status()
        .expect("launch MSVC com_variant native build");
    assert!(status.success(), "compile krnln_com_variant for {arch}");
    println!("cargo:rustc-link-lib=static:+bundle=krnln_com_variant");
    println!("cargo:rustc-link-lib=ole32");
    println!("cargo:rustc-link-lib=oleaut32");
    println!("cargo:rustc-link-lib=uuid");
}

fn build_with_cc(out: &Path) {
    let target = env::var("TARGET").unwrap();
    let native = env::var("HOST").unwrap() == target;
    let tool = |name: &str, default: &str| {
        for key in [format!("{name}_{}", target.replace('-', "_")), name.into()] {
            println!("cargo:rerun-if-env-changed={key}");
            if let Some(value) = env::var_os(&key) {
                return value;
            }
        }
        assert!(native, "set {name}_{} for the Unix target", target.replace('-', "_"));
        default.into()
    };
    let cc = tool("CC", "cc");
    println!("cargo:rerun-if-env-changed=KRNLN_CLANG_GLIBC_SYSROOT");
    let clang_sysroot = env::var_os("KRNLN_CLANG_GLIBC_SYSROOT")
        .filter(|_| target == "x86_64-unknown-linux-gnu");
    let mut sources = vec![
        (YYJSON_SRC, "yyjson.o", true),
        (JSON_BRIDGE, "yyjson_bridge.o", true),
    ];
    if env::var_os("CARGO_CFG_UNIX").is_some() {
        println!("cargo:rerun-if-changed=src/runtime/unix.c");
        sources.push(("src/runtime/unix.c", "unix.o", false));
    }
    let mut ar = Command::new(tool("AR", "ar"));
    ar.arg("crs").arg(out.join("libkrnln_native.a"));
    for (source, name, is_json) in sources {
        let object = out.join(name);
        let mut compiler = Command::new(&cc);
        if target == "armv7-linux-androideabi" {
            compiler.arg("--target=armv7a-linux-androideabi28").arg("-fPIC");
        } else if target.ends_with("-linux-android") {
            compiler.arg(format!("--target={target}28")).arg("-fPIC");
        }
        if let Some(root) = &clang_sysroot {
            let root_path = Path::new(root);
            compiler
                .arg(format!("--target={target}"))
                .arg("--sysroot")
                .arg(root_path)
                .arg("-isystem")
                .arg(root_path.join("usr").join("include").join("x86_64-linux-gnu"))
                .arg("-isystem")
                .arg(root_path.join("usr").join("include"));
        }
        compiler.args(["-std=c11", "-O2", "-fPIC", "-fvisibility=hidden"]);
        if is_json {
            compiler.args(["-I", YYJSON, "-I", "src/runtime/json", "-include", "yyjson_ert_prefix.h"]);
        }
        let status = compiler
            .args(["-c", source, "-o"])
            .arg(&object)
            .status()
            .expect("launch target C compiler");
        assert!(status.success(), "compile {source} for {target}");
        ar.arg(object);
    }
    assert!(ar.status().expect("launch target archiver").success(), "archive native runtime for {target}");
}

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    println!("cargo:rerun-if-changed=build/commands.rs");
    let root = PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").unwrap());
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    commands::generate(&root, &out);
    build_native_runtime();

    let target_os = env::var("CARGO_CFG_TARGET_OS").unwrap_or_default();
    if target_os != "windows" || env::var_os("CARGO_FEATURE_ERT").is_some() {
        return;
    }

    build_com_variant();

    // 静态编译模式（--features static-lib）仅产出 .lib 符号归档，不链接动态库资源。
    if env::var_os("CARGO_FEATURE_STATIC_LIB").is_some() {
        return;
    }

    // 嵌入工具箱图标（LIB_BITMAP + 41 个组件图标 + 光标/图标），仅链接到动态库 .fne。
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let rc_file = {
        let primary = manifest_dir.join("resources").join("krnln_rs.rc");
        if primary.is_file() {
            primary
        } else {
            manifest_dir.join("res").join("library.rc")
        }
    };
    if rc_file.is_file() {
        println!("cargo:rerun-if-changed={}", rc_file.display());
        if let Some(rc_dir) = rc_file.parent() {
            if let Ok(entries) = std::fs::read_dir(rc_dir) {
                for ent in entries.flatten() {
                    let p = ent.path();
                    if p.is_file() {
                        println!("cargo:rerun-if-changed={}", p.display());
                    }
                }
            }
        }
        let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
        let res_file = out_dir.join("krnln_rs.res");
        let rc_exe = find_rc_exe()
            .expect("未能定位 Windows SDK rc.exe，请在 VS 开发者命令行运行或在 PATH 中加入 rc.exe");
        let mut cmd = Command::new(&rc_exe);
        cmd.arg("/nologo")
            .arg("/c65001")
            .arg("/fo")
            .arg(&res_file)
            .arg(&rc_file);
        if let Some(rc_dir) = rc_file.parent() {
            cmd.current_dir(rc_dir);
        }
        let status = cmd.status().expect("调用 Windows SDK rc.exe 失败");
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
