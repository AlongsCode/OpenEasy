#include "ide_ez_project_io_internal.hpp"

#include "ide_text_utils.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

bool starts_with_ez_directive(std::string_view trimmed, std::string_view kw) noexcept {
    if (!trimmed.starts_with(kw)) return false;
    const std::string_view rest = trimmed.substr(kw.size());
    if (rest.empty()) return true;
    const unsigned char next = static_cast<unsigned char>(rest.front());
    return next <= 0x20u || next == ',' || rest.starts_with("，") || rest.starts_with("　");
}

std::mutex g_mobile_preamble_mtx;
std::unordered_map<std::string, std::unordered_map<uint32_t, std::string>> g_mobile_preambles;

std::string normalize_mobile_cache_key(std::string_view project_path_utf8) {
    if (project_path_utf8.empty()) return {};
    return to_lower_ascii(fs_path_to_utf8(utf8_to_fs_path(std::string(project_path_utf8)).lexically_normal()));
}

struct ModPathCacheEntry {
    std::string resolved;
    std::chrono::steady_clock::time_point expires_at;
};

std::mutex g_mod_path_cache_mtx;
std::unordered_map<std::string, ModPathCacheEntry> g_mod_path_cache;

std::string normalize_proj_dir_cache_key(std::string_view project_file_or_dir_utf8) {
    if (project_file_or_dir_utf8.empty()) return {};
    fs::path p = utf8_to_fs_path(std::string(project_file_or_dir_utf8));
    const std::string ext = to_lower_ascii(fs_path_to_utf8(p.extension()));
    if (ext == ".eproj" || ext == ".e" || ext == ".ec" || ext == ".ez") {
        if (p.has_parent_path()) p = p.parent_path();
    } else {
        std::error_code ec;
        if (fs::is_regular_file(p, ec) && !ec && p.has_parent_path()) {
            p = p.parent_path();
        }
    }
    return to_lower_ascii(fs_path_to_utf8(p.lexically_normal()));
}

std::mutex g_deferred_ez_mtx;
std::unordered_map<std::string, std::unordered_set<uint32_t>> g_deferred_ez_assemblies;

std::string normalize_deferred_proj_key(std::string_view project_path_utf8) {
    if (project_path_utf8.empty()) return {};
    return to_lower_ascii(fs_path_to_utf8(utf8_to_fs_path(std::string(project_path_utf8)).lexically_normal()));
}

} // namespace

