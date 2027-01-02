#pragma once

// 支持库目录解析器：优先查找 libs/<name>/{lib.meta.json, native/<target>/, android/}
// 与 sysroot/<target>/，兼容回退旧的扁平目录与 lib/<arch>/、static_lib/<target>/ 布局。

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace edk::pkg {

inline constexpr std::string_view kLibsDirName    = "libs";
inline constexpr std::string_view kNativeDirName  = "native";
inline constexpr std::string_view kAndroidDirName = "android";
inline constexpr std::string_view kSysrootDirName = "sysroot";
inline constexpr std::string_view kMetaFileName   = "lib.meta.json";

[[nodiscard]] inline bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

[[nodiscard]] inline std::string lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

[[nodiscard]] inline std::filesystem::path utf8_to_path(std::string_view utf8) {
    if (utf8.empty()) return {};
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

[[nodiscard]] inline std::string path_to_utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] inline std::string strip_lib_extension(std::string_view name) {
    // Strip trailing .fne / .fnl / .fnr / .so / .dll (ASCII case-insensitive).
    for (std::string_view ext : {".fne", ".fnl", ".fnr", ".so", ".dll"}) {
        if (name.size() > ext.size() &&
            iequals_ascii(name.substr(name.size() - ext.size()), ext)) {
            return std::string(name.substr(0, name.size() - ext.size()));
        }
    }
    return std::string(name);
}

[[nodiscard]] inline bool has_explicit_extension(std::string_view name) noexcept {
    const std::size_t dot = name.rfind('.');
    return dot != std::string_view::npos && dot > 0 && dot + 1 < name.size();
}

// Locate `<libs_root>/<stem>` returning the real on-disk directory name (ASCII case-insensitive).
[[nodiscard]] inline std::filesystem::path find_package_dir(
    const std::filesystem::path& libs_root,
    std::string_view stem) {
    namespace fs = std::filesystem;
    if (libs_root.empty() || stem.empty()) return {};
    std::error_code ec;
    if (!fs::is_directory(libs_root, ec) || ec) return {};

#ifndef _WIN32
    const fs::path direct = libs_root / utf8_to_path(stem);
    if (fs::is_directory(direct, ec) && !ec) {
        return direct;
    }
    ec.clear();
#endif
    for (const auto& entry : fs::directory_iterator(libs_root, ec)) {
        if (ec) break;
        std::error_code dec;
        if (!entry.is_directory(dec) || dec) continue;
        if (iequals_ascii(path_to_utf8(entry.path().filename()), stem)) {
            return entry.path();
        }
    }
    return {};
}

// Locate a file inside `dir` returning its real on-disk filename (ASCII case-insensitive).
[[nodiscard]] inline std::filesystem::path find_file_in_dir_ci(
    const std::filesystem::path& dir,
    std::string_view filename) {
    namespace fs = std::filesystem;
    if (dir.empty() || filename.empty()) return {};
    std::error_code ec;
    if (!fs::is_directory(dir, ec) || ec) return {};

#ifndef _WIN32
    const fs::path direct = dir / utf8_to_path(filename);
    if (fs::is_regular_file(direct, ec) && !ec) {
        return direct;
    }
    ec.clear();
#endif
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        if (iequals_ascii(path_to_utf8(entry.path().filename()), filename)) {
            return entry.path();
        }
    }
    return {};
}

// Probe `<dir>/<stem>.fnl` then `<dir>/<stem>.fne` (or explicit filename if extension present).
[[nodiscard]] inline std::filesystem::path probe_fne_in_flat_dir(
    const std::filesystem::path& dir,
    std::string_view stem_or_filename,
    bool include_posix_so = false) {
    if (dir.empty() || stem_or_filename.empty()) return {};
    if (has_explicit_extension(stem_or_filename)) {
        return find_file_in_dir_ci(dir, stem_or_filename);
    }
    const std::string stem(stem_or_filename);
    if (auto p = find_file_in_dir_ci(dir, stem + ".fnl"); !p.empty()) return p;
    if (auto p = find_file_in_dir_ci(dir, stem + ".fne"); !p.empty()) return p;
    if (include_posix_so) {
        if (auto p = find_file_in_dir_ci(dir, "lib" + stem + ".so"); !p.empty()) return p;
        if (auto p = find_file_in_dir_ci(dir, stem + ".so"); !p.empty()) return p;
    }
    return {};
}

