#include "rust_gen.hpp"
#include "rust_gen_internal.hpp"

#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"
#include <edk/text.hpp>
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fne_scaffold {
namespace {

namespace fs = std::filesystem;
using namespace rust_detail;

std::runtime_error WinError(std::string_view description, DWORD code) {
    return std::runtime_error(std::format("{}（Windows 错误 {}）", description, code));
}

class StagingDirectory {
public:
    explicit StagingDirectory(const fs::path& destination)
        : destination_(destination),
          staging_(destination.parent_path() /
                   std::format(L".edk-scaffold-rust-{}", GetCurrentProcessId())) {
        if (destination_.filename().empty())
            throw std::runtime_error("请指定一个新的工程目录");
        if (fs::exists(destination_))
            throw std::runtime_error("目标目录已存在，请指定一个新目录");
        if (destination_.has_parent_path())
            fs::create_directories(destination_.parent_path());
        if (!fs::create_directory(staging_))
            throw std::runtime_error("无法创建工程临时目录");
    }

    StagingDirectory(const StagingDirectory&) = delete;
    StagingDirectory& operator=(const StagingDirectory&) = delete;

    ~StagingDirectory() {
        if (!staging_.empty()) {
            std::error_code error;
            fs::remove_all(staging_, error);
        }
    }

    const fs::path& path() const { return staging_; }

    void Publish() {
        if (!MoveFileExW(staging_.c_str(), destination_.c_str(), MOVEFILE_WRITE_THROUGH))
            throw WinError("无法提交生成的工程目录", GetLastError());
        staging_.clear();
    }

private:
    fs::path destination_;
    fs::path staging_;
};

void CopyDirectorySkippingBuildArtifacts(const fs::path& src, const fs::path& dst) {
    fs::create_directories(dst);
    for (const auto& entry : fs::directory_iterator(src)) {
        const auto name = LowerAscii(easyc::text::WideToUtf8(entry.path().filename().wstring()));
        if (entry.is_directory()) {
            if (name == "target" || name == ".git" || name == "__pycache__") continue;
            CopyDirectorySkippingBuildArtifacts(entry.path(), dst / entry.path().filename());
        } else if (entry.is_regular_file()) {
            if (name.ends_with(".pyc")) continue;
            fs::copy_file(entry.path(), dst / entry.path().filename(),
                          fs::copy_options::overwrite_existing);
        }
    }
}

std::vector<std::string> CollectMergedDependentLibs(std::string_view original_deps, abi::lang language) {
    static constexpr std::string_view kRustStdLibs[] = {
        "user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib",
        "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib",
    };

    std::vector<std::string> merged;
    std::unordered_set<std::string> seen;
    const auto add = [&](std::string lib) {
        if (lib.empty()) return;
        const auto key = LowerAscii(lib);
        if (seen.insert(key).second) merged.push_back(std::move(lib));
    };

    for (const auto lib : kRustStdLibs) add(std::string(lib));

    while (!original_deps.empty() && original_deps.front() != '\0') {
        const auto pos = original_deps.find('\0');
        const auto item = original_deps.substr(0, pos);
        std::string decoded = edk::text::validate_utf8(item).valid
            ? std::string(item)
            : easyc::text::DecodeLibraryText(item, language);
        add(std::move(decoded));
        if (pos == std::string_view::npos) break;
        original_deps.remove_prefix(pos + 1);
    }
    return merged;
}

void WriteCargoToml(const fs::path& root, std::string_view crate_name, const abi::lib_info& library) {
    const int major = (std::max)(0, library.m_nMajorVersion);
    const int minor = (std::max)(0, library.m_nMinorVersion);
    const int build = (std::max)(0, library.m_nBuildNumber);

    auto out = OpenOutput(root / L"Cargo.toml");
    out << "[workspace]\n"
        << "resolver = \"2\"\n\n"
        << "[workspace.package]\n"
        << "version = \"0.1.0\"\n"
        << "edition = \"2021\"\n"
        << "license = \"MIT OR Apache-2.0\"\n"
        << "authors = [\"OpenEasyCore\"]\n\n"
        << "[package]\n"
        << "name = " << RustStringLiteral(crate_name) << "\n"
        << "version = \"" << major << '.' << minor << '.' << build << "\"\n"
        << "edition = \"2021\"\n"
        << "publish = false\n\n"
        << "[lib]\n"
        << "name = " << RustStringLiteral(crate_name) << "\n"
        << "crate-type = [\"cdylib\", \"staticlib\", \"rlib\"]\n\n"
        << "[features]\n"
        << "default = []\n"
        << "static-lib = []\n\n"
        << "[dependencies]\n"
        << "edk = { path = \"sdk/rust/crates/edk\" }\n\n"
        << "[profile.release]\n"
        << "opt-level = 3\n"
        << "lto = \"thin\"\n"
        << "codegen-units = 1\n"
        << "strip = \"symbols\"\n";
    out.close();
}

void WriteBuildRs(const fs::path& root) {
    auto out = OpenOutput(root / L"build.rs");
    out << R"rs(use std::env;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");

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
)rs";
    out.close();
}