namespace ez_io_detail {

std::string_view trim_sv(std::string_view sv) noexcept {
    while (!sv.empty() && static_cast<unsigned char>(sv.front()) <= 0x20u) sv.remove_prefix(1);
    while (!sv.empty() && static_cast<unsigned char>(sv.back()) <= 0x20u) sv.remove_suffix(1);
    return sv;
}

std::string normalize_lib_stem(std::string_view raw) {
    std::string s = to_lower_ascii(trim_sv(raw));
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    for (std::string_view ext : {".meta.json", ".fne", ".fnr", ".npk", ".opk", ".so", ".dll", ".dylib"}) {
        if (s.size() > ext.size() && s.ends_with(ext)) {
            s.resize(s.size() - ext.size());
            break;
        }
    }
    return s;
}

std::string sanitize_filename_stem(std::string_view name, std::string_view fallback) {
    std::string out;
    out.reserve(name.size());
    for (char ch : name) {
        const auto uc = static_cast<unsigned char>(ch);
        if (uc < 0x20u || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
        } else {
            out.push_back(ch);
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    if (out.empty() || out == "." || out == "..") {
        return std::string(fallback);
    }
    return out;
}

std::string alloc_unique_rel_path(std::unordered_set<std::string>& used_lower,
                                  const std::string& dir_prefix,
                                  const std::string& base_stem,
                                  const std::string& suffix) {
    for (int n = 1; n < 100000; ++n) {
        std::string cand = dir_prefix + base_stem + (n == 1 ? std::string{} : ("_" + std::to_string(n))) + suffix;
        const std::string key = to_lower_ascii(cand);
        if (used_lower.insert(key).second) {
            return cand;
        }
    }
    return dir_prefix + base_stem + "_extra" + suffix;
}

bool write_bytes_atomic_ez(const fs::path& target,
                           const void* data,
                           size_t size,
                           std::string& out_err) {
    std::error_code ec;
    // 若目标文件已存在且字节完全一致，直接跳过临时文件写入与原子替换（大幅加速含大量 .bin 的工程保存并保留时间戳）
    if (fs::is_regular_file(target, ec) && !ec) {
        const auto existing_sz = fs::file_size(target, ec);
        if (!ec && existing_sz == static_cast<std::uintmax_t>(size)) {
            if (size == 0u) return true;
            if (data) {
                std::ifstream ifs(target, std::ios::binary);
                if (ifs) {
                    std::vector<char> existing(size);
                    if (ifs.read(existing.data(), static_cast<std::streamsize>(size)) &&
                        std::memcmp(existing.data(), data, size) == 0) {
                        return true;
                    }
                }
            }
        }
        ec.clear();
    }
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            out_err = "无法创建目录：" + fs_path_to_utf8(target.parent_path()) + " (" + ec.message() + ")";
            return false;
        }
    }
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    fs::path tmp = target;
    tmp += utf8_to_fs_path(".tmp." + std::to_string(rng()));
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            out_err = "无法创建临时文件：" + fs_path_to_utf8(tmp);
            return false;
        }
        if (size > 0 && data) {
            ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        }
        ofs.close();
        if (!ofs.good()) {
            fs::remove(tmp, ec);
            out_err = "写入文件失败：" + fs_path_to_utf8(target);
            return false;
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        std::error_code rm_ec;
        fs::remove(target, rm_ec);
        ec.clear();
        fs::rename(tmp, target, ec);
        if (ec) {
            fs::remove(tmp, rm_ec);
            out_err = "原子替换文件失败：" + fs_path_to_utf8(target) + " (" + ec.message() + ")";
            return false;
        }
    }
    return true;
}

bool write_text_atomic_ez(const fs::path& target, std::string_view text, std::string& out_err) {
    return write_bytes_atomic_ez(target, text.data(), text.size(), out_err);
}

bool read_text_file_utf8_ez(const fs::path& p, std::string& out) {
    out.clear();
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || ec) return false;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    out.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (out.size() >= 3u &&
        static_cast<unsigned char>(out[0]) == 0xEFu &&
        static_cast<unsigned char>(out[1]) == 0xBBu &&
        static_cast<unsigned char>(out[2]) == 0xBFu) {
        out.erase(0, 3);
    }
    return true;
}

std::string extract_mobile_preamble(std::string_view src) {
    if (src.size() >= 3u &&
        static_cast<unsigned char>(src[0]) == 0xEFu &&
        static_cast<unsigned char>(src[1]) == 0xBBu &&
        static_cast<unsigned char>(src[2]) == 0xBFu) {
        src.remove_prefix(3);
    }
    std::vector<std::string_view> kept;
    bool has_mobile_directive = false;
    size_t pos = 0;
    while (pos <= src.size()) {
        size_t nl = src.find('\n', pos);
        const bool eof = (nl == std::string_view::npos);
        std::string_view line = eof ? src.substr(pos) : src.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        const std::string_view trimmed = trim_sv(line);
        if (starts_with_ez_directive(trimmed, ".子程序") ||
            starts_with_ez_directive(trimmed, ".类")) {
            break;
        }
        if (starts_with_ez_directive(trimmed, ".版本") ||
            starts_with_ez_directive(trimmed, ".程序集") ||
            starts_with_ez_directive(trimmed, ".程序集变量") ||
            starts_with_ez_directive(trimmed, ".属性")) {
            // Already regenerated by format_assembly_source / ensure_version_header.
        } else {
            if (starts_with_ez_directive(trimmed, ".移动程序") ||
                starts_with_ez_directive(trimmed, ".引用支持库") ||
                starts_with_ez_directive(trimmed, ".引用外部库") ||
                starts_with_ez_directive(trimmed, "@状态")) {
                has_mobile_directive = true;
            }
            kept.push_back(line);
        }

        if (eof) break;
        pos = nl + 1u;
    }
    if (!has_mobile_directive) return {};
    size_t first = 0;
    while (first < kept.size() && trim_sv(kept[first]).empty()) ++first;
    size_t last = kept.size();
    while (last > first && trim_sv(kept[last - 1u]).empty()) --last;
    if (first >= last) return {};
    std::string out;
    for (size_t i = first; i < last; ++i) {
        if (i > first) out.push_back('\n');
        out.append(kept[i]);
    }
    return out;
}

