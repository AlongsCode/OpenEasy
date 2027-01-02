#include "ide_support_libs_internal.hpp"

#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_lib_discovery.hpp"

#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <edk/lib_package.hpp>
#include <edk/platform.hpp>
#include <edk/runtime_identity.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <filesystem>
#include <vector>

namespace easycore_ide {

namespace {

namespace fs = std::filesystem;

struct MetaCatalogScanCache {
    const IdeApp* app_ptr = nullptr;
    std::string   lib_dir;
    std::string   proj_dir;
    bool          had_proj_meta = false;
};
MetaCatalogScanCache g_meta_catalog_cache;

bool project_dir_has_local_meta(const std::string& proj_dir) {
    if (proj_dir.empty()) return false;
    std::error_code ec;
    const auto pdir = core::utf8_to_fs_path(proj_dir);
    if (!fs::is_directory(pdir, ec) || ec) return false;
    if (fs::is_directory(pdir / "libs", ec) && !ec) return true;
    ec.clear();
    if (fs::is_directory(pdir / "lib", ec) && !ec) return true;
    ec.clear();
    for (const auto& entry : fs::directory_iterator(pdir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec) || ec) { ec.clear(); continue; }
        std::string name = core::fs_path_to_utf8(entry.path().filename());
        for (char& ch : name) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        if (name.ends_with(".meta.json")) return true;
    }
    return false;
}

#ifdef _WIN32
std::wstring quote_win32_arg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring out;
    out.push_back(L'"');
    size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            out.append(backslashes * 2u + 1u, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                out.append(backslashes, L'\\');
                backslashes = 0;
            }
            out.push_back(ch);
        }
    }
    if (backslashes > 0) {
        out.append(backslashes * 2u, L'\\');
    }
    out.push_back(L'"');
    return out;
}

bool invoke_sdkprobe_cli(const fs::path& sdkprobe_exe,
                         const std::vector<std::wstring>& args,
                         std::string& out_error,
                         const std::atomic<bool>* cancel_flag = nullptr,
                         uint32_t timeout_ms = 30000u) {
    std::wstring cmd = quote_win32_arg(sdkprobe_exe.wstring());
    for (const auto& a : args) {
        cmd.push_back(L' ');
        cmd += quote_win32_arg(a);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(sdkprobe_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        out_error = "无法启动 sdkprobe.exe (错误码 " + std::to_string(::GetLastError()) + ")";
        return false;
    }

    const ULONGLONG deadline = ::GetTickCount64() + static_cast<ULONGLONG>(timeout_ms);
    bool timed_out = false;
    bool cancelled = false;
    for (;;) {
        if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) {
            cancelled = true;
            ::TerminateProcess(pi.hProcess, 1u);
            ::WaitForSingleObject(pi.hProcess, 2000u);
            break;
        }
        const DWORD wait_rc = ::WaitForSingleObject(pi.hProcess, 100u);
        if (wait_rc == WAIT_OBJECT_0) break;
        if (wait_rc != WAIT_TIMEOUT) {
            out_error = "等待 sdkprobe.exe 结束失败";
            ::TerminateProcess(pi.hProcess, 1u);
            ::CloseHandle(pi.hThread);
            ::CloseHandle(pi.hProcess);
            return false;
        }
        if (::GetTickCount64() >= deadline) {
            timed_out = true;
            ::TerminateProcess(pi.hProcess, 1u);
            ::WaitForSingleObject(pi.hProcess, 2000u);
            break;
        }
    }

    DWORD exit_code = 1u;
    ::GetExitCodeProcess(pi.hProcess, &exit_code);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);

    if (cancelled) {
        out_error = "离线元数据提取已取消";
        return false;
    }
    if (timed_out) {
        out_error = "sdkprobe.exe 提取元数据超时";
        return false;
    }
    if (exit_code != 0u) {
        out_error = "sdkprobe.exe 提取元数据失败 (exit=" + std::to_string(exit_code) + ")";
        return false;
    }
    return true;
}
#endif