void WriteBuildPs1(const fs::path& root,
                   std::string_view binary_name,
                   std::string_view crate_name,
                   std::string_view iso_prefix,
                   std::string_view notify_symbol,
                   const std::vector<std::string>& component_export_symbols) {
    constexpr std::string_view default_target =
        sizeof(void*) == 4 ? "i686-pc-windows-msvc" : "x86_64-pc-windows-msvc";

    auto out = OpenOutput(root / L"build.ps1");
    out << "\xEF\xBB\xBF"
        << "param(\n"
        << "    [string]$Target = \"" << default_target << "\",\n"
        << "    [string]$OutDir = \"\",\n"
        << "    [string]$TargetDir = \"\",\n"
        << "    [string]$RustRoot = \"\"\n"
        << ")\n\n"
        << "$ErrorActionPreference = \"Stop\"\n\n"
        << "function Resolve-Python {\n"
        << "    $candidates = @(\n"
        << "        @{ Exe = \"python\";  Prefix = @() },\n"
        << "        @{ Exe = \"py\";      Prefix = @(\"-3\") },\n"
        << "        @{ Exe = \"python3\"; Prefix = @() }\n"
        << "    )\n"
        << "    foreach ($c in $candidates) {\n"
        << "        $cmd = Get-Command $c.Exe -ErrorAction SilentlyContinue\n"
        << "        if (-not $cmd) { continue }\n"
        << "        try {\n"
        << "            $checkArgs = @($c.Prefix) + @(\"-c\", \"import sys; print(sys.version_info[0])\")\n"
        << "            $ver = & $cmd.Source @checkArgs 2>$null\n"
        << "            if ($LASTEXITCODE -eq 0 -and ($ver | Out-String).Trim() -eq \"3\") {\n"
        << "                return @{ Exe = $cmd.Source; Prefix = $c.Prefix }\n"
        << "            }\n"
        << "        } catch { }\n"
        << "    }\n"
        << "    throw \"未找到可用的 Python 3（已检查 python / py -3 / python3）。静态库符号隔离依赖 Python 3 与 Rust llvm-tools，请安装 Python 3（https://www.python.org/downloads/）并确保加入 PATH。\"\n"
        << "}\n\n"
        << "if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {\n"
        << "    $cargoHomeDir = if ($RustRoot) { Join-Path $RustRoot 'cargo' } elseif ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $HOME '.cargo' }\n"
        << "    $candidateBin = Join-Path $cargoHomeDir 'bin'\n"
        << "    if (Test-Path (Join-Path $candidateBin 'cargo.exe')) {\n"
        << "        if ($RustRoot -and -not $env:RUSTUP_HOME) { $env:RUSTUP_HOME = Join-Path $RustRoot 'rustup' }\n"
        << "        if (-not $env:CARGO_HOME) { $env:CARGO_HOME = $cargoHomeDir }\n"
        << "        $env:Path = \"$candidateBin;$env:Path\"\n"
        << "    }\n"
        << "}\n\n"
        << "$pythonInfo = Resolve-Python\n"
        << "$isolateScript = Join-Path $PSScriptRoot \"sdk\\rust\\tools\\isolate_staticlib.py\"\n"
        << "if (-not (Test-Path -LiteralPath $isolateScript)) {\n"
        << "    throw \"缺少静态库符号隔离脚本: $isolateScript\"\n"
        << "}\n\n"
        << "if ([string]::IsNullOrWhiteSpace($OutDir)) {\n"
        << "    $OutDir = Join-Path $PSScriptRoot \"out\"\n"
        << "}\n"
        << "if ([string]::IsNullOrWhiteSpace($TargetDir)) {\n"
        << "    $TargetDir = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { Join-Path $PSScriptRoot \"target\" }\n"
        << "}\n"
        << "New-Item -ItemType Directory -Force -Path $OutDir, $TargetDir | Out-Null\n"
        << "$OutDir = (Resolve-Path -LiteralPath $OutDir).Path\n"
        << "$TargetDir = (Resolve-Path -LiteralPath $TargetDir).Path\n"
        << "$env:CARGO_TARGET_DIR = $TargetDir\n\n"
        << "# 仅为目标三元组开启静态 CRT（+crt-static），避免影响宿主 proc-macro（edk-macros）。\n"
        << "$env:CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS = \"-C target-feature=+crt-static\"\n"
        << "$env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS = \"-C target-feature=+crt-static\"\n\n"
        << "$isLinux = $Target -like \"*-linux-*\"\n";
    if (component_export_symbols.empty()) {
        out << "$extraPublicSymbols = @()\n\n";
    } else {
        out << "$extraPublicSymbols = @(\n";
        for (std::size_t i = 0; i < component_export_symbols.size(); ++i) {
            out << "    '" << component_export_symbols[i] << "'"
                << (i + 1 < component_export_symbols.size() ? "," : "") << "\n";
        }
        out << ")\n\n";
    }
    out << "Push-Location $PSScriptRoot\n"
        << "try {\n"
        << "    $fnePath = \"\"\n"
        << "    if (-not $isLinux) {\n"
        << "        Write-Host \"=== Building dynamic " << binary_name << ".fne ($Target) ===\"\n"
        << "        & cargo rustc --release --target $Target --lib --crate-type cdylib\n"
        << "        if ($LASTEXITCODE -ne 0) { throw \"cdylib 构建失败 ($Target)\" }\n"
        << "        $dllPath = Join-Path $TargetDir \"$Target\\release\\" << crate_name << ".dll\"\n"
        << "        $fnePath = Join-Path $OutDir \"" << binary_name << ".fne\"\n"
        << "        Copy-Item -Force $dllPath $fnePath\n"
        << "    }\n\n"
        << "    $rawStatic = if ($isLinux) { \"lib" << crate_name << ".a\" } else { \"" << crate_name << ".lib\" }\n"
        << "    $staticName = if ($isLinux) { \"lib" << binary_name << "_static.a\" } else { \"" << binary_name << "_static.lib\" }\n"
        << "    Write-Host \"=== Building static $staticName ($Target) ===\"\n"
        << "    & cargo rustc --release --target $Target --features static-lib --lib --crate-type staticlib\n"
        << "    if ($LASTEXITCODE -ne 0) { throw \"staticlib 构建失败 ($Target)\" }\n"
        << "    $libPath = Join-Path $TargetDir \"$Target\\release\\$rawStatic\"\n"
        << "    $staticOut = Join-Path $OutDir $staticName\n\n"
        << "    Write-Host \"=== Isolating staticlib symbols ($staticName) ===\"\n"
        << "    $isoArgs = @(\n"
        << "        \"-B\",\n"
        << "        $isolateScript,\n"
        << "        $libPath,\n"
        << "        $staticOut,\n"
        << "        \"--target\", $Target,\n"
        << "        \"--prefix\", \"__edk_" << iso_prefix << "_\",\n"
        << "        \"--commands-tsv\", (Join-Path $PSScriptRoot \"commands.tsv\"),\n"
        << "        \"--public-symbol\", '" << notify_symbol << "'\n"
        << "    )\n"
        << "    foreach ($sym in $extraPublicSymbols) {\n"
        << "        $isoArgs += @(\"--public-symbol\", $sym)\n"
        << "    }\n"
        << "    $pyArgs = @($pythonInfo.Prefix) + $isoArgs\n"
        << "    & $pythonInfo.Exe @pyArgs\n"
        << "    if ($LASTEXITCODE -ne 0) {\n"
        << "        throw \"静态库符号隔离失败 ($Target)；如提示缺少 rust-objcopy，请先运行: rustup component add llvm-tools\"\n"
        << "    }\n\n"
        << "    Write-Host \"构建完成:\"\n"
        << "    if (-not $isLinux) {\n"
        << "        Write-Host \"  FNE : $fnePath\"\n"
        << "    }\n"
        << "    Write-Host \"  LIB : $staticOut\"\n"
        << "} finally {\n"
        << "    Pop-Location\n"
        << "}\n";
    out.close();
}

