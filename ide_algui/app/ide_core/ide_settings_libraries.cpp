#include "ide_core/ide_settings_internal.hpp"

#include "edk/platform.hpp"
#include "edk/runtime_identity.hpp"
#include "ide_core/ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide::core {

namespace fs = std::filesystem;

namespace {

std::string normalize_lib_stem(std::string_view raw) {
    std::string s = settings_detail::trim_copy(raw);
    if (s.empty()) return {};
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    const std::string low = settings_detail::lower_ascii_copy(s);
    if (low.ends_with(".fne") || low.ends_with(".fnl") || low.ends_with(".fnr") ||
        low.ends_with(".npk") || low.ends_with(".opk") || low.ends_with(".dll")) {
        s.resize(s.size() - 4);
    } else if (low.ends_with(".so")) {
        s.resize(s.size() - 3);
        if (s.size() > 3 && settings_detail::lower_ascii_copy(s.substr(0, 3)) == "lib") {
            s.erase(0, 3);
        }
    }
    return settings_detail::trim_copy(s);
}

} // namespace

std::string normalize_core_aware_lib_stem(std::string_view file_or_stem) {
    return settings_detail::lower_ascii_copy(normalize_lib_stem(file_or_stem));
}

bool is_core_lib_stem(std::string_view file_or_stem) noexcept {
    // 无堆分配快速匹配（同时覆盖带路径/扩展名/libert.so）
    while (!file_or_stem.empty() && (file_or_stem.front() == ' ' || file_or_stem.front() == '\t')) {
        file_or_stem.remove_prefix(1);
    }
    while (!file_or_stem.empty() && (file_or_stem.back() == ' ' || file_or_stem.back() == '\t')) {
        file_or_stem.remove_suffix(1);
    }
    const size_t slash = file_or_stem.find_last_of("/\\");
    if (slash != std::string_view::npos) file_or_stem.remove_prefix(slash + 1);
    auto eq_ci = [](std::string_view a, std::string_view b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) !=
                std::tolower(static_cast<unsigned char>(b[i]))) return false;
        }
        return true;
    };
    auto ends_ci = [&](std::string_view s, std::string_view suf) noexcept {
        return s.size() >= suf.size() && eq_ci(s.substr(s.size() - suf.size()), suf);
    };
    if (ends_ci(file_or_stem, ".fne") || ends_ci(file_or_stem, ".fnl") || ends_ci(file_or_stem, ".fnr") ||
        ends_ci(file_or_stem, ".dll") || ends_ci(file_or_stem, ".npk") || ends_ci(file_or_stem, ".opk")) {
        file_or_stem.remove_suffix(4);
    } else if (ends_ci(file_or_stem, ".so")) {
        file_or_stem.remove_suffix(3);
        if (file_or_stem.size() > 3 && eq_ci(file_or_stem.substr(0, 3), "lib")) {
            file_or_stem.remove_prefix(3);
        }
    }
    return eq_ci(file_or_stem, "ert") ||
           eq_ci(file_or_stem, "krnln_next") ||
           eq_ci(file_or_stem, "krnln") ||
           eq_ci(file_or_stem, "krnl");
}

bool is_core_lib_guid(std::string_view guid) noexcept {
    return edk::runtime::from_guid(guid) != edk::runtime::CoreKind::Unknown;
}

IdeSupportLibSettings load_ide_support_lib_settings(const std::string& path_override_utf8) {
    IdeSupportLibSettings out;
    out.default_enabled.push_back(kCanonicalCoreLibStem);

    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_u8);
    auto doc = settings_detail::read_json_doc_allow_comments(p);
    if (!doc) return out;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return out;

    if (yyjson_val* paths = yyjson_obj_get(root, "paths"); yyjson_is_obj(paths)) {
        if (yyjson_val* ld = yyjson_obj_get(paths, "libDir"); yyjson_is_str(ld)) {
            out.lib_dir = settings_detail::trim_copy(std::string_view(yyjson_get_str(ld), yyjson_get_len(ld)));
        }
    }

    if (yyjson_val* sl = yyjson_obj_get(root, "supportLibraries"); yyjson_is_obj(sl)) {
        if (yyjson_val* dir = yyjson_obj_get(sl, "metadataDir"); yyjson_is_str(dir)) {
            out.lib_dir = settings_detail::trim_copy(std::string_view(yyjson_get_str(dir), yyjson_get_len(dir)));
        }
        if (yyjson_val* cl = yyjson_obj_get(sl, "coreLib"); yyjson_is_str(cl)) {
            out.core_lib = settings_detail::trim_copy(std::string_view(yyjson_get_str(cl), yyjson_get_len(cl)));
        }
        if (normalize_core_aware_lib_stem(out.core_lib) != kCanonicalCoreLibStem) out.core_lib.clear();
        std::vector<std::string> extras;
        if (yyjson_val* arr = yyjson_obj_get(sl, "defaultEnabled"); yyjson_is_arr(arr)) {
            size_t idx = 0, max = 0;
            yyjson_val* val = nullptr;
            yyjson_arr_foreach(arr, idx, max, val) {
                if (!yyjson_is_str(val)) continue;
                const std::string stem = normalize_lib_stem(
                    std::string_view(yyjson_get_str(val), yyjson_get_len(val)));
                if (stem.empty()) continue;
                if (is_core_lib_stem(stem)) {
                    continue;
                }
                const std::string low = settings_detail::lower_ascii_copy(stem);
                bool dup = false;
                for (const auto& cur : extras) {
                    if (settings_detail::lower_ascii_copy(cur) == low) { dup = true; break; }
                }
                if (!dup) extras.push_back(stem);
            }
        }
        for (auto& ex : extras) out.default_enabled.push_back(std::move(ex));
    }
    return out;
}