// Returns true if `dir` uses the canonical one-directory-per-library layout (`libs/<pkg>/...`).
[[nodiscard]] inline bool is_package_libs_root(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    if (dir.empty()) return false;
    std::error_code ec;
    if (!fs::is_directory(dir, ec) || ec) return false;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        std::error_code dec;
        if (!entry.is_directory(dec) || dec) continue;
        const fs::path pkg = entry.path();
        if (fs::is_directory(pkg / utf8_to_path(kNativeDirName), dec) && !dec) return true;
        dec.clear();
        if (fs::is_regular_file(pkg / utf8_to_path(kMetaFileName), dec) && !dec) return true;
    }
    return false;
}

// Locate a library binary (`.fnl`/`.fne`, or `.so` when `include_posix_so`) from `root`,
// where `root` may be:
//   1. `<install_root>/libs`          (canonical package root)
//   2. `<install_root>`               (containing `libs/` or legacy `lib/<arch>/`)
//   3. `<libs>/<pkg>`                 (single package directory)
//   4. Flat directory                 (`ToBeDel/`, `lib/win32`, `<project>/lib/`)
[[nodiscard]] inline std::filesystem::path find_fne_in_root(
    const std::filesystem::path& root,
    std::string_view stem_or_filename,
    std::string_view arch_subdir = "win32",
    bool include_posix_so = false) {
    namespace fs = std::filesystem;
    if (root.empty() || stem_or_filename.empty()) return {};
    const std::string stem = strip_lib_extension(stem_or_filename);
    const fs::path arch = utf8_to_path(arch_subdir);

    // 1. Canonical `<root>/<stem>/native/<arch>/<stem>.{fnl,fne}` (`root` == `libs/`)
    if (auto pkg = find_package_dir(root, stem); !pkg.empty()) {
        if (auto hit = probe_fne_in_flat_dir(pkg / utf8_to_path(kNativeDirName) / arch,
                                             stem_or_filename, include_posix_so);
            !hit.empty()) {
            return hit;
        }
    }

    // 2. Canonical `<root>/libs/<stem>/native/<arch>/<stem>.{fnl,fne}` (`root` == `<install_root>`)
    {
        std::error_code ec;
        const fs::path libs = root / utf8_to_path(kLibsDirName);
        if (fs::is_directory(libs, ec) && !ec) {
            if (auto pkg = find_package_dir(libs, stem); !pkg.empty()) {
                if (auto hit = probe_fne_in_flat_dir(pkg / utf8_to_path(kNativeDirName) / arch,
                                                     stem_or_filename, include_posix_so);
                    !hit.empty()) {
                    return hit;
                }
            }
        }
    }

    // 3. Single package directory `<root>/native/<arch>/<stem>.{fnl,fne}`
    {
        std::error_code ec;
        const fs::path native_arch = root / utf8_to_path(kNativeDirName) / arch;
        if (fs::is_directory(native_arch, ec) && !ec) {
            if (auto hit = probe_fne_in_flat_dir(native_arch, stem_or_filename, include_posix_so);
                !hit.empty()) {
                return hit;
            }
        }
    }

    // 4. Flat directory fallback (`<root>/<stem>.{fnl,fne}`)
    if (auto hit = probe_fne_in_flat_dir(root, stem_or_filename, include_posix_so); !hit.empty()) {
        return hit;
    }

    // 5. Legacy `<root>/lib/<arch>/<stem>.{fnl,fne}` or `<root>/<arch>/<stem>.{fnl,fne}`
    if (!arch_subdir.empty()) {
        if (auto hit = probe_fne_in_flat_dir(root / "lib" / arch, stem_or_filename, include_posix_so);
            !hit.empty()) {
            return hit;
        }
        if (auto hit = probe_fne_in_flat_dir(root / arch, stem_or_filename, include_posix_so);
            !hit.empty()) {
            return hit;
        }
    }

    return {};
}

