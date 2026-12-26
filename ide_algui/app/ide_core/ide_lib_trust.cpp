#include "ide_core/ide_lib_trust.hpp"

#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_project_store.hpp"

#include <yyjson.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace easycore_ide::core {
namespace {

std::string lower_ascii_str(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool is_native_lib_rel_path(std::string_view rel_lower, std::string& out_stem) {
    out_stem.clear();
    if (!rel_lower.starts_with("libs/") && !rel_lower.starts_with("lib/")) return false;
    const size_t slash = rel_lower.rfind('/');
    const std::string_view fname = (slash == std::string_view::npos) ? rel_lower : rel_lower.substr(slash + 1);
    if (!fname.ends_with(".fne") && !fname.ends_with(".fnl") &&
        !fname.ends_with(".fnr") && !fname.ends_with(".so")) {
        return false;
    }
    out_stem = normalize_core_aware_lib_stem(fname);
    return !out_stem.empty();
}

std::filesystem::path resolve_manifest_path(const std::string& app_dir_or_manifest_utf8,
                                            const std::string& fallback_lib_dir_utf8) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!app_dir_or_manifest_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(app_dir_or_manifest_utf8);
        if (fs::is_regular_file(p, ec) && !ec) return p;
        ec.clear();
        const fs::path direct = p / "ert-manifest.json";
        if (fs::is_regular_file(direct, ec) && !ec) return direct;
    }
    if (!fallback_lib_dir_utf8.empty()) {
        ec.clear();
        const fs::path ldir = utf8_to_fs_path(fallback_lib_dir_utf8);
        if (ldir.has_parent_path()) {
            const fs::path sibling = ldir.parent_path() / "ert-manifest.json";
            if (fs::is_regular_file(sibling, ec) && !ec) return sibling;
        }
    }
    return {};
}

} // namespace

std::string normalize_sha256_lower(std::string_view hex) {
    while (!hex.empty() && static_cast<unsigned char>(hex.front()) <= 0x20u) hex.remove_prefix(1);
    while (!hex.empty() && static_cast<unsigned char>(hex.back()) <= 0x20u) hex.remove_suffix(1);
    if (hex.size() != 64u) return {};
    std::string out(64u, '\0');
    for (size_t i = 0; i < 64u; ++i) {
        const char c = hex[i];
        if (c >= '0' && c <= '9') out[i] = c;
        else if (c >= 'a' && c <= 'f') out[i] = c;
        else if (c >= 'A' && c <= 'F') out[i] = static_cast<char>(c - 'A' + 'a');
        else return {};
    }
    return out;
}

OfficialLibManifest load_official_lib_manifest(const std::string& app_dir_or_manifest_utf8,
                                               const std::string& fallback_lib_dir_utf8) {
    OfficialLibManifest out;
    const auto manifest_path = resolve_manifest_path(app_dir_or_manifest_utf8, fallback_lib_dir_utf8);
    if (manifest_path.empty()) return out;

    std::ifstream in(manifest_path, std::ios::binary);
    if (!in) return out;
    std::string raw((std::istreambuf_iterator<char>(in)), {});
    if (raw.empty()) return out;

    yyjson_doc* doc = yyjson_read(raw.data(), raw.size(), 0);
    if (!doc) return out;
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (yyjson_is_arr(root)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(root, idx, max, item) {
            yyjson_val* vp = yyjson_obj_get(item, "path");
            yyjson_val* vh = yyjson_obj_get(item, "sha256");
            if (!yyjson_is_str(vp) || !yyjson_is_str(vh)) continue;
            std::string rel = lower_ascii_str(std::string_view(yyjson_get_str(vp), yyjson_get_len(vp)));
            std::replace(rel.begin(), rel.end(), '\\', '/');
            std::string stem;
            if (!is_native_lib_rel_path(rel, stem)) continue;
            const std::string sha = normalize_sha256_lower(std::string_view(yyjson_get_str(vh), yyjson_get_len(vh)));
            if (sha.empty()) continue;
            out.hashes.insert(sha);
            out.stem_hashes[stem].insert(sha);
        }
    }
    yyjson_doc_free(doc);
    return out;
}

LibTrustStatus evaluate_library_trust(
    std::string_view stem_or_filename,
    std::string_view sha256_hex,
    const OfficialLibManifest& official,
    const std::unordered_map<std::string, IdeLibCacheEntry>& cache) {
    const std::string sha = normalize_sha256_lower(sha256_hex);
    if (sha.empty()) return LibTrustStatus::UntrustedUnknown;

    const std::string stem = normalize_core_aware_lib_stem(stem_or_filename);

    // 1) 官方发行清单基准校验（全量原生库 SHA-256 白名单）
    if (!official.empty() && official.hashes.count(sha) > 0u) {
        return LibTrustStatus::OfficialManifest;
    }

    // 2) 本地用户显式授信 / 包管理校验安装的 SHA-256
    if (const auto cit = cache.find(sha); cit != cache.end() && cit->second.trusted) {
        return LibTrustStatus::UserTrusted;
    }

    // 3) 若该库名属于官方随包支持库但哈希不匹配，标记为「官方哈希不一致」以便醒目告警
    if (!stem.empty() && official.stem_hashes.count(stem) > 0u) {
        return LibTrustStatus::UntrustedModified;
    }
    return LibTrustStatus::UntrustedUnknown;
}

bool grant_library_sha256_trust(
    std::unordered_map<std::string, IdeLibCacheEntry>& cache,
    std::string_view sha256_hex,
    std::string_view file_name,
    std::string_view display_name,
    std::string_view guid) {
    const std::string sha = normalize_sha256_lower(sha256_hex);
    if (sha.empty()) return false;
    auto& entry = cache[sha];
    entry.sha256 = sha;
    if (entry.file_name.empty() && !file_name.empty()) entry.file_name = std::string(file_name);
    if (entry.name.empty() && !display_name.empty()) entry.name = std::string(display_name);
    if (entry.guid.empty() && !guid.empty()) entry.guid = std::string(guid);
    entry.trusted = true;
    return true;
}

} // namespace easycore_ide::core