bool save_ide_support_lib_settings(const IdeSupportLibSettings& settings,
                                   std::string* out_error,
                                   const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    if (path_u8.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }
    const fs::path target = utf8_to_fs_path(path_u8);

    std::vector<std::string> extras;
    for (const auto& raw : settings.default_enabled) {
        const std::string stem = normalize_lib_stem(raw);
        if (stem.empty()) continue;
        if (is_core_lib_stem(stem)) {
            continue;
        }
        const std::string low = settings_detail::lower_ascii_copy(stem);
        bool dup = false;
        for (const auto& cur : extras) {
            if (settings_detail::lower_ascii_copy(cur) == low) { dup = true; break; }
        }
        if (!dup) extras.push_back(stem);
    }
    std::vector<std::string> cleaned;
    cleaned.reserve(1u + extras.size());
    cleaned.emplace_back(kCanonicalCoreLibStem);
    for (auto& ex : extras) cleaned.push_back(std::move(ex));

    auto mdoc = settings_detail::load_or_create_settings_mut_doc(target, out_error);
    if (!mdoc) return false;

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* sl = yyjson_mut_obj_get(root, "supportLibraries");
    if (!yyjson_mut_is_obj(sl)) {
        yyjson_mut_obj_remove_key(root, "supportLibraries");
        sl = yyjson_mut_obj_add_obj(mdoc.get(), root, "supportLibraries");
    }
    settings_detail::put_or_replace_str(mdoc.get(), sl, "metadataDir", settings_detail::trim_copy(settings.lib_dir));
    const std::string trimmed_core = settings_detail::trim_copy(settings.core_lib);
    if (normalize_core_aware_lib_stem(trimmed_core) == kCanonicalCoreLibStem) {
        settings_detail::put_or_replace_str(mdoc.get(), sl, "coreLib", trimmed_core);
    } else {
        yyjson_mut_obj_remove_key(sl, "coreLib");
    }
    yyjson_mut_obj_remove_key(sl, "defaultEnabled");
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), sl, "defaultEnabled");
    for (const auto& stem : cleaned) {
        yyjson_mut_arr_add_strncpy(mdoc.get(), arr, stem.data(), stem.size());
    }

    return settings_detail::write_mut_doc_atomic(mdoc.get(), target, "序列化 settings.json 失败", out_error);
}

std::string resolve_ide_lib_cache_path(const std::string& settings_path_override_utf8) {
    const std::string sp = settings_path_override_utf8.empty()
        ? resolve_ide_settings_path() : settings_path_override_utf8;
    const fs::path p = utf8_to_fs_path(sp);
    const fs::path cache_p = p.has_parent_path() ? (p.parent_path() / "lib_meta_cache.json")
                                                 : fs::path("lib_meta_cache.json");
    return fs_path_to_utf8(cache_p);
}