// Check whether `dir` (libs root, install root, or flat dir) provides core `ert.fne`.
[[nodiscard]] inline bool has_core_ert(
    const std::filesystem::path& dir,
    std::string_view arch_subdir = "win32") {
    return !find_fne_in_root(dir, "ert.fne", arch_subdir, false).empty();
}

// Locate canonical `<install_root>/libs/<stem>/native/<target_subdir>/<archive>`,
// falling back to `<install_root>/static_lib/<target_subdir>/<archive>`.
[[nodiscard]] inline std::filesystem::path find_static_lib(
    const std::filesystem::path& install_root,
    std::string_view stem,
    std::string_view target_subdir,
    bool windows_msvc_naming) {
    namespace fs = std::filesystem;
    if (install_root.empty() || stem.empty() || target_subdir.empty()) return {};
    const std::string clean_stem = strip_lib_extension(stem);
    const std::string archive_name = windows_msvc_naming
        ? (clean_stem + "_static.lib")
        : ("lib" + clean_stem + "_static.a");
    const fs::path target = utf8_to_path(target_subdir);

    // 1. Canonical: <install_root>/libs/<stem>/native/<target>/<archive>
    if (auto pkg = find_package_dir(install_root / utf8_to_path(kLibsDirName), clean_stem); !pkg.empty()) {
        if (auto hit = find_file_in_dir_ci(pkg / utf8_to_path(kNativeDirName) / target, archive_name);
            !hit.empty()) {
            return hit;
        }
    }

    // 2. Fallback: <install_root>/static_lib/<target>/<archive>
    return find_file_in_dir_ci(install_root / "static_lib" / target, archive_name);
}

// Locate optional `<stem>_static.res` (e.g. `win32_static.res`).
[[nodiscard]] inline std::filesystem::path find_static_res(
    const std::filesystem::path& install_root,
    std::string_view stem,
    std::string_view target_subdir) {
    namespace fs = std::filesystem;
    if (install_root.empty() || stem.empty() || target_subdir.empty()) return {};
    const std::string clean_stem = strip_lib_extension(stem);
    const std::string res_name = clean_stem + "_static.res";
    const fs::path target = utf8_to_path(target_subdir);

    if (auto pkg = find_package_dir(install_root / utf8_to_path(kLibsDirName), clean_stem); !pkg.empty()) {
        if (auto hit = find_file_in_dir_ci(pkg / utf8_to_path(kNativeDirName) / target, res_name);
            !hit.empty()) {
            return hit;
        }
    }
    return find_file_in_dir_ci(install_root / "static_lib" / target, res_name);
}

// Locate Android library bundle directory (`libs/<stem>/android`, fallback `lib/android/<stem>`).
[[nodiscard]] inline std::filesystem::path find_android_bundle_dir(
    const std::filesystem::path& install_root,
    std::string_view stem) {
    namespace fs = std::filesystem;
    if (install_root.empty() || stem.empty()) return {};
    const std::string clean_stem = strip_lib_extension(stem);
    std::error_code ec;

    if (auto pkg = find_package_dir(install_root / utf8_to_path(kLibsDirName), clean_stem); !pkg.empty()) {
        const fs::path candidate = pkg / utf8_to_path(kAndroidDirName);
        if (fs::is_directory(candidate, ec) && !ec) return candidate;
    }

    ec.clear();
    const fs::path legacy = install_root / "lib" / utf8_to_path(kAndroidDirName) / utf8_to_path(clean_stem);
    if (fs::is_directory(legacy, ec) && !ec) return legacy;
    return {};
}