std::string inject_mobile_preamble(std::string body, std::string_view preamble) {
    if (preamble.empty()) return body;
    size_t insert_pos = std::string::npos;
    size_t pos = 0;
    while (pos <= body.size()) {
        size_t nl = body.find('\n', pos);
        const bool eof = (nl == std::string::npos);
        std::string_view line(body.data() + pos, eof ? (body.size() - pos) : (nl - pos));
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const std::string_view trimmed = trim_sv(line);
        if (starts_with_ez_directive(trimmed, ".移动程序") ||
            starts_with_ez_directive(trimmed, "@状态")) {
            return body;
        }
        if (starts_with_ez_directive(trimmed, ".子程序")) {
            insert_pos = pos;
            break;
        }
        if (eof) break;
        pos = nl + 1u;
    }
    if (insert_pos == std::string::npos) {
        while (!body.empty() && (body.back() == '\n' || body.back() == '\r')) body.pop_back();
        if (!body.empty()) body += "\n\n";
        body.append(preamble);
        body.push_back('\n');
        return body;
    }
    std::string prefix = body.substr(0, insert_pos);
    std::string suffix = body.substr(insert_pos);
    while (!prefix.empty() && (prefix.back() == '\n' || prefix.back() == '\r')) prefix.pop_back();
    std::string out;
    out.reserve(body.size() + preamble.size() + 8u);
    if (!prefix.empty()) {
        out += prefix;
        out += "\n\n";
    }
    out.append(preamble);
    out += "\n\n";
    out += suffix;
    return out;
}

void clear_mobile_preambles(std::string_view project_path_utf8) {
    const std::string key = normalize_mobile_cache_key(project_path_utf8);
    if (key.empty()) return;
    std::lock_guard<std::mutex> lock(g_mobile_preamble_mtx);
    g_mobile_preambles.erase(key);
}

void store_mobile_preamble(std::string_view project_path_utf8, uint32_t asm_id, std::string preamble) {
    const std::string key = normalize_mobile_cache_key(project_path_utf8);
    if (key.empty() || asm_id == 0u || preamble.empty()) return;
    std::lock_guard<std::mutex> lock(g_mobile_preamble_mtx);
    if (g_mobile_preambles.size() > 64u && g_mobile_preambles.find(key) == g_mobile_preambles.end()) {
        g_mobile_preambles.clear();
    }
    g_mobile_preambles[key][asm_id] = std::move(preamble);
}

std::string lookup_mobile_preamble(std::string_view project_path_utf8, uint32_t asm_id) {
    const std::string key = normalize_mobile_cache_key(project_path_utf8);
    if (key.empty() || asm_id == 0u) return {};
    std::lock_guard<std::mutex> lock(g_mobile_preamble_mtx);
    if (auto it = g_mobile_preambles.find(key); it != g_mobile_preambles.end()) {
        if (auto ait = it->second.find(asm_id); ait != it->second.end()) {
            return ait->second;
        }
    }
    return {};
}

std::string ensure_version_header(std::string src) {
    if (src.size() >= 3u &&
        static_cast<unsigned char>(src[0]) == 0xEFu &&
        static_cast<unsigned char>(src[1]) == 0xBBu &&
        static_cast<unsigned char>(src[2]) == 0xBFu) {
        src.erase(0, 3);
    }
    const std::string_view trimmed = trim_sv(src);
    if (trimmed.starts_with(".版本")) {
        if (!src.empty() && src.back() != '\n') src.push_back('\n');
        return src;
    }
    std::string out = ".版本 2\n\n";
    out += src;
    if (!out.empty() && out.back() != '\n') out.push_back('\n');
    return out;
}