void WriteRustReadme(const fs::path& root,
                     std::string_view binary_name,
                     std::string_view crate_name,
                     const abi::lib_info& library) {
    constexpr std::string_view arch = sizeof(void*) == 4 ? "x86" : "x64";
    constexpr std::string_view triple =
        sizeof(void*) == 4 ? "i686-pc-windows-msvc" : "x86_64-pc-windows-msvc";

    auto out = OpenOutput(root / L"README.md");
    out << "# " << binary_name << " Rust 支持库工程 (edk-rs)\n\n"
        << "本工程由 `fne-scaffold` 自动生成，使用内嵌 Rust `edk-rs` SDK（位于 `sdk/rust/`），"
        << "支持一套源码同时编译动态支持库 `" << binary_name << ".fne`（仅导出无修饰 `GetNewInf`）、"
        << "静态支持库 `" << binary_name << "_static.lib` 以及 Rust `rlib`。\n\n"
        << "## 目录结构\n\n"
        << "- `Cargo.toml`：独立 Cargo 工作区与包清单（`crate` 名 `" << crate_name
        << "`，`crate-type = [\"cdylib\", \"staticlib\", \"rlib\"]`，含 `static-lib` feature）。\n"
        << "- `sdk/rust/`：随工程打包的离线 `edk-abi` / `edk-macros` / `edk` 源码与 `tools/isolate_staticlib.py` 静态库符号隔离脚本，无需联网下载依赖。\n"
        << "- `src/lib.rs`：通过 `edk::edk_scaffold_library!` 声明库身份（UTF-8）、分类、依赖库与宿主通知。\n"
        << "- `src/commands/`：每条命令一个 `.rs` 文件（共 " << library.m_nCmdCount
        << " 条）；标准签名命令使用强类型 `#[edk::edk_cmd]`，特殊 ABI 协议命令使用 `edk::edk_raw_cmd!`。\n"
        << "- `src/types/`：每个数据类型一个 `.rs` 文件（共 " << library.m_nDataTypeCount
        << " 个），使用 `edk_host_public_props!` / `edk_unit_prop!` / `edk_event2!` / `edk_unit_stubs!` 精简声明。\n"
        << "- `src/constants.rs`：支持库常量表（共 " << library.m_nLibConstCount << " 个），一行一条 `edk_const_*!`。\n"
        << "- `commands.tsv`：命令编号、名称、原符号、生成符号与源码路径对照表。\n"
        << "- `build.rs` / `build.ps1`：一键构建脚本（目标平台 `" << arch << "` / `" << triple << "`，自动对静态库做 Rust 内部符号隔离）。\n\n"
        << "## 构建方式\n\n"
        << "直接运行自带的 PowerShell 脚本（需已安装 Python 3 与 `rustup component add llvm-tools`）：\n\n"
        << "~~~powershell\n"
        << ".\\build.ps1\n"
        << "~~~\n\n"
        << "`build.ps1` 会先构建动态 `" << binary_name << ".fne` 与原始静态库，再调用 `sdk\\rust\\tools\\isolate_staticlib.py` 将 Rust `std`/`core`/`alloc` 等内部符号隔离为库专属前缀，仅保留命令、宿主通知与组件 `GetInterface` 公开符号，避免与 `ert_static.lib` 或其它 Rust 静态支持库链接冲突。\n\n"
        << "如需手动编译原始产物（为目标三元组开启静态 CRT `+crt-static`）：\n\n"
        << "~~~powershell\n"
        << "$env:CARGO_TARGET_" << (sizeof(void*) == 4 ? "I686" : "X86_64")
        << "_PC_WINDOWS_MSVC_RUSTFLAGS = \"-C target-feature=+crt-static\"\n"
        << "cargo rustc --release --target " << triple << " --lib --crate-type cdylib\n"
        << "cargo rustc --release --target " << triple << " --features static-lib --lib --crate-type staticlib\n"
        << "~~~\n\n"
        << "产物将输出至 `out\\" << binary_name << ".fne` 与 `out\\" << binary_name << "_static.lib`。\n\n"
        << "## 开发提示\n\n"
        << "- 在 `src/commands/*.rs` 的 `implement` 函数中补齐业务逻辑；强类型命令直接读写 Rust 参数并返回值，raw 命令使用 `edk::marshal`。\n"
        << "- 实现可视化窗口组件时，将对应 `src/types/*.rs` 中的 `edk::edk_unit_stubs!` 替换为 `edk::edk_unit_interface!`，"
        << "配合 `edk::ui::wrap_hwnd_or_fallback_with_id` 与 `edk::ui::win32::attach_child_reflection` 封装原生 Win32 控件。\n"
        << "- 如需附带工具箱位图资源，创建 `res/library.rc` 后 `build.rs` 会自动调用 `rc.exe` 链接进 `.fne`。\n";
    out.close();
}