// Locate toolchain OS sysroot directory (`sysroot/<target>`, fallback `static_lib/<target>`).
[[nodiscard]] inline std::filesystem::path find_sysroot_dir(
    const std::filesystem::path& install_root,
    std::string_view target_subdir) {
    namespace fs = std::filesystem;
    if (install_root.empty() || target_subdir.empty()) return {};
    const fs::path target = utf8_to_path(target_subdir);
    std::error_code ec;

    const fs::path modern = install_root / utf8_to_path(kSysrootDirName) / target;
    if (fs::is_directory(modern, ec) && !ec) return modern;

    ec.clear();
    const fs::path legacy = install_root / "static_lib" / target;
    if (fs::is_directory(legacy, ec) && !ec) return legacy;
    return modern;
}

// Locate `lib.meta.json` for a library given either its package root (`libs/`) or a binary path
// (`libs/<pkg>/native/<arch>/<name>.fne` or flat `<dir>/<name>.fne`).
[[nodiscard]] inline std::filesystem::path find_meta_json(
    const std::filesystem::path& root_or_binary,
    std::string_view stem = {}) {
    namespace fs = std::filesystem;
    if (root_or_binary.empty()) return {};
    std::error_code ec;

    if (fs::is_directory(root_or_binary, ec) && !ec) {
        if (!stem.empty()) {
            const std::string clean = strip_lib_extension(stem);
            if (auto pkg = find_package_dir(root_or_binary, clean); !pkg.empty()) {
                const fs::path m = pkg / utf8_to_path(kMetaFileName);
                if (fs::is_regular_file(m, ec) && !ec) return m;
            }
            if (auto pkg = find_package_dir(root_or_binary / utf8_to_path(kLibsDirName), clean); !pkg.empty()) {
                const fs::path m = pkg / utf8_to_path(kMetaFileName);
                if (fs::is_regular_file(m, ec) && !ec) return m;
            }
            const fs::path named_meta = root_or_binary / utf8_to_path(clean + ".meta.json");
            if (fs::is_regular_file(named_meta, ec) && !ec) return named_meta;
        }
        const fs::path direct = root_or_binary / utf8_to_path(kMetaFileName);
        if (fs::is_regular_file(direct, ec) && !ec) return direct;
        return {};
    }

    // Binary file path (`.../libs/<pkg>/native/<arch>/<stem>.fne` or flat `<dir>/<stem>.fne`)
    const fs::path dir = root_or_binary.parent_path();
    const std::string clean = !stem.empty()
        ? strip_lib_extension(stem)
        : strip_lib_extension(path_to_utf8(root_or_binary.filename()));

    // 1. Canonical package manifest: `<pkg>/lib.meta.json` when binary is in `<pkg>/native/<arch>/`
    const fs::path parent_native = dir.parent_path();
    if (!parent_native.empty() && iequals_ascii(path_to_utf8(parent_native.filename()), kNativeDirName)) {
        const fs::path pkg_meta = parent_native.parent_path() / utf8_to_path(kMetaFileName);
        if (fs::is_regular_file(pkg_meta, ec) && !ec) return pkg_meta;
    }

    // 2. Same-dir metadata file `<dir>/<stem>.meta.json` or `<dir>/lib.meta.json`
    if (!clean.empty()) {
        const fs::path named = dir / utf8_to_path(clean + ".meta.json");
        if (fs::is_regular_file(named, ec) && !ec) return named;
    }
    const fs::path generic = dir / utf8_to_path(kMetaFileName);
    if (fs::is_regular_file(generic, ec) && !ec) return generic;
    return {};
}