std::string pick_primary_sha256(
    const support_libs_detail::LibraryMetaLayout& layout,
    const std::string& primary_bin_utf8,
    const std::map<std::string, easy_libmeta::ArchBinaryFingerprint>& computed_fps) {
    if (!primary_bin_utf8.empty()) {
        for (const auto& [arch, bin_path] : layout.arch_binaries) {
            if (support_libs_detail::paths_same_lib(core::fs_path_to_utf8(bin_path), primary_bin_utf8)) {
                if (const auto it = computed_fps.find(arch); it != computed_fps.end() && !it->second.sha256.empty()) {
                    return it->second.sha256;
                }
            }
        }
    }
    if (const auto it = computed_fps.find("win32"); it != computed_fps.end() && !it->second.sha256.empty()) {
        return it->second.sha256;
    }
    for (const auto& [arch, fp] : computed_fps) {
        if (!fp.sha256.empty()) return fp.sha256;
    }
    return {};
}

std::string normalize_guid_key(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == '{' || c == '}' || c == '-' || c == ' ' || c == '\t') continue;
        if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
        else out.push_back(c);
    }
    return out;
}

bool verify_meta_guid_against_cache(const fs::path& cache_path, const easy_libmeta::LibraryMeta& meta) {
    if (meta.guid.empty()) return true;
    easy_libmeta::MetaCacheDocument cached{};
    if (!easy_libmeta::load_meta_cache_file(cache_path, cached)) return false;
    const std::string meta_key = normalize_guid_key(meta.guid);
    if (!cached.guid.empty() && normalize_guid_key(cached.guid) != meta_key) {
        return false;
    }
    for (const auto& [arch, fp] : cached.arches) {
        if (!fp.guid.empty() && normalize_guid_key(fp.guid) != meta_key) {
            return false;
        }
    }
    return true;
}

} // namespace

