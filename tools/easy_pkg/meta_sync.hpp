#pragma once

// easy_pkg 支持库离线元数据同步钩子：
// 使用与 easy_libmeta::meta_cache 一致的 .meta-cache.json 指纹结构（schema_version=1），
// 在安装或 sync-meta 时校验 win32/win64 .fne 指纹，未变化直接跳过，变化或缺失时调用 sdkprobe.exe 提取。

#include <yyjson.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace easy_pkg_meta {

namespace fs = std::filesystem;

inline constexpr std::uint32_t kMetaCacheSchemaVersion = 1u;

struct ArchFingerprint {
    std::string   guid;
    std::uint64_t file_size = 0u;
    std::string   sha256; // 64 位小写十六进制
    std::string   source_file;
};

struct MetaCacheDoc {
    std::uint32_t                      schema_version = kMetaCacheSchemaVersion;
    std::string                        file_stem;
    std::string                        guid;
    std::map<std::string, ArchFingerprint> arches;
};

enum class MetaSyncStatus {
    CacheHit,
    Extracted,
    CachedExistingMeta,
    NoBinary,
    MissingExtractor,
    Error,
};

struct MetaSyncResult {
    MetaSyncStatus status = MetaSyncStatus::NoBinary;
    std::string    detail;
};

[[nodiscard]] inline std::string lower_ascii_sv(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
        else out.push_back(c);
    }
    return out;
}

[[nodiscard]] inline bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0u; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

[[nodiscard]] inline std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

[[nodiscard]] inline std::string wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<std::size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                          s.data(), n, nullptr, nullptr);
    return s;
}