void WriteLibRs(const fs::path& root,
                const abi::lib_info& library,
                const Symbols& symbols,
                std::string_view original_deps,
                const TypesSummary& types,
                const CommandsSummary& commands) {
    constexpr auto unsupported =
        abi::LibState::LibInfo2 | abi::LibState::IdePlugin | abi::LibState::HasSuperTemplate;
    const auto flags = static_cast<abi::LibState>(abi::Raw(library.m_dwState) & ~abi::Raw(unsupported));
    const auto merged_deps = CollectMergedDependentLibs(original_deps, library.m_nLanguage);
    const auto lang = library.m_nLanguage;

    auto out = OpenOutput(root / L"src" / L"lib.rs");
    out << "//! 支持库入口与元数据注册（用于构建动态 .fne 与静态 _static.lib）。\n\n"
        << "pub mod commands;\n"
        << "pub mod constants;\n"
        << "pub mod types;\n\n"
        << "edk::edk_scaffold_library! {\n"
        << "    notify_name: " << RustStringLiteral(symbols.notify) << ",\n"
        << "    guid: " << RustLit(library.m_szGuid, lang) << ",\n"
        << "    name: " << RustLit(library.m_szName, lang) << ",\n"
        << "    version: (" << library.m_nMajorVersion << ", " << library.m_nMinorVersion
        << ", " << library.m_nBuildNumber << "),\n";

    out << "    rq_sys_ver: (6, 0),\n";

    const auto optField = [&](std::string_view key, const char* raw) {
        const auto s = DecodedStr(raw, lang);
        if (!s.empty()) out << "    " << key << ": " << RustStringLiteral(s) << ",\n";
    };

    optField("explain", library.m_szExplain);
    if (abi::Raw(flags) != abi::os_win) {
        out << "    state: " << RustLibFlags(flags, "edk::abi::") << ",\n";
    }
    optField("author", library.m_szAuthor);
    optField("zip_code", library.m_szZipCode);
    optField("address", library.m_szAddress);
    optField("photo", library.m_szPhoto);
    optField("fax", library.m_szFax);
    optField("email", library.m_szEmail);
    optField("home_page", library.m_szHomePage);
    optField("other", library.m_szOther);

    if (!merged_deps.empty()) {
        out << "    depend_libs: [";
        for (std::size_t i = 0; i < merged_deps.size(); ++i) {
            if (i > 0) out << ", ";
            out << RustStringLiteral(merged_deps[i]);
        }
        out << "],\n";
    }

    if (library.m_szzDependFiles && *library.m_szzDependFiles) {
        const auto dep_files = DecodeText(ReadStringList(library.m_szzDependFiles), lang);
        if (!dep_files.empty()) {
            out << "    depend_files: " << RustStringLiteral(dep_files) << ",\n";
        }
    }

    if (library.m_nCategoryCount > 0) {
        const auto raw_cats =
            DecodeText(ReadStringList(library.m_szzCategory, library.m_nCategoryCount), lang);
        out << "    categories: (" << library.m_nCategoryCount << ", " << RustStringLiteral(raw_cats) << "),\n";
    }
    if (!commands.items.empty()) {
        out << "    commands: commands::COMMANDS,\n";
        if (commands.any_text_defaults) {
            out << "    init_commands: commands::init_text_defaults,\n";
        }
    }
    if (library.m_nLibConstCount > 0) {
        out << "    constants: constants::CONSTANTS,\n";
    }
    if (!types.items.empty()) {
        out << "    data_types: types::TYPES,\n";
        if (types.any_text_defaults) {
            out << "    init_types: types::init_text_defaults,\n";
        }
    }
    out << "}\n";
    out.close();
}

} // namespace

