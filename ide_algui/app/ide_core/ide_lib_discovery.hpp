#pragma once

#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_settings.hpp"

#include <edk/lib_package.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

struct DiscoveredLibFile {
    std::string file_name;
    std::string path_utf8;
    std::string stem_lower;
    bool        is_com = false;
    bool        from_project_dir = false;
};

namespace detail {

inline std::string lower_ascii_str(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

inline std::string strip_trailing_seps(std::string s) {
    while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
#ifdef _WIN32
        if (s.size() == 3 && s[1] == ':') break;
#endif
        s.pop_back();
    }
    return s;
}

inline int native_lib_ext_rank(std::string_view ext_lower, bool include_posix_exts) noexcept {
    // Same-directory priority: .fnl before .fne (matches original e.exe 5.9 4602E0 and easycl).
    if (ext_lower == ".fnl") return 0;
    if (ext_lower == ".fne") return 1;
    if (include_posix_exts) {
        if (ext_lower == ".so") return 2;
        if (ext_lower == ".fnr") return 3;
    }
    return -1;
}

} // namespace detail

inline bool are_same_directory_path(std::string_view a_utf8, std::string_view b_utf8) {
    if (a_utf8.empty() && b_utf8.empty()) return true;
    if (a_utf8.empty() || b_utf8.empty()) return false;
    namespace fs = std::filesystem;
    const fs::path pa = utf8_to_fs_path(std::string(a_utf8));
    const fs::path pb = utf8_to_fs_path(std::string(b_utf8));
    std::error_code ec;
    const bool a_exists = fs::exists(pa, ec) && !ec;
    ec.clear();
    const bool b_exists = fs::exists(pb, ec) && !ec;
    if (a_exists && b_exists) {
        ec.clear();
        const bool eq = fs::equivalent(pa, pb, ec);
        if (!ec) return eq;
    }
    std::string na = detail::strip_trailing_seps(fs_path_to_utf8(pa.lexically_normal()));
    std::string nb = detail::strip_trailing_seps(fs_path_to_utf8(pb.lexically_normal()));
#ifdef _WIN32
    return detail::lower_ascii_str(na) == detail::lower_ascii_str(nb);
#else
    return na == nb;
#endif
}

inline bool are_same_fs_path(std::string_view a_utf8, std::string_view b_utf8) {
    return are_same_directory_path(a_utf8, b_utf8);
}