[[nodiscard]] inline bool compute_file_sha256_lower(
    const fs::path& path,
    std::string& sha256_out,
    std::uint64_t& size_out) {
    sha256_out.clear();
    size_out = 0u;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (::BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;

    bool ok = false;
    if (::BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        unsigned char buf[65536];
        while (in) {
            in.read(reinterpret_cast<char*>(buf), sizeof(buf));
            const auto got = in.gcount();
            if (got > 0) {
                if (::BCryptHashData(hash, buf, static_cast<ULONG>(got), 0) != 0) {
                    ::BCryptDestroyHash(hash);
                    ::BCryptCloseAlgorithmProvider(alg, 0);
                    return false;
                }
                size_out += static_cast<std::uint64_t>(got);
            }
        }
        unsigned char digest[32]{};
        if (::BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            static constexpr char kHex[] = "0123456789abcdef";
            sha256_out.reserve(64u);
            for (unsigned char b : digest) {
                sha256_out.push_back(kHex[b >> 4]);
                sha256_out.push_back(kHex[b & 0x0Fu]);
            }
            ok = true;
        }
        ::BCryptDestroyHash(hash);
    }
    ::BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

[[nodiscard]] inline fs::path find_fne_in_arch_dir(const fs::path& arch_dir, std::string_view stem) {
    std::error_code ec;
    if (!fs::is_directory(arch_dir, ec) || ec) return {};
    const std::string want_fnl = lower_ascii_sv(stem) + ".fnl";
    const std::string want_fne = lower_ascii_sv(stem) + ".fne";
    fs::path fallback;
    for (const auto& entry : fs::directory_iterator(arch_dir, ec)) {
        if (ec) break;
        std::error_code fec;
        if (!entry.is_regular_file(fec) || fec) continue;
        const std::string low = lower_ascii_sv(wide_to_utf8(entry.path().filename().wstring()));
        if (low == want_fnl) return entry.path();
        if (low == want_fne) fallback = entry.path();
    }
    return fallback;
}

[[nodiscard]] inline std::string_view strip_utf8_bom(std::string_view s) noexcept {
    if (s.size() >= 3u &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        s.remove_prefix(3u);
    }
    return s;
}

[[nodiscard]] inline bool read_guid_from_meta_json(const fs::path& meta_path, std::string& guid_out) {
    guid_out.clear();
    std::ifstream ifs(meta_path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string text = oss.str();
    const std::string_view view = strip_utf8_bom(text);
    if (view.empty()) return false;

    const yyjson_read_flag flags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read_opts(const_cast<char*>(view.data()), view.size(), flags, nullptr, nullptr),
        &yyjson_doc_free);
    if (!doc) return false;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!root || !yyjson_is_obj(root)) return false;
    yyjson_val* gv = yyjson_obj_get(root, "guid");
    if (!gv || !yyjson_is_str(gv)) return false;
    guid_out.assign(yyjson_get_str(gv), yyjson_get_len(gv));
    return true;
}

[[nodiscard]] inline bool load_meta_cache(const fs::path& cache_path, MetaCacheDoc& out) {
    std::ifstream ifs(cache_path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string text = oss.str();
    const std::string_view view = strip_utf8_bom(text);
    if (view.empty()) return false;

    const yyjson_read_flag flags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read_opts(const_cast<char*>(view.data()), view.size(), flags, nullptr, nullptr),
        &yyjson_doc_free);
    if (!doc) return false;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!root || !yyjson_is_obj(root)) return false;
    yyjson_val* sv = yyjson_obj_get(root, "schema_version");
    if (!sv || !yyjson_is_uint(sv) || yyjson_get_uint(sv) != kMetaCacheSchemaVersion) return false;

    MetaCacheDoc parsed{};
    if (yyjson_val* v = yyjson_obj_get(root, "file_stem"); v && yyjson_is_str(v)) {
        parsed.file_stem.assign(yyjson_get_str(v), yyjson_get_len(v));
    }
    if (yyjson_val* v = yyjson_obj_get(root, "guid"); v && yyjson_is_str(v)) {
        parsed.guid.assign(yyjson_get_str(v), yyjson_get_len(v));
    }
    yyjson_val* arches = yyjson_obj_get(root, "arches");
    if (!arches || !yyjson_is_obj(arches)) return false;

    std::size_t idx = 0u, max = 0u;
    yyjson_val* k = nullptr;
    yyjson_val* v = nullptr;
    yyjson_obj_foreach(arches, idx, max, k, v) {
        if (!yyjson_is_obj(v)) return false;
        ArchFingerprint fp{};
        if (yyjson_val* gv = yyjson_obj_get(v, "guid"); gv && yyjson_is_str(gv)) {
            fp.guid.assign(yyjson_get_str(gv), yyjson_get_len(gv));
        }
        if (yyjson_val* fsv = yyjson_obj_get(v, "file_size"); fsv && yyjson_is_uint(fsv)) {
            fp.file_size = yyjson_get_uint(fsv);
        }
        if (yyjson_val* shv = yyjson_obj_get(v, "sha256"); shv && yyjson_is_str(shv)) {
            fp.sha256 = lower_ascii_sv(std::string_view(yyjson_get_str(shv), yyjson_get_len(shv)));
        }
        if (yyjson_val* sfv = yyjson_obj_get(v, "source_file"); sfv && yyjson_is_str(sfv)) {
            fp.source_file.assign(yyjson_get_str(sfv), yyjson_get_len(sfv));
        }
        parsed.arches.emplace(std::string(yyjson_get_str(k), yyjson_get_len(k)), std::move(fp));
    }
    out = std::move(parsed);
    return true;
}