std::unordered_map<std::string, IdeLibCacheEntry> load_ide_lib_meta_cache(
    const std::string& cache_path_override_utf8) {
    std::unordered_map<std::string, IdeLibCacheEntry> out;
    const std::string path_u8 = cache_path_override_utf8.empty()
        ? resolve_ide_lib_cache_path() : cache_path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_u8);
    if (!settings_detail::is_regular_file_safe(p)) return out;

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return out;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();

    settings_detail::DocPtr doc(yyjson_read(raw.data(), raw.size(), 0), &yyjson_doc_free);
    if (!doc) return out;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return out;
    yyjson_val* entries = yyjson_obj_get(root, "entries");
    if (!yyjson_is_obj(entries)) return out;

    size_t idx = 0, max = 0;
    yyjson_val* key = nullptr;
    yyjson_val* val = nullptr;
    yyjson_obj_foreach(entries, idx, max, key, val) {
        if (!yyjson_is_str(key) || !yyjson_is_obj(val)) continue;
        IdeLibCacheEntry e;
        e.sha256 = settings_detail::lower_ascii_copy(std::string_view(yyjson_get_str(key), yyjson_get_len(key)));
        if (e.sha256.size() != 64) continue;
        auto get_s = [&](const char* k) -> std::string {
            yyjson_val* v = yyjson_obj_get(val, k);
            return (v && yyjson_is_str(v)) ? std::string(yyjson_get_str(v), yyjson_get_len(v)) : std::string{};
        };
        auto get_i = [&](const char* k) -> int32_t {
            yyjson_val* v = yyjson_obj_get(val, k);
            return (v && yyjson_is_int(v)) ? static_cast<int32_t>(yyjson_get_sint(v)) : 0;
        };
        e.file_name = get_s("file_name");
        e.name = get_s("name");
        e.guid = get_s("guid");
        e.explain = get_s("explain");
        e.major_ver = get_i("major");
        e.minor_ver = get_i("minor");
        e.cmd_count = get_i("cmd_count");
        e.type_count = get_i("type_count");
        e.const_count = get_i("const_count");
        e.win_unit_count = get_i("win_unit_count");
        if (auto* os = yyjson_obj_get(val, "os_mask"); yyjson_is_uint(os))
            e.os_mask = static_cast<uint32_t>(yyjson_get_uint(os));
        if (auto* eos = yyjson_obj_get(val, "ext_os_mask"); yyjson_is_uint(eos))
            e.ext_os_mask = static_cast<uint64_t>(yyjson_get_uint(eos));
        else if (e.os_mask)
            e.ext_os_mask = edk::platform::from_legacy_bits(e.os_mask);
        if (yyjson_val* tv = yyjson_obj_get(val, "trusted"); tv && yyjson_is_bool(tv)) {
            e.trusted = yyjson_get_bool(tv);
        }
        if (yyjson_val* cats = yyjson_obj_get(val, "categories"); cats && yyjson_is_arr(cats)) {
            size_t ci = 0, cm = 0;
            yyjson_val* cv = nullptr;
            yyjson_arr_foreach(cats, ci, cm, cv) {
                if (yyjson_is_str(cv)) e.categories.emplace_back(yyjson_get_str(cv), yyjson_get_len(cv));
            }
        }
        out[e.sha256] = std::move(e);
    }
    return out;
}

bool save_ide_lib_meta_cache(const std::unordered_map<std::string, IdeLibCacheEntry>& entries,
                             std::string* out_error,
                             const std::string& cache_path_override_utf8) {
    const std::string path_u8 = cache_path_override_utf8.empty()
        ? resolve_ide_lib_cache_path() : cache_path_override_utf8;
    if (path_u8.empty()) {
        if (out_error) *out_error = "缓存文件路径为空";
        return false;
    }

    settings_detail::MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) {
        if (out_error) *out_error = "初始化缓存 JSON 文档失败";
        return false;
    }
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_int(mdoc.get(), root, "version", 1);
    yyjson_mut_val* map = yyjson_mut_obj_add_obj(mdoc.get(), root, "entries");

    std::vector<std::string> keys;
    keys.reserve(entries.size());
    for (const auto& kv : entries) keys.push_back(kv.first);
    std::sort(keys.begin(), keys.end());

    for (const auto& k : keys) {
        const auto& e = entries.at(k);
        const std::string hash = settings_detail::lower_ascii_copy(e.sha256.empty() ? k : e.sha256);
        if (hash.size() != 64) continue;
        yyjson_mut_val* key_v = yyjson_mut_strncpy(mdoc.get(), hash.data(), hash.size());
        yyjson_mut_val* obj = yyjson_mut_obj(mdoc.get());
        yyjson_mut_obj_add(map, key_v, obj);
        yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "file_name", e.file_name.data(), e.file_name.size());
        yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "name", e.name.data(), e.name.size());
        yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "guid", e.guid.data(), e.guid.size());
        yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "explain", e.explain.data(), e.explain.size());
        yyjson_mut_obj_add_int(mdoc.get(), obj, "major", e.major_ver);
        yyjson_mut_obj_add_int(mdoc.get(), obj, "minor", e.minor_ver);
        yyjson_mut_obj_add_int(mdoc.get(), obj, "cmd_count", e.cmd_count);
        yyjson_mut_obj_add_int(mdoc.get(), obj, "type_count", e.type_count);
        yyjson_mut_obj_add_int(mdoc.get(), obj, "const_count", e.const_count);
        yyjson_mut_obj_add_int(mdoc.get(), obj, "win_unit_count", e.win_unit_count);
        if (e.os_mask) yyjson_mut_obj_add_uint(mdoc.get(), obj, "os_mask", e.os_mask);
        const uint64_t ext_os = e.ext_os_mask ? e.ext_os_mask : edk::platform::from_legacy_bits(e.os_mask);
        if (ext_os) yyjson_mut_obj_add_uint(mdoc.get(), obj, "ext_os_mask", ext_os);
        yyjson_mut_obj_add_bool(mdoc.get(), obj, "trusted", e.trusted);
        yyjson_mut_val* cats = yyjson_mut_obj_add_arr(mdoc.get(), obj, "categories");
        for (const auto& c : e.categories) {
            yyjson_mut_arr_add_strncpy(mdoc.get(), cats, c.data(), c.size());
        }
    }

    return settings_detail::write_mut_doc_atomic(
        mdoc.get(), utf8_to_fs_path(path_u8), "序列化 lib_meta_cache.json 失败", out_error);
}

} // namespace easycore_ide::core