inline std::vector<DiscoveredLibFile> discover_directory_libraries(
    const std::string& dir_utf8,
    bool from_project_dir,
    bool skip_core,
    bool include_com,
    bool include_posix_exts,
    const std::unordered_set<std::string>& excluded_stems = {},
    const std::function<bool(const std::string& path_utf8)>& accept_native = {},
    std::string_view package_arch_subdir = "win32") {
    std::vector<DiscoveredLibFile> out;
    if (dir_utf8.empty()) return out;

    namespace fs = std::filesystem;
    const fs::path root = utf8_to_fs_path(dir_utf8);
    std::error_code ec;
    if (!fs::is_directory(root, ec) || ec) return out;

    struct NativeCand {
        std::string file_name;
        std::string file_name_lower;
        std::string path_utf8;
        std::string stem_lower;
        int         rank = 0;
    };
    struct ComCand {
        std::string file_name;
        std::string file_name_lower;
        std::string path_utf8;
        std::string stem_lower;
    };

    std::vector<NativeCand> native_cands;
    std::vector<ComCand> com_cands;

    auto collect_native = [&](const fs::path& p) {
        const std::string ext_low = detail::lower_ascii_str(fs_path_to_utf8(p.extension()));
        const int rank = detail::native_lib_ext_rank(ext_low, include_posix_exts);
        if (rank >= 0) {
            NativeCand c;
            c.file_name = fs_path_to_utf8(p.filename());
            c.file_name_lower = detail::lower_ascii_str(c.file_name);
            c.path_utf8 = fs_path_to_utf8(p);
            c.stem_lower = normalize_core_aware_lib_stem(c.file_name);
            c.rank = rank;
            native_cands.push_back(std::move(c));
        }
    };

    // 1. Direct flat files in `root` (e.g. `<project>/lib/` or legacy `lib/win32`)
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        const fs::path p = entry.path();
        const std::string ext_low = detail::lower_ascii_str(fs_path_to_utf8(p.extension()));
        const int rank = detail::native_lib_ext_rank(ext_low, include_posix_exts);
        if (rank >= 0) {
            collect_native(p);
        } else if (include_com && (ext_low == ".npk" || ext_low == ".opk")) {
            ComCand c;
            c.file_name = fs_path_to_utf8(p.filename());
            c.file_name_lower = detail::lower_ascii_str(c.file_name);
            c.path_utf8 = fs_path_to_utf8(p);
            c.stem_lower = normalize_core_aware_lib_stem(c.file_name);
            com_cands.push_back(std::move(c));
        }
    }

    // 2. Canonical per-package directories (`<root>/<pkg>/native/<package_arch_subdir>/`)
    if (!package_arch_subdir.empty()) {
        for (const auto& pkg_bin : edk::pkg::scan_package_native_binaries(
                 root, package_arch_subdir, include_posix_exts)) {
            collect_native(pkg_bin);
        }
    }

    std::sort(native_cands.begin(), native_cands.end(), [](const NativeCand& a, const NativeCand& b) {
        if (a.stem_lower != b.stem_lower) return a.stem_lower < b.stem_lower;
        if (a.rank != b.rank) return a.rank < b.rank;
        if (a.file_name_lower != b.file_name_lower) return a.file_name_lower < b.file_name_lower;
        return a.path_utf8 < b.path_utf8;
    });

    std::unordered_set<std::string> seen_stems;
    for (auto& c : native_cands) {
        if (c.stem_lower.empty()) continue;
        if (skip_core && is_core_lib_stem(c.file_name)) continue;
        if (excluded_stems.find(c.stem_lower) != excluded_stems.end()) continue;
        if (seen_stems.find(c.stem_lower) != seen_stems.end()) continue;
        if (accept_native && !accept_native(c.path_utf8)) continue;
        seen_stems.insert(c.stem_lower);
        DiscoveredLibFile item;
        item.file_name = std::move(c.file_name);
        item.path_utf8 = std::move(c.path_utf8);
        item.stem_lower = std::move(c.stem_lower);
        item.is_com = false;
        item.from_project_dir = from_project_dir;
        out.push_back(std::move(item));
    }

    std::sort(com_cands.begin(), com_cands.end(), [](const ComCand& a, const ComCand& b) {
        if (a.file_name_lower != b.file_name_lower) return a.file_name_lower < b.file_name_lower;
        return a.path_utf8 < b.path_utf8;
    });
    for (auto& c : com_cands) {
        DiscoveredLibFile item;
        item.file_name = std::move(c.file_name);
        item.path_utf8 = std::move(c.path_utf8);
        item.stem_lower = std::move(c.stem_lower);
        item.is_com = true;
        item.from_project_dir = from_project_dir;
        out.push_back(std::move(item));
    }

    return out;
}

inline std::vector<DiscoveredLibFile> discover_project_fallback_libraries(
    const std::string& project_dir_utf8,
    const std::string& lib_dir_utf8,
    const std::unordered_set<std::string>& lib_stems,
    const std::function<bool(const std::string& path_utf8)>& accept_native = {},
    bool include_posix_exts = false,
    std::string_view package_arch_subdir = "win32") {
    if (project_dir_utf8.empty()) return {};
    if (!lib_dir_utf8.empty() && are_same_directory_path(project_dir_utf8, lib_dir_utf8)) {
        return {};
    }
    return discover_directory_libraries(
        project_dir_utf8,
        /*from_project_dir=*/true,
        /*skip_core=*/true,
        /*include_com=*/false,
        include_posix_exts,
        lib_stems,
        accept_native,
        package_arch_subdir);
}

} // namespace easycore_ide::core