[[nodiscard]] inline bool save_meta_cache(const fs::path& cache_path, const MetaCacheDoc& doc) {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> jdoc(
        yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!jdoc) return false;
    yyjson_mut_doc* d = jdoc.get();
    yyjson_mut_val* root = yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d, root);

    yyjson_mut_obj_add_uint(d, root, "schema_version", doc.schema_version);
    if (!doc.file_stem.empty()) {
        yyjson_mut_obj_add_strncpy(d, root, "file_stem", doc.file_stem.data(), doc.file_stem.size());
    }
    if (!doc.guid.empty()) {
        yyjson_mut_obj_add_strncpy(d, root, "guid", doc.guid.data(), doc.guid.size());
    }
    yyjson_mut_val* arches = yyjson_mut_obj(d);
    for (const auto& [arch, fp] : doc.arches) {
        yyjson_mut_val* entry = yyjson_mut_obj(d);
        yyjson_mut_obj_add_strncpy(d, entry, "guid", fp.guid.data(), fp.guid.size());
        yyjson_mut_obj_add_uint(d, entry, "file_size", fp.file_size);
        const std::string sha = lower_ascii_sv(fp.sha256);
        yyjson_mut_obj_add_strncpy(d, entry, "sha256", sha.data(), sha.size());
        if (!fp.source_file.empty()) {
            yyjson_mut_obj_add_strncpy(d, entry, "source_file", fp.source_file.data(), fp.source_file.size());
        }
        yyjson_mut_obj_add(arches, yyjson_mut_strncpy(d, arch.data(), arch.size()), entry);
    }
    yyjson_mut_obj_add_val(d, root, "arches", arches);

    std::size_t len = 0u;
    std::unique_ptr<char, decltype(&std::free)> raw(
        yyjson_mut_write_opts(d, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr), &std::free);
    if (!raw) return false;

    std::string out(raw.get(), len);
    out.push_back('\n');

    fs::path tmp = cache_path;
    tmp += L".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        ofs.write(out.data(), static_cast<std::streamsize>(out.size()));
        if (!ofs) return false;
    }
    std::error_code ec;
    fs::rename(tmp, cache_path, ec);
    if (ec) {
        std::error_code cec;
        fs::copy_file(tmp, cache_path, fs::copy_options::overwrite_existing, cec);
        fs::remove(tmp, ec);
        return !cec;
    }
    return true;
}

[[nodiscard]] inline fs::path find_sdkprobe_exe(const fs::path& root, const fs::path& explicit_path) {
    std::error_code ec;
    if (!explicit_path.empty() && fs::is_regular_file(explicit_path, ec)) return explicit_path;

    wchar_t env_buf[4096]{};
    if (const DWORD n = ::GetEnvironmentVariableW(L"EASYC_SDKPROBE", env_buf, 4096);
        n > 0 && n < 4096) {
        const fs::path p(env_buf, env_buf + n);
        if (fs::is_regular_file(p, ec)) return p;
    }

    wchar_t exe_buf[MAX_PATH * 4]{};
    const DWORD exe_n = ::GetModuleFileNameW(nullptr, exe_buf, static_cast<DWORD>(std::size(exe_buf)));
    const fs::path exe_dir = exe_n > 0 ? fs::path(exe_buf, exe_buf + exe_n).parent_path() : fs::path{};

    const fs::path candidates[] = {
        root / L"easycl" / L"sdkprobe.exe",
        root / L"sdkprobe.exe",
        root / L"tools" / L"sdkprobe.exe",
        exe_dir.empty() ? fs::path{} : exe_dir / L"sdkprobe.exe",
        exe_dir.empty() ? fs::path{} : exe_dir.parent_path() / L"easycl" / L"sdkprobe.exe",
    };
    for (const auto& c : candidates) {
        if (!c.empty() && fs::is_regular_file(c, ec)) return c;
    }
    return {};
}

[[nodiscard]] inline bool invoke_sdkprobe_emit_pkg(
    const fs::path& sdkprobe_exe,
    const fs::path& pkg_dir,
    bool force,
    std::string& err_out) {
    std::wstring cmd = L"\"" + sdkprobe_exe.wstring() + L"\" --emit-pkg \"" + pkg_dir.wstring() + L"\" --use-cache";
    if (force) cmd += L" --force";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(sdkprobe_exe.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                          CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        err_out = "无法启动 sdkprobe.exe (err=" + std::to_string(::GetLastError()) + ")";
        return false;
    }
    ::WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 1u;
    ::GetExitCodeProcess(pi.hProcess, &code);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    if (code != 0u) {
        err_out = "sdkprobe.exe 提取元数据失败 (exit=" + std::to_string(code) + ")";
        return false;
    }
    return true;
}