// Given a library directory (`<root>/libs`, `<root>/libs/<pkg>/native/<arch>`,
// `<root>/lib/<arch>`, `<root>/lib`, or `<root>`), recover `<install_root>`.
[[nodiscard]] inline std::filesystem::path install_root_from_lib_dir(
    const std::filesystem::path& lib_directory) {
    namespace fs = std::filesystem;
    if (lib_directory.empty()) return {};
    fs::path dir = lib_directory.lexically_normal();
    if (!dir.has_filename()) dir = dir.parent_path();

    const std::string name = path_to_utf8(dir.filename());
    const fs::path parent = dir.parent_path();
    const std::string parent_name = parent.empty() ? std::string{} : path_to_utf8(parent.filename());

    // `<root>/libs` -> `<root>`
    if (iequals_ascii(name, kLibsDirName)) {
        return parent;
    }
    // `<root>/libs/<pkg>/native/<arch>` -> `<root>`
    if (!parent.empty() && iequals_ascii(parent_name, kNativeDirName)) {
        const fs::path pkg = parent.parent_path();
        const fs::path maybe_libs = pkg.parent_path();
        if (!maybe_libs.empty() && iequals_ascii(path_to_utf8(maybe_libs.filename()), kLibsDirName)) {
            return maybe_libs.parent_path();
        }
        return maybe_libs;
    }
    // Legacy `<root>/lib/win32`, `<root>/lib/win64`, `<root>/lib/linux-x64` -> `<root>`
    if (!parent.empty() && iequals_ascii(parent_name, "lib") &&
        (iequals_ascii(name, "win32") || iequals_ascii(name, "win64") || iequals_ascii(name, "linux-x64"))) {
        return parent.parent_path();
    }
    // Legacy `<root>/lib` -> `<root>`
    if (iequals_ascii(name, "lib")) {
        return parent;
    }
    // If `dir` itself is already `<install_root>` (contains `libs/` or `lib/` or `sysroot/`):
    std::error_code ec;
    if (fs::is_directory(dir / utf8_to_path(kLibsDirName), ec) ||
        fs::is_directory(dir / "lib", ec) ||
        fs::is_directory(dir / utf8_to_path(kSysrootDirName), ec)) {
        return dir;
    }
    return parent;
}

// Resolve canonical `<install_root>/libs` if present, otherwise legacy `<install_root>/lib/<arch>`.
[[nodiscard]] inline std::filesystem::path resolve_preferred_lib_dir(
    const std::filesystem::path& install_root,
    std::string_view arch_subdir = "win32") {
    namespace fs = std::filesystem;
    if (install_root.empty()) return {};
    const fs::path libs = install_root / utf8_to_path(kLibsDirName);
    if (has_core_ert(libs, arch_subdir)) {
        return libs;
    }
    std::error_code ec;
    if (fs::is_directory(libs, ec) && !ec && is_package_libs_root(libs)) {
        return libs;
    }
    return install_root / "lib" / utf8_to_path(arch_subdir);
}

// Enumerate all per-package native binaries under `<libs_root>/<pkg>/native/<arch>/`.
[[nodiscard]] inline std::vector<std::filesystem::path> scan_package_native_binaries(
    const std::filesystem::path& libs_root,
    std::string_view arch_subdir,
    bool include_posix_so = false) {
    namespace fs = std::filesystem;
    std::vector<fs::path> result;
    if (libs_root.empty() || arch_subdir.empty()) return result;
    std::error_code ec;
    if (!fs::is_directory(libs_root, ec) || ec) return result;
    const fs::path arch = utf8_to_path(arch_subdir);

    for (const auto& entry : fs::directory_iterator(libs_root, ec)) {
        if (ec) break;
        std::error_code dec;
        if (!entry.is_directory(dec) || dec) continue;
        const fs::path native_arch = entry.path() / utf8_to_path(kNativeDirName) / arch;
        if (!fs::is_directory(native_arch, dec) || dec) continue;
        std::error_code fec;
        for (const auto& f : fs::directory_iterator(native_arch, fec)) {
            if (fec) break;
            std::error_code rfe;
            if (!f.is_regular_file(rfe) || rfe) continue;
            const std::string ext = lower_ascii(path_to_utf8(f.path().extension()));
            if (ext == ".fnl" || ext == ".fne" ||
                (include_posix_so && (ext == ".so" || ext == ".fnr"))) {
                result.push_back(f.path());
            }
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

} // namespace edk::pkg