std::string guess_binary_asset_ext(edk::ids::ResourceKind kind, std::span<const uint8_t> data) {
    if (data.size() >= 8 &&
        data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') return ".png";
    if (data.size() >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) return ".jpg";
    if (data.size() >= 6 && std::memcmp(data.data(), "GIF8", 4) == 0) return ".gif";
    if (data.size() >= 2 && data[0] == 'B' && data[1] == 'M') return ".bmp";
    if (data.size() >= 4 && data[0] == 0x00 && data[1] == 0x00 && data[2] == 0x01 && data[3] == 0x00) return ".ico";
    if (data.size() >= 12 && std::memcmp(data.data(), "RIFF", 4) == 0 &&
        std::memcmp(data.data() + 8, "WEBP", 4) == 0) return ".webp";
    if (data.size() >= 12 && std::memcmp(data.data(), "RIFF", 4) == 0 &&
        std::memcmp(data.data() + 8, "WAVE", 4) == 0) return ".wav";
    if (data.size() >= 4 && std::memcmp(data.data(), "OggS", 4) == 0) return ".ogg";
    if (data.size() >= 4 && std::memcmp(data.data(), "MThd", 4) == 0) return ".mid";
    if (data.size() >= 3 &&
        (std::memcmp(data.data(), "ID3", 3) == 0 || (data[0] == 0xFF && (data[1] & 0xE0) == 0xE0))) return ".mp3";
    return kind == edk::ids::ResourceKind::Sound ? ".snd" : ".bin";
}

bool text_constant_needs_asset_file(std::string_view text) noexcept {
    if (text.size() > 200u) return true;
    for (char ch : text) {
        if (ch == '\n' || ch == '\r' || ch == '"' || ch == '\0') return true;
    }
    return false;
}

std::string serialize_yyjson_mut(yyjson_mut_doc* doc, bool pretty) {
    size_t len = 0;
    const yyjson_write_flag flags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    char* raw = yyjson_mut_write(doc, flags, &len);
    if (!raw) return {};
    std::string out(raw, len);
    std::free(raw);
    return out;
}

std::vector<std::string> split_macro_list(std::string_view raw) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t sep = raw.find_first_of(",; \t", pos);
        std::string_view tok = (sep == std::string_view::npos) ? raw.substr(pos) : raw.substr(pos, sep - pos);
        tok = trim_sv(tok);
        if (!tok.empty()) out.emplace_back(tok);
        if (sep == std::string_view::npos) break;
        pos = sep + 1;
    }
    return out;
}

} // namespace ez_io_detail

fs::path resolve_ez_manifest_path(const fs::path& path) {
    return easy_lang::resolve_eproj_manifest(path);
}

fs::path resolve_ez_project_root(const fs::path& dir_or_eproj) {
    if (dir_or_eproj.empty()) return {};
    std::error_code ec;
    if (easy_lang::is_eproj_path(dir_or_eproj) && !fs::is_directory(dir_or_eproj, ec)) {
        return dir_or_eproj.has_parent_path() ? dir_or_eproj.parent_path() : fs::path(".");
    }
    const fs::path manifest = resolve_ez_manifest_path(dir_or_eproj);
    if (!manifest.empty()) {
        return manifest.has_parent_path() ? manifest.parent_path() : fs::path(".");
    }
    return dir_or_eproj;
}

bool is_ez_project_path(const fs::path& path) {
    if (path.empty()) return false;
    std::error_code ec;
    if (easy_lang::is_eproj_path(path) && !fs::is_directory(path, ec)) return true;
    return !resolve_ez_manifest_path(path).empty();
}

bool is_ez_project_path_utf8(std::string_view path_utf8) {
    if (path_utf8.empty()) return false;
    return is_ez_project_path(utf8_to_fs_path(std::string(path_utf8)));
}