namespace support_libs_detail {

LibraryMetaLayout resolve_library_meta_layout(const std::string& path_utf8,
                                              std::string_view file_name,
                                              uint8_t bitness) {
    LibraryMetaLayout layout{};
    if (path_utf8.empty()) return layout;
    const fs::path bin_path = core::utf8_to_fs_path(path_utf8);
    layout.stem = lib_stem_lower(file_name.empty() ? core::fs_path_to_utf8(bin_path.filename()) : file_name);
    if (layout.stem.empty()) return layout;

    const fs::path arch_dir = bin_path.parent_path();
    const fs::path native_dir = arch_dir.parent_path();
    if (!native_dir.empty() &&
        edk::pkg::iequals_ascii(core::fs_path_to_utf8(native_dir.filename()), edk::pkg::kNativeDirName)) {
        layout.is_package = true;
        layout.pkg_dir = native_dir.parent_path();
        layout.meta_json_path = layout.pkg_dir / edk::pkg::utf8_to_path(edk::pkg::kMetaFileName);
        layout.cache_path = easy_libmeta::default_meta_cache_path(layout.meta_json_path);

        const fs::path fne32 = edk::pkg::find_fne_in_root(layout.pkg_dir, layout.stem, "win32");
        const fs::path fne64 = edk::pkg::find_fne_in_root(layout.pkg_dir, layout.stem, "win64");
        if (!fne32.empty()) layout.arch_binaries["win32"] = fne32;
        if (!fne64.empty()) layout.arch_binaries["win64"] = fne64;
        if (layout.arch_binaries.empty()) {
            const std::string arch_key = core::fs_path_to_utf8(arch_dir.filename());
            layout.arch_binaries[arch_key.empty() ? (bitness == 64u ? "win64" : "win32") : arch_key] = bin_path;
        }
        return layout;
    }

    layout.is_package = false;
    layout.meta_json_path = edk::pkg::find_meta_json(bin_path, layout.stem);
    if (layout.meta_json_path.empty()) {
        layout.meta_json_path = arch_dir / core::utf8_to_fs_path(layout.stem + ".meta.json");
    }
    layout.cache_path = easy_libmeta::default_meta_cache_path(layout.meta_json_path);
    const std::string arch_key = (bitness == 64u) ? "win64" : "win32";
    layout.arch_binaries[arch_key] = bin_path;
    return layout;
}

fs::path find_sdkprobe_executable(const std::string& lib_dir_utf8) {
#ifndef _WIN32
    (void)lib_dir_utf8;
    return {};
#else
    std::error_code ec;
    auto check_file = [&](const fs::path& p) -> bool {
        ec.clear();
        return !p.empty() && fs::is_regular_file(p, ec) && !ec;
    };

    const std::string env_path = ec::platform::env_get("EASYC_SDKPROBE");
    if (!env_path.empty()) {
        const fs::path p = core::utf8_to_fs_path(env_path);
        if (check_file(p)) return p;
    }

    std::vector<fs::path> roots;
    const std::string easycl_utf8 = core::resolve_easycl_path();
    if (!easycl_utf8.empty()) {
        const fs::path easycl_p = core::utf8_to_fs_path(easycl_utf8);
        if (easycl_p.has_parent_path()) {
            const fs::path next_to_easycl = easycl_p.parent_path() / L"sdkprobe.exe";
            if (check_file(next_to_easycl)) return next_to_easycl;
        }
        const std::string tc_root = core::resolve_toolchain_root(easycl_utf8);
        if (!tc_root.empty()) roots.push_back(core::utf8_to_fs_path(tc_root));
    }
    if (!lib_dir_utf8.empty()) {
        const fs::path install_root = edk::pkg::install_root_from_lib_dir(core::utf8_to_fs_path(lib_dir_utf8));
        if (!install_root.empty()) roots.push_back(install_root);
    }
    const std::string exe_dir_utf8 = ec::platform::executable_dir();
    if (!exe_dir_utf8.empty()) {
        const fs::path exe_dir = core::utf8_to_fs_path(exe_dir_utf8);
        roots.push_back(exe_dir);
        if (exe_dir.has_parent_path()) roots.push_back(exe_dir.parent_path());
    }

    for (const auto& r : roots) {
        const fs::path cands[] = {
            r / L"easycl" / L"sdkprobe.exe",
            r / L"sdkprobe.exe",
            r / L"tools" / L"sdkprobe.exe",
        };
        for (const auto& c : cands) {
            if (check_file(c)) return c;
        }
    }
    return {};
#endif
}

bool sync_library_meta_via_cache_or_sdkprobe(const LibraryMetaLayout& layout,
                                             const std::string& primary_bin_utf8,
                                             std::string_view expected_guid,
                                             const fs::path& sdkprobe_exe,
                                             bool allow_sdkprobe,
                                             bool force_extract,
                                             easy_libmeta::LibraryMeta& out_meta,
                                             std::string& out_sha256,
                                             bool& out_from_cache,
                                             std::string& out_error,
                                             const std::atomic<bool>* cancel_flag) {
    out_from_cache = false;
    out_error.clear();
    if (layout.arch_binaries.empty() || layout.meta_json_path.empty()) {
        out_error = "支持库离线元数据路径无效";
        return false;
    }

    // 1. 优先校验本地 .meta-cache.json 指纹（guid / file_size / sha256）
    std::map<std::string, easy_libmeta::ArchBinaryFingerprint> computed_fps;
    std::string cache_err;
    const bool cache_fresh = !force_extract && easy_libmeta::is_meta_cache_fresh(
        layout.cache_path, layout.meta_json_path, layout.arch_binaries,
        expected_guid, &computed_fps, &cache_err);
    out_sha256 = pick_primary_sha256(layout, primary_bin_utf8, computed_fps);

    if (cache_fresh) {
        easy_libmeta::LibraryMeta parsed{};
        std::string load_err;
        if (easy_libmeta::load_library_meta_file(layout.meta_json_path, parsed, &load_err) &&
            verify_meta_guid_against_cache(layout.cache_path, parsed)) {
            out_meta = std::move(parsed);
            out_from_cache = true;
            return true;
        }
    }

    // 2. 缓存未命中或强制刷新时，优先调用独立 sdkprobe.exe --emit-pkg --use-cache（或 --emit-meta --use-cache）
#ifdef _WIN32
    if (allow_sdkprobe && !sdkprobe_exe.empty()) {
        std::vector<std::wstring> args;
        if (layout.is_package && !layout.pkg_dir.empty()) {
            args.push_back(L"--emit-pkg");
            args.push_back(layout.pkg_dir.wstring());
            args.push_back(L"--use-cache");
        } else {
            args.push_back(L"--emit-meta");
            args.push_back(layout.meta_json_path.wstring());
            if (const auto it32 = layout.arch_binaries.find("win32"); it32 != layout.arch_binaries.end()) {
                args.push_back(L"--fne");
                args.push_back(it32->second.wstring());
            }
            if (const auto it64 = layout.arch_binaries.find("win64"); it64 != layout.arch_binaries.end()) {
                args.push_back(L"--fne64");
                args.push_back(it64->second.wstring());
            }
            if (!layout.stem.empty()) {
                args.push_back(L"--file-stem");
                args.push_back(core::utf8_to_fs_path(layout.stem).wstring());
            }
            args.push_back(L"--use-cache");
            args.push_back(L"--preserve-ide-contributes");
        }
        if (force_extract) {
            args.push_back(L"--force");
        }

        std::string probe_err;
        if (invoke_sdkprobe_cli(sdkprobe_exe, args, probe_err, cancel_flag)) {
            easy_libmeta::LibraryMeta extracted{};
            std::string load_err;
            if (easy_libmeta::load_library_meta_file(layout.meta_json_path, extracted, &load_err)) {
                out_meta = std::move(extracted);
                out_from_cache = false;
                return true;
            }
            out_error = load_err.empty() ? "sdkprobe.exe 生成的 lib.meta.json 解析失败" : load_err;
            return false;
        }
        out_error = probe_err;
        return false;
    }
#else
    (void)sdkprobe_exe;
    (void)allow_sdkprobe;
    (void)cancel_flag;
    // 非 Windows 平台无法直接执行 .fne：若包内已随附 lib.meta.json 且尚无 .meta-cache.json，则沿用并补写本地指纹缓存
    std::error_code ec;
    if (fs::is_regular_file(layout.meta_json_path, ec) && !ec &&
        !fs::exists(layout.cache_path, ec)) {
        easy_libmeta::LibraryMeta existing{};
        std::string load_err;
        if (easy_libmeta::load_library_meta_file(layout.meta_json_path, existing, &load_err)) {
            easy_libmeta::MetaCacheDocument doc{};
            doc.file_stem = !existing.file_stem.empty() ? existing.file_stem : layout.stem;
            doc.guid = existing.guid;
            for (auto& [arch, fp] : computed_fps) {
                fp.guid = existing.guid;
            }
            doc.arches = std::move(computed_fps);
            (void)easy_libmeta::save_meta_cache_file(layout.cache_path, doc, true);
            out_meta = std::move(existing);
            out_from_cache = true;
            return true;
        }
    }
#endif

    out_error = cache_err.empty() ? "离线元数据缓存未命中且未找到 sdkprobe.exe" : cache_err;
    return false;
}

void apply_library_meta_to_summary(const easy_libmeta::LibraryMeta& meta,
                                   const std::string& sha256_hex,
                                   FneLibrarySummary& dst) {
    if (!sha256_hex.empty()) dst.sha256 = sha256_hex;
    if (!meta.name.empty()) dst.name = meta.name;
    if (!meta.guid.empty()) dst.guid = meta.guid;
    dst.explain = meta.explain;
    dst.major_ver = meta.version.major;
    dst.minor_ver = meta.version.minor;
    dst.language = static_cast<edk::abi::lang>(meta.language);
    dst.cmd_count = static_cast<int32_t>(meta.commands.size());
    dst.type_count = static_cast<int32_t>(meta.types.size());
    dst.const_count = static_cast<int32_t>(meta.constants.size());
    dst.ext_os_mask = easy_libmeta::resolve_library_os(meta);
    dst.os_mask = core::library_os_mask(meta.state);
    if (dst.os_mask == 0u && dst.ext_os_mask != 0u) {
        dst.os_mask = edk::platform::to_legacy_bits(dst.ext_os_mask);
    }
    dst.categories = meta.categories;
    dst.win_units.clear();
    const bool is_win_provider =
        edk::runtime::same_id(meta.guid, edk::abi::kWin32LibraryGuid) ||
        edk::runtime::from_guid(meta.guid) == edk::runtime::CoreKind::Legacy;
    for (size_t i = 0; i < meta.types.size(); ++i) {
        const auto& t = meta.types[i];
        const auto st = static_cast<edk::abi::DataTypeState>(t.state);
        if (!edk::abi::HasFlag(st, edk::abi::DataTypeState::WindowUnit)) continue;
        if (edk::abi::HasFlag(st, edk::abi::DataTypeState::Hidden)) continue;
        FneUnitTypeInfo u;
        u.data_type = static_cast<uint32_t>(i + 1u);
        u.name = t.name;
        u.english_name = t.english;
        u.explain = t.explain;
        u.is_container = edk::abi::HasFlag(st, edk::abi::DataTypeState::Container);
        u.is_window = (i == 0u && is_win_provider);
        u.is_function_provider = edk::abi::HasFlag(st, edk::abi::DataTypeState::FunctionProvider);
        u.is_tab_unit = edk::abi::HasFlag(st, edk::abi::DataTypeState::TabUnit);
        u.property_count = static_cast<int32_t>(t.properties.size());
        u.event_count = static_cast<int32_t>(t.events.size());
        dst.win_units.push_back(std::move(u));
    }
    dst.win_unit_count = static_cast<int32_t>(dst.win_units.size());
    dst.cached = true;
    dst.binary_authorized = true;
    dst.error.clear();
}

bool sync_package_offline_meta(IdeApp& app,
                               const fs::path& pkg_dir,
                               std::string_view pkg_stem,
                               bool allow_sdkprobe,
                               bool force_extract,
                               std::string* out_detail) {
    if (out_detail) out_detail->clear();
    std::error_code ec;
    if (pkg_dir.empty() || !fs::is_directory(pkg_dir, ec) || ec) return false;

    const std::string stem = lib_stem_lower(
        pkg_stem.empty() ? core::fs_path_to_utf8(pkg_dir.filename()) : pkg_stem);
    if (stem.empty()) return false;

    LibraryMetaLayout layout{};
    layout.is_package = true;
    layout.stem = stem;
    layout.pkg_dir = pkg_dir;
    layout.meta_json_path = pkg_dir / edk::pkg::utf8_to_path(edk::pkg::kMetaFileName);
    layout.cache_path = easy_libmeta::default_meta_cache_path(layout.meta_json_path);

    const fs::path fne32 = edk::pkg::find_fne_in_root(pkg_dir, stem, "win32");
    const fs::path fne64 = edk::pkg::find_fne_in_root(pkg_dir, stem, "win64");
    if (!fne32.empty()) layout.arch_binaries["win32"] = fne32;
    if (!fne64.empty()) layout.arch_binaries["win64"] = fne64;
    if (layout.arch_binaries.empty()) return false;

    const std::string primary_bin = !fne32.empty() ? core::fs_path_to_utf8(fne32) : core::fs_path_to_utf8(fne64);
    const fs::path sdkprobe = allow_sdkprobe ? find_sdkprobe_executable(app.fne_host.lib_dir_utf8()) : fs::path{};

    easy_libmeta::LibraryMeta meta{};
    std::string sha;
    bool from_cache = false;
    std::string err;
    if (!sync_library_meta_via_cache_or_sdkprobe(
            layout, primary_bin, {}, sdkprobe, allow_sdkprobe, force_extract,
            meta, sha, from_cache, err)) {
        return false;
    }

    (void)app.meta_catalog.add_library(meta);
    if (const size_t sidx = app.fne_host.find_scanned_index(stem, meta.guid);
        sidx != static_cast<size_t>(-1) && sidx < app.fne_host.scanned_libraries().size()) {
        auto& sc = app.fne_host.scanned_libraries_mut()[sidx];
        if (!sc.loaded && !sc.is_com) {
            apply_library_meta_to_summary(meta, sha, sc);
            if (!sc.sha256.empty()) {
                const auto cit = app.lib_meta_cache.find(sc.sha256);
                const bool was_trusted = (cit != app.lib_meta_cache.end() && cit->second.trusted);
                app.lib_meta_cache[sc.sha256] = make_lib_cache_entry(sc, was_trusted);
                if (!app.suppress_mru_persist) {
                    (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
                }
            }
        }
    }
    if (out_detail) {
        *out_detail = from_cache
            ? "命中 .meta-cache.json 指纹缓存，直接复用既有 lib.meta.json"
            : "已通过独立 sdkprobe.exe 提取 lib.meta.json 并刷新 .meta-cache.json";
    }
    return true;
}

size_t enrich_scanned_from_verified_meta_cache(IdeApp& app) {
    size_t reused = 0u;
    for (auto& s : app.fne_host.scanned_libraries_mut()) {
        if (s.loaded || s.is_com || s.path_utf8.empty()) continue;
        if (s.cached && !s.name.empty() && (s.os_mask != 0u || s.ext_os_mask != 0u)) continue;

        const LibraryMetaLayout layout = resolve_library_meta_layout(s.path_utf8, s.file_name, s.bitness);
        if (layout.arch_binaries.empty() || layout.meta_json_path.empty()) continue;

        std::error_code ec;
        if (!fs::is_regular_file(layout.cache_path, ec) || ec) continue;
        if (!fs::is_regular_file(layout.meta_json_path, ec) || ec) continue;

        std::map<std::string, easy_libmeta::ArchBinaryFingerprint> computed_fps;
        if (!easy_libmeta::is_meta_cache_fresh(
                layout.cache_path, layout.meta_json_path, layout.arch_binaries, s.guid, &computed_fps)) {
            continue;
        }

        const std::string sha = pick_primary_sha256(layout, s.path_utf8, computed_fps);
        const easy_libmeta::LibraryMeta* catalog_meta = nullptr;
        if (!s.guid.empty()) catalog_meta = app.meta_catalog.find_by_guid(s.guid, layout.stem);
        if (!catalog_meta) catalog_meta = app.meta_catalog.find_by_stem(layout.stem);

        easy_libmeta::LibraryMeta loaded_meta{};
        const easy_libmeta::LibraryMeta* meta_ptr = catalog_meta;
        if (!meta_ptr || !verify_meta_guid_against_cache(layout.cache_path, *meta_ptr)) {
            if (!easy_libmeta::load_library_meta_file(layout.meta_json_path, loaded_meta) ||
                !verify_meta_guid_against_cache(layout.cache_path, loaded_meta)) {
                continue;
            }
            (void)app.meta_catalog.add_library(loaded_meta);
            meta_ptr = &loaded_meta;
        }

        apply_library_meta_to_summary(*meta_ptr, sha, s);
        ++reused;
    }
    return reused;
}

void refresh_offline_meta_catalog_if_needed(IdeApp& app, const std::string& proj_dir) {
    const std::string& lib_dir = app.fne_host.lib_dir_utf8();
    const bool new_has_proj_meta =
        !proj_dir.empty() && !core::are_same_directory_path(lib_dir, proj_dir) &&
        project_dir_has_local_meta(proj_dir);
    const bool catalog_still_valid =
        !app.meta_catalog.empty() &&
        g_meta_catalog_cache.app_ptr == &app &&
        core::are_same_directory_path(g_meta_catalog_cache.lib_dir, lib_dir) &&
        !g_meta_catalog_cache.had_proj_meta &&
        !new_has_proj_meta;
    if (catalog_still_valid) {
        g_meta_catalog_cache.proj_dir = proj_dir;
    } else {
        refresh_offline_meta_catalog(app);
    }
}

} // namespace support_libs_detail

void refresh_offline_meta_catalog(IdeApp& app) {
    app.meta_catalog.clear();
    const std::string& lib_dir = app.fne_host.lib_dir_utf8();
    if (!lib_dir.empty()) {
        (void)app.meta_catalog.scan_directory(core::utf8_to_fs_path(lib_dir), /*recursive=*/true);
    }
    const std::string& proj_dir = app.fne_host.project_lib_dir_utf8();
    bool had_proj_meta = false;
    if (!proj_dir.empty() && !core::are_same_directory_path(lib_dir, proj_dir)) {
        // Project-local `libs/`, `lib/`, or root `*.meta.json` (skip recursive scan of huge project subtrees)
        had_proj_meta = project_dir_has_local_meta(proj_dir);
        if (had_proj_meta) {
            const auto pdir = core::utf8_to_fs_path(proj_dir);
            (void)app.meta_catalog.scan_directory(pdir, /*recursive=*/false);
            std::error_code ec;
            const auto plibs = pdir / "libs";
            if (fs::is_directory(plibs, ec) && !ec) {
                (void)app.meta_catalog.scan_directory(plibs, /*recursive=*/true);
            }
            ec.clear();
            const auto plib = pdir / "lib";
            if (fs::is_directory(plib, ec) && !ec) {
                (void)app.meta_catalog.scan_directory(plib, /*recursive=*/true);
            }
        }
    }
    g_meta_catalog_cache = MetaCatalogScanCache{&app, lib_dir, proj_dir, had_proj_meta};
    rebuild_insert_menu(app);
    rebuild_tools_menu(app);
}

} // namespace easycore_ide