[[nodiscard]] inline MetaSyncResult sync_package_meta(
    const fs::path& root,
    const std::string& pkg_name,
    const fs::path& explicit_sdkprobe,
    bool force) {
    std::error_code ec;
    const fs::path pkg_dir = root / L"libs" / utf8_to_wide(pkg_name);
    if (!fs::is_directory(pkg_dir, ec) || ec) {
        return {MetaSyncStatus::NoBinary, "未找到支持库目录"};
    }

    const fs::path fne32 = find_fne_in_arch_dir(pkg_dir / L"native" / L"win32", pkg_name);
    const fs::path fne64 = find_fne_in_arch_dir(pkg_dir / L"native" / L"win64", pkg_name);
    if (fne32.empty() && fne64.empty()) {
        return {MetaSyncStatus::NoBinary, "无 win32/win64 .fne 二进制"};
    }

    std::map<std::string, ArchFingerprint> current_fps;
    auto hash_arch = [&](const char* arch, const fs::path& bin) -> bool {
        if (bin.empty()) return true;
        ArchFingerprint fp{};
        fp.source_file = wide_to_utf8(bin.filename().wstring());
        if (!compute_file_sha256_lower(bin, fp.sha256, fp.file_size)) return false;
        current_fps.emplace(arch, std::move(fp));
        return true;
    };
    if (!hash_arch("win32", fne32) || !hash_arch("win64", fne64)) {
        return {MetaSyncStatus::Error, "计算 .fne 文件 SHA-256 指纹失败"};
    }

    const fs::path meta_path = pkg_dir / L"lib.meta.json";
    const fs::path cache_path = pkg_dir / L".meta-cache.json";
    const bool meta_exists = fs::is_regular_file(meta_path, ec) && !ec;

    if (!force && meta_exists) {
        MetaCacheDoc cached{};
        if (load_meta_cache(cache_path, cached) && cached.arches.size() == current_fps.size()) {
            bool all_hit = true;
            for (const auto& [arch, cur] : current_fps) {
                const auto it = cached.arches.find(arch);
                if (it == cached.arches.end() ||
                    it->second.file_size != cur.file_size ||
                    !iequals_ascii(it->second.sha256, cur.sha256)) {
                    all_hit = false;
                    break;
                }
            }
            if (all_hit) {
                return {MetaSyncStatus::CacheHit, "指纹命中 .meta-cache.json，跳过提取"};
            }
        }
    }

    const fs::path sdkprobe = find_sdkprobe_exe(root, explicit_sdkprobe);
    if (!sdkprobe.empty()) {
        std::string err;
        if (!invoke_sdkprobe_emit_pkg(sdkprobe, pkg_dir, force, err)) {
            return {MetaSyncStatus::Error, err};
        }
        return {MetaSyncStatus::Extracted, "已调用 sdkprobe.exe 提取 lib.meta.json 并更新 .meta-cache.json"};
    }

    if (meta_exists) {
        std::string guid;
        (void)read_guid_from_meta_json(meta_path, guid);
        MetaCacheDoc doc{};
        doc.file_stem = pkg_name;
        doc.guid = guid;
        for (auto& [arch, fp] : current_fps) {
            fp.guid = guid;
        }
        doc.arches = std::move(current_fps);
        (void)save_meta_cache(cache_path, doc);
        return {MetaSyncStatus::CachedExistingMeta, "沿用包内 lib.meta.json 并已记录本地 .meta-cache.json 指纹"};
    }

    return {MetaSyncStatus::MissingExtractor, "未找到 sdkprobe.exe 且包内缺少 lib.meta.json"};
}

[[nodiscard]] inline const char* status_code_name(MetaSyncStatus s) noexcept {
    switch (s) {
        case MetaSyncStatus::CacheHit:           return "cache_hit";
        case MetaSyncStatus::Extracted:          return "extracted";
        case MetaSyncStatus::CachedExistingMeta: return "cached_existing";
        case MetaSyncStatus::NoBinary:           return "skipped";
        case MetaSyncStatus::MissingExtractor:   return "missing_extractor";
        case MetaSyncStatus::Error:              return "error";
    }
    return "error";
}

} // namespace easy_pkg_meta