std::string resolve_module_reference_path_cached(
    std::string_view recorded_path_utf8,
    std::string_view project_file_or_dir_utf8,
    const std::vector<std::string>& configured_module_dirs) {
    if (recorded_path_utf8.empty()) return {};
    const std::string norm_dir = normalize_proj_dir_cache_key(project_file_or_dir_utf8);
    std::string key;
    key.reserve(recorded_path_utf8.size() + norm_dir.size() + configured_module_dirs.size() * 24u + 8u);
    key.append(recorded_path_utf8);
    key.push_back('\x1F');
    key.append(norm_dir);
    for (const auto& d : configured_module_dirs) {
        key.push_back('\x1F');
        key.append(d);
    }

    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(g_mod_path_cache_mtx);
        if (auto it = g_mod_path_cache.find(key); it != g_mod_path_cache.end() && now < it->second.expires_at) {
            return it->second.resolved;
        }
    }

    std::string resolved = resolve_module_reference_path(
        recorded_path_utf8, project_file_or_dir_utf8, configured_module_dirs);
    {
        std::lock_guard<std::mutex> lock(g_mod_path_cache_mtx);
        if (g_mod_path_cache.size() > 512u) {
            for (auto it = g_mod_path_cache.begin(); it != g_mod_path_cache.end();) {
                if (now >= it->second.expires_at) it = g_mod_path_cache.erase(it);
                else ++it;
            }
            if (g_mod_path_cache.size() > 512u) g_mod_path_cache.clear();
        }
        g_mod_path_cache[std::move(key)] = ModPathCacheEntry{
            resolved, now + std::chrono::seconds(10)};
    }
    return resolved;
}

void clear_module_reference_path_cache() {
    std::lock_guard<std::mutex> lock(g_mod_path_cache_mtx);
    g_mod_path_cache.clear();
}

void register_deferred_ez_assembly(std::string_view project_path_utf8, uint32_t assembly_id) {
    if (project_path_utf8.empty() || assembly_id == 0u) return;
    std::lock_guard<std::mutex> lock(g_deferred_ez_mtx);
    g_deferred_ez_assemblies[normalize_deferred_proj_key(project_path_utf8)].insert(assembly_id);
}

void clear_deferred_ez_assembly(std::string_view project_path_utf8, uint32_t assembly_id) {
    if (project_path_utf8.empty() || assembly_id == 0u) return;
    std::lock_guard<std::mutex> lock(g_deferred_ez_mtx);
    auto it = g_deferred_ez_assemblies.find(normalize_deferred_proj_key(project_path_utf8));
    if (it == g_deferred_ez_assemblies.end()) return;
    it->second.erase(assembly_id);
    if (it->second.empty()) g_deferred_ez_assemblies.erase(it);
}

void clear_deferred_ez_project(std::string_view project_path_utf8) {
    if (project_path_utf8.empty()) return;
    std::lock_guard<std::mutex> lock(g_deferred_ez_mtx);
    g_deferred_ez_assemblies.erase(normalize_deferred_proj_key(project_path_utf8));
}

bool is_deferred_ez_assembly(std::string_view project_path_utf8, uint32_t assembly_id) {
    if (project_path_utf8.empty() || assembly_id == 0u) return false;
    std::lock_guard<std::mutex> lock(g_deferred_ez_mtx);
    auto it = g_deferred_ez_assemblies.find(normalize_deferred_proj_key(project_path_utf8));
    return it != g_deferred_ez_assemblies.end() && it->second.count(assembly_id) > 0u;
}

bool has_deferred_ez_assemblies(std::string_view project_path_utf8) {
    if (project_path_utf8.empty()) return false;
    std::lock_guard<std::mutex> lock(g_deferred_ez_mtx);
    auto it = g_deferred_ez_assemblies.find(normalize_deferred_proj_key(project_path_utf8));
    return it != g_deferred_ez_assemblies.end() && !it->second.empty();
}

} // namespace easycore_ide::core