void WriteRustProject(const fs::path& source,
                      const fs::path& destination,
                      const fs::path& rust_sdk,
                      const abi::lib_info& library,
                      const Symbols& symbols,
                      std::string_view dependencies) {
    StagingDirectory project(destination);
    const auto& root = project.path();

    fs::create_directories(root / L"src");
    CopyDirectorySkippingBuildArtifacts(rust_sdk, root / L"sdk" / L"rust");

    const std::string binary_name = BinaryStem(source);
    const std::string stem = SymbolStem(binary_name);
    const std::string rust_stem = MakeRustIdent(stem, "edk_lib");
    const std::string crate_name = MakeRustCrateName(binary_name);

    std::unordered_set<std::string> used_export_symbols;
    used_export_symbols.insert(symbols.notify);
    for (const auto& cmd : symbols.commands) used_export_symbols.insert(cmd.function);

    const auto owners = ComputeCommandOwners(library);
    const auto types = WriteTypesDir(root, library, rust_stem, used_export_symbols);
    const auto commands = WriteCommandsDir(root, library, symbols, owners, types.items, stem);
    WriteConstantsRs(root, library);
    WriteLibRs(root, library, symbols, dependencies, types, commands);
    WriteCargoToml(root, crate_name, library);
    WriteBuildRs(root);
    WriteBuildPs1(root, binary_name, crate_name, LowerAscii(rust_stem), symbols.notify,
                  types.component_export_symbols);
    WriteRustReadme(root, binary_name, crate_name, library);

    project.Publish();
}

} // namespace fne_scaffold
