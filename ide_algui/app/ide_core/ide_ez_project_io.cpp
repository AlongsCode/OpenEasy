#include "ide_ez_project_io.hpp"

#include "../ec_core/ec_formatter.h"
#include "../platform/ec_platform_cpp.h"
#include "ide_code_compiler_internal.hpp"
#include "ide_lib_usage.hpp"
#include "ide_universal_symbols.hpp"
#include "ide_window_types.hpp"

#include <easy_lang/ez_compiler.hpp>
#include <easy_lang/ui_dsl.hpp>
#include <edk/abi.hpp>
#include <edk/form_layout.hpp>
#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>
#include <eobjparse/universal_controls.hpp>

#include <yyjson.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <span>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

constexpr yyjson_read_flag kJsoncFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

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

bool starts_with_ez_directive(std::string_view trimmed, std::string_view kw) noexcept {
    if (!trimmed.starts_with(kw)) return false;
    const std::string_view rest = trimmed.substr(kw.size());
    if (rest.empty()) return true;
    const unsigned char next = static_cast<unsigned char>(rest.front());
    return next <= 0x20u || next == ',' || rest.starts_with("，") || rest.starts_with("　");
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

std::mutex g_mobile_preamble_mtx;
std::unordered_map<std::string, std::unordered_map<uint32_t, std::string>> g_mobile_preambles;

std::string normalize_mobile_cache_key(std::string_view project_path_utf8) {
    if (project_path_utf8.empty()) return {};
    return to_lower_ascii(fs_path_to_utf8(utf8_to_fs_path(std::string(project_path_utf8)).lexically_normal()));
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

std::string serialize_yyjson_mut(yyjson_mut_doc* doc, bool pretty = true) {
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

std::string resolve_win32_unit_dsl_type_name(const SdkMetadataIndex& sdk,
                                             uint32_t data_type,
                                             std::vector<std::string>* out_using_libs) {
    if (const SdkTypeMeta* tm = sdk.find_type_by_id(data_type); tm && !tm->name.empty()) {
        if (const SdkLibraryInfo* linfo = sdk.find_library_info(tm->library_slot)) {
            const std::string stem = normalize_lib_stem(linfo->file_stem);
            if (!stem.empty() && stem != "win32" && stem != "ert" && stem != "krnln" && stem != "algui") {
                if (out_using_libs &&
                    std::find(out_using_libs->begin(), out_using_libs->end(), stem) == out_using_libs->end()) {
                    out_using_libs->push_back(stem);
                }
                return stem + "::" + tm->name;
            }
        }
        return tm->name;
    }
    std::string tname = sdk.resolve_type_name(data_type);
    if (!tname.empty()) return tname;
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "组件_%08X", data_type);
    return buf;
}

uint32_t remap_sdk_type_to_project_slot(const eobjparse::Project& proj,
                                        const SdkMetadataIndex& sdk,
                                        const SdkTypeMeta& t) noexcept {
    const uint32_t type_low = t.type_id & 0xFFFFu;
    if (type_low == 0u) return t.type_id;
    if (const SdkLibraryInfo* linfo = sdk.find_library_info(t.library_slot)) {
        const std::string want_stem = normalize_lib_stem(linfo->file_stem);
        for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
            const auto& pl = proj.program.libraries[li];
            if ((!linfo->guid.empty() && !pl.guid.empty() && edk::runtime::same_id(linfo->guid, pl.guid)) ||
                (!want_stem.empty() && normalize_lib_stem(pl.file) == want_stem)) {
                return (static_cast<uint32_t>(li + 1u) << 16u) | type_low;
            }
        }
    }
    return t.type_id;
}

uint32_t resolve_dsl_type_for_project(const eobjparse::Project& proj,
                                      const SdkMetadataIndex& sdk,
                                      std::string_view type_name) {
    const std::string_view cleaned = trim_sv(type_name);
    if (cleaned.empty()) return 0u;
    const auto target_os = project_target_os(proj);
    if (const size_t sep = cleaned.find("::"); sep != std::string_view::npos) {
        const std::string_view lib_hint = trim_sv(cleaned.substr(0, sep));
        const std::string_view bare = trim_sv(cleaned.substr(sep + 2u));
        if (to_lower_ascii(lib_hint) == "win32" && bare == "窗口") {
            if (const uint32_t root_dt = window_root_type(proj); root_dt != 0u) {
                return root_dt;
            }
        }
        const std::string bare_low = to_lower_ascii(bare);
        for (const auto& t : sdk.types()) {
            if (t.hidden || t.ui_unavailable) continue;
            if (!sdk.matches_library(t.library_slot, lib_hint)) continue;
            if (t.name == bare || (!t.english.empty() && to_lower_ascii(t.english) == bare_low)) {
                if (sdk.type_available(t, target_os)) {
                    return remap_sdk_type_to_project_slot(proj, sdk, t);
                }
            }
        }
        const uint32_t dt = resolve_type_name(proj, sdk, bare);
        if (const SdkTypeMeta* tm = sdk.find_type_by_id(dt)) {
            return remap_sdk_type_to_project_slot(proj, sdk, *tm);
        }
        return dt;
    }
    if (cleaned == "窗口") {
        if (const uint32_t root_dt = window_root_type(proj); root_dt != 0u) {
            return root_dt;
        }
    }
    const uint32_t dt = resolve_type_name(proj, sdk, cleaned);
    if (const SdkTypeMeta* tm = sdk.find_type_by_id(dt)) {
        return remap_sdk_type_to_project_slot(proj, sdk, *tm);
    }
    return dt;
}

// Reconstructs a Win32 form unit tree as a yyjson mutable object for `easy_lang::json_to_eui`.
yyjson_mut_val* build_win32_unit_json(
    yyjson_mut_doc* doc,
    const eobjparse::sections::Form& form,
    size_t unit_idx,
    const std::unordered_map<uint32_t, std::vector<size_t>>& children_by_parent,
    const SdkMetadataIndex& sdk,
    const fs::path& root_dir,
    const std::string& forms_prefix,
    const std::string& form_stem,
    std::unordered_set<std::string>& used_paths,
    std::vector<std::string>& used_ext_libs,
    const std::unordered_map<uint32_t, int32_t>& tab_page_of_unit,
    bool is_root,
    std::string& out_err) {
    const auto& u = form.units[unit_idx];
    yyjson_mut_val* obj = yyjson_mut_obj(doc);
    if (!is_root) {
        const std::string tname = resolve_win32_unit_dsl_type_name(sdk, u.dataType, &used_ext_libs);
        yyjson_mut_obj_add_strcpy(doc, obj, "type", tname.c_str());
        if (!u.name.empty()) {
            yyjson_mut_obj_add_strcpy(doc, obj, "name", u.name.c_str());
        }
    }

    yyjson_mut_val* rect = yyjson_mut_arr(doc);
    yyjson_mut_arr_add_sint(doc, rect, u.left);
    yyjson_mut_arr_add_sint(doc, rect, u.top);
    yyjson_mut_arr_add_sint(doc, rect, u.width);
    yyjson_mut_arr_add_sint(doc, rect, u.height);
    yyjson_mut_obj_add_val(doc, obj, "rect", rect);

    if (!u.tag.empty()) {
        yyjson_mut_obj_add_strcpy(doc, obj, "tag", u.tag.c_str());
    }
    const bool visible = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible);
    const bool disabled = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled);
    const bool tab_stop = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::TabStop);
    if (!visible) yyjson_mut_obj_add_bool(doc, obj, "visible", false);
    if (disabled) yyjson_mut_obj_add_bool(doc, obj, "disabled", true);
    if (tab_stop) yyjson_mut_obj_add_bool(doc, obj, "tabStop", true);
    if (u.tabIndex >= 0) yyjson_mut_obj_add_sint(doc, obj, "tabIndex", u.tabIndex);
    // 选择夹子夹索引：必须随 JSON 一起写出，否则 .ui.ez 往返会丢掉「子夹: N」，
    // 重新打开后所有子组件都归到第 1 页。
    if (!is_root) {
        if (auto tp = tab_page_of_unit.find(u.id); tp != tab_page_of_unit.end()) {
            yyjson_mut_obj_add_sint(doc, obj, "tabPage", tp->second);
        }
    }
    if (!u.remark.empty()) yyjson_mut_obj_add_strcpy(doc, obj, "remark", u.remark.c_str());

    if (!u.properties.empty()) {
        const std::string unit_stem = sanitize_filename_stem(
            u.name, is_root ? "window" : ("unit_" + std::to_string(unit_idx)));
        const std::string rel_blob = alloc_unique_rel_path(
            used_paths, forms_prefix, form_stem + "." + unit_stem, ".bin");
        if (!write_bytes_atomic_ez(root_dir / utf8_to_fs_path(rel_blob),
                                   u.properties.data(), u.properties.size(), out_err)) {
            return nullptr;
        }
        const std::string ref = "@file:" + rel_blob;
        yyjson_mut_obj_add_strcpy(doc, obj, "legacyBlob", ref.c_str());
    }

    auto it = children_by_parent.find(u.id);
    if (it != children_by_parent.end() && !it->second.empty()) {
        yyjson_mut_val* ch_arr = yyjson_mut_arr(doc);
        for (size_t child_idx : it->second) {
            yyjson_mut_val* ch_obj = build_win32_unit_json(
                doc, form, child_idx, children_by_parent, sdk, root_dir, forms_prefix, form_stem, used_paths, used_ext_libs, tab_page_of_unit, false, out_err);
            if (!ch_obj) return nullptr;
            yyjson_mut_arr_append(ch_arr, ch_obj);
        }
        yyjson_mut_obj_add_val(doc, obj, "children", ch_arr);
    }
    return obj;
}

yyjson_mut_val* build_win32_menus_json(yyjson_mut_doc* doc,
                                       const std::vector<eobjparse::sections::FormMenu>& menus) {
    yyjson_mut_val* root_arr = yyjson_mut_arr(doc);
    struct StackEntry {
        int32_t level = 0;
        yyjson_mut_val* node = nullptr;
        yyjson_mut_val* children = nullptr;
    };
    std::vector<StackEntry> stack;

    for (const auto& m : menus) {
        yyjson_mut_val* node = yyjson_mut_obj(doc);
        if (!m.name.empty()) yyjson_mut_obj_add_strcpy(doc, node, "name", m.name.c_str());
        yyjson_mut_obj_add_strcpy(doc, node, "caption", m.caption.c_str());
        if (m.hotKey != 0u) yyjson_mut_obj_add_uint(doc, node, "hotKey", m.hotKey);
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Checked)) {
            yyjson_mut_obj_add_bool(doc, node, "checked", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Disabled)) {
            yyjson_mut_obj_add_bool(doc, node, "enabled", false);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Hidden)) {
            yyjson_mut_obj_add_bool(doc, node, "visible", false);
        }
        if (!m.remark.empty()) yyjson_mut_obj_add_strcpy(doc, node, "remark", m.remark.c_str());

        while (!stack.empty() && stack.back().level >= m.level) {
            stack.pop_back();
        }
        if (stack.empty()) {
            yyjson_mut_arr_append(root_arr, node);
        } else {
            if (!stack.back().children) {
                stack.back().children = yyjson_mut_arr(doc);
                yyjson_mut_obj_add_val(doc, stack.back().node, "children", stack.back().children);
            }
            yyjson_mut_arr_append(stack.back().children, node);
        }
        stack.push_back(StackEntry{m.level, node, nullptr});
    }
    return root_arr;
}

std::string format_commit_diag_err(const CodeCommitResult& res) {
    if (res.diagnostics.empty()) return "未知编译错误";
    std::string out;
    for (size_t i = 0; i < res.diagnostics.size() && i < 4u; ++i) {
        if (i > 0) out += "; ";
        const auto& d = res.diagnostics[i];
        out += "行 " + std::to_string(d.line) + " [" + d.code + "] " + d.message;
    }
    return out;
}

std::string format_ez_load_diag_err(const std::vector<easy_lang::EzDiagnostic>& diags) {
    std::string out;
    size_t emitted = 0u;
    for (const auto& d : diags) {
        if (!d.is_error) continue;
        if (emitted >= 4u) break;
        if (emitted > 0u) out += "; ";
        if (!d.location.file.empty()) {
            out += d.location.file;
            if (d.location.line > 0u) {
                out += ":" + std::to_string(d.location.line);
            }
            out += " ";
        }
        if (!d.code.empty()) {
            out += "[" + d.code + "] ";
        }
        out += d.message;
        ++emitted;
    }
    if (out.empty() && !diags.empty()) {
        out = diags.front().message;
    }
    return out.empty() ? std::string("加载 .ez 工程失败") : out;
}

} // namespace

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

bool save_project_as_ez_dir(
    const IdeProjectDoc& doc,
    const SdkMetadataIndex& sdk,
    const fs::path& target_dir_or_eproj,
    const EzSaveOptions& opts,
    std::string& out_err,
    fs::path* out_manifest_path) {
    out_err.clear();
    if (out_manifest_path) out_manifest_path->clear();
    if (target_dir_or_eproj.empty()) {
        out_err = "目标工程路径为空";
        return false;
    }

    const auto& raw = doc.raw;
    std::error_code ec;
    fs::path root_dir;
    fs::path manifest_path;
    if (easy_lang::is_eproj_path(target_dir_or_eproj) && !fs::is_directory(target_dir_or_eproj, ec)) {
        manifest_path = target_dir_or_eproj;
        root_dir = manifest_path.has_parent_path() ? manifest_path.parent_path() : fs::path(".");
    } else {
        const fs::path existing = resolve_ez_manifest_path(target_dir_or_eproj);
        if (!existing.empty()) {
            manifest_path = existing;
            root_dir = manifest_path.has_parent_path() ? manifest_path.parent_path() : fs::path(".");
        } else {
            root_dir = target_dir_or_eproj;
        }
    }

    // 1. Build *.eproj manifest with real dependencies ONLY (`compute_used_library_slots`)
    easy_lang::EzManifest manifest;
    manifest.standard = "e26";
    if (!raw.userInfo.programName.empty()) {
        manifest.name = raw.userInfo.programName;
    } else if (!manifest_path.empty()) {
        manifest.name = fs_path_to_utf8(manifest_path.stem());
    } else {
        fs::path name_dir = root_dir;
        if (!name_dir.empty() && name_dir.filename().empty()) {
            name_dir = name_dir.parent_path();
        }
        manifest.name = fs_path_to_utf8(name_dir.filename());
    }
    if (manifest.name.empty()) manifest.name = "EasyApp";

    if (manifest_path.empty()) {
        manifest_path = root_dir / utf8_to_fs_path(easy_lang::default_eproj_filename(manifest.name));
    }

    // Preserve existing sourceDir/formsDir/assetsDir when re-saving an existing *.eproj
    const bool is_mobile_project = eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target);
    easy_lang::EzManifest existing_manifest;
    bool has_existing_manifest = false;
    std::string existing_mobile_eproj_raw;
    ec.clear();
    if (fs::is_regular_file(manifest_path, ec) && !ec) {
        has_existing_manifest = easy_lang::load_ez_manifest_file(manifest_path, existing_manifest);
        if (is_mobile_project) {
            (void)read_text_file_utf8_ez(manifest_path, existing_mobile_eproj_raw);
        }
    } else if (is_mobile_project && !doc.path_utf8.empty()) {
        const fs::path orig_manifest = resolve_ez_manifest_path(utf8_to_fs_path(doc.path_utf8));
        if (!orig_manifest.empty()) {
            (void)read_text_file_utf8_ez(orig_manifest, existing_mobile_eproj_raw);
        }
    }
    const bool inherit_dirs = has_existing_manifest &&
        (opts.source_dir.empty() || opts.source_dir == existing_manifest.source_dir);
    manifest.source_dir = !opts.source_dir.empty()
        ? opts.source_dir
        : (inherit_dirs ? existing_manifest.source_dir : std::string{});
    manifest.forms_dir = !opts.forms_dir.empty()
        ? opts.forms_dir
        : (inherit_dirs ? existing_manifest.forms_dir : std::string{});
    manifest.assets_dir = !opts.assets_dir.empty()
        ? opts.assets_dir
        : (inherit_dirs ? existing_manifest.assets_dir : std::string{});

    if (!manifest.source_dir.empty() && !easy_lang::is_safe_project_rel_path(manifest.source_dir)) {
        out_err = "不安全的 sourceDir 路径：" + manifest.source_dir;
        return false;
    }
    if (!manifest.forms_dir.empty() && !easy_lang::is_safe_project_rel_path(manifest.forms_dir)) {
        out_err = "不安全的 formsDir 路径：" + manifest.forms_dir;
        return false;
    }
    if (!manifest.assets_dir.empty() && !easy_lang::is_safe_project_rel_path(manifest.assets_dir)) {
        out_err = "不安全的 assetsDir 路径：" + manifest.assets_dir;
        return false;
    }

    auto dir_to_prefix = [](std::string rel) -> std::string {
        while (!rel.empty() && rel.back() == '/') rel.pop_back();
        if (!rel.empty()) rel.push_back('/');
        return rel;
    };
    const std::string src_dir_rel = manifest.effective_source_dir();
    const std::string forms_dir_rel = manifest.effective_forms_dir();
    const std::string assets_dir_rel = manifest.effective_assets_dir();
    const std::string src_prefix = dir_to_prefix(src_dir_rel);
    const std::string forms_prefix = dir_to_prefix(forms_dir_rel);
    const std::string assets_prefix = dir_to_prefix(assets_dir_rel);

    ec.clear();
    fs::create_directories(root_dir / utf8_to_fs_path(src_dir_rel), ec);
    if (ec) {
        out_err = "无法创建 e26 源码目录：" + fs_path_to_utf8(root_dir / utf8_to_fs_path(src_dir_rel)) +
                  " (" + ec.message() + ")";
        return false;
    }

    std::unordered_set<std::string> used_paths;
    manifest.version.major = raw.userInfo.major;
    manifest.version.minor = raw.userInfo.minor;
    manifest.version.build = raw.userInfo.build;
    manifest.version.revision = raw.userInfo.revision;
    if (manifest.version.major == 0 && manifest.version.minor == 0 &&
        manifest.version.build == 0 && manifest.version.revision == 0) {
        manifest.version.major = 1;
    }
    manifest.target = raw.systemInfo.target;

    if (!raw.resource.forms.empty()) {
        manifest.entry.window = raw.resource.forms.front().name;
    }
    if (raw.program.mainMethod != 0u) {
        if (const auto* main_h = raw.program.FindHandler(raw.program.mainMethod)) {
            manifest.entry.subprogram = main_h->name;
        }
    }

    // Real project dependencies ONLY — strictly excludes unused IDE-checked libraries!
    // Mobile native projects (`AndroidApp` / `HarmonyApp` / `MobileApp`) compile via `openeasy-mobilec`
    // rather than desktop bytecode slots, so preserve all non-desktop library references instead of pruning.
    if (is_mobile_project) {
        auto is_desktop_lib = [](const std::string& stem, std::string_view guid) -> bool {
            if (stem.empty() || stem == "ert" || stem == "krnln" ||
                stem == "win32" || stem == "algui") {
                return true;
            }
            if (!guid.empty() &&
                (edk::runtime::same_id(guid, edk::abi::kErtLibraryGuid) ||
                 edk::runtime::same_id(guid, edk::abi::kCoreLibraryGuid) ||
                 edk::runtime::same_id(guid, edk::abi::kWin32LibraryGuid) ||
                 edk::runtime::same_id(guid, edk::abi::kAlGuiLibraryGuid))) {
                return true;
            }
            return false;
        };
        std::unordered_set<std::string> seen_mobile_stems;
        for (const auto& lib : raw.program.libraries) {
            const std::string stem = normalize_lib_stem(lib.file);
            if (is_desktop_lib(stem, lib.guid)) continue;
            if (!seen_mobile_stems.insert(stem).second) continue;
            easy_lang::EzLibraryRef ref;
            ref.stem = stem;
            ref.guid = lib.guid;
            if (lib.major > 0u || lib.minor > 0u) {
                ref.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
            }
            manifest.libraries.push_back(std::move(ref));
        }
        if (manifest.libraries.empty() && has_existing_manifest) {
            for (const auto& lib : existing_manifest.libraries) {
                const std::string stem = normalize_lib_stem(lib.stem);
                if (is_desktop_lib(stem, lib.guid)) continue;
                if (!seen_mobile_stems.insert(stem).second) continue;
                easy_lang::EzLibraryRef ref = lib;
                ref.stem = stem;
                manifest.libraries.push_back(std::move(ref));
            }
        }
        if (manifest.libraries.empty()) {
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"mobile_core", "", "1.0", false});
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"mobile_ui", "", "1.0", false});
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"mobile_stdlib", "", "1.0", false});
            manifest.libraries.push_back(easy_lang::EzLibraryRef{"miniert", "", "0.1", false});
        }
    } else {
        const std::set<uint32_t> used_slots = compute_used_library_slots(raw, sdk);
        if (raw.program.libraries.empty()) {
            easy_lang::EzLibraryRef core_ref;
            core_ref.stem = "ert";
            core_ref.guid = edk::abi::kErtLibraryGuid;
            core_ref.min_version = "1.0";
            manifest.libraries.push_back(std::move(core_ref));
        } else {
            for (size_t slot = 0; slot < raw.program.libraries.size(); ++slot) {
                if (slot != 0u && used_slots.count(static_cast<uint32_t>(slot)) == 0u) {
                    continue;
                }
                const auto& lib = raw.program.libraries[slot];
                easy_lang::EzLibraryRef ref;
                ref.stem = normalize_lib_stem(lib.file);
                if (ref.stem.empty() && slot == 0u) ref.stem = "ert";
                ref.guid = lib.guid;
                if (lib.major > 0u || lib.minor > 0u) {
                    ref.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
                }
                manifest.libraries.push_back(std::move(ref));
            }
        }
    }

    // Conditions
    if (raw.compileConditions.present && !raw.compileConditions.labels.empty()) {
        if (const auto* act = raw.compileConditions.ActiveLabel()) {
            manifest.conditions.active = *act;
        }
        const size_t n = raw.compileConditions.labels.size();
        for (size_t i = 0; i < n; ++i) {
            easy_lang::EzConditionProfile prof;
            prof.label = raw.compileConditions.labels[i];
            if (i < raw.compileConditions.macros.size()) {
                prof.macros = split_macro_list(raw.compileConditions.macros[i]);
            }
            manifest.conditions.profiles.push_back(std::move(prof));
        }
    }

    // Modules
    for (const auto& mod : raw.moduleRecords.modules) {
        easy_lang::EzModuleRef mref;
        mref.path = !mod.path.empty() ? mod.path : mod.name;
        if (!mod.name.empty() && mod.name != mref.path) mref.alias = mod.name;
        mref.re_export = (!mod.legacy && ((mod.flags & 1u) != 0u || mod.hidden));
        manifest.modules.push_back(std::move(mref));
    }

    // Metadata & program icon
    manifest.metadata.author = raw.userInfo.author;
    manifest.metadata.email = raw.userInfo.email;
    manifest.metadata.homepage = raw.userInfo.homepage;
    manifest.metadata.copyright = raw.userInfo.copyright;
    manifest.metadata.description = raw.userInfo.programDescription;
    manifest.metadata.debug_args = raw.program.debugCommand;
    if (!raw.program.programIcon.empty()) {
        const std::string icon_rel = alloc_unique_rel_path(used_paths, assets_prefix, "app", ".ico");
        if (!write_bytes_atomic_ez(root_dir / utf8_to_fs_path(icon_rel),
                                   raw.program.programIcon.data(),
                                   raw.program.programIcon.size(),
                                   out_err)) {
            return false;
        }
        manifest.metadata.icon = "@file:" + icon_rel;
    }

    // 2. Export Forms (`<sourceDir>/<win>.ui.ez` or `.ui.json`, plus `<formsDir>/<win>.<unit>.bin` for Win32 blobs)
    std::unordered_set<uint32_t> ui_resource_const_ids;
    std::unordered_map<uint32_t, std::string> form_stem_by_id;

    for (size_t fi = 0; fi < raw.resource.forms.size(); ++fi) {
        const auto& form = raw.resource.forms[fi];
        const std::string base_stem = sanitize_filename_stem(form.name, "窗口" + std::to_string(fi + 1));
        const bool is_mobile_form = is_mobile_project;
        const std::string ui_ext = (is_mobile_form || opts.emit_ui_dsl) ? ".ui.ez" : ".ui.json";
        const std::string ui_rel = alloc_unique_rel_path(used_paths, src_prefix, base_stem, ui_ext);
        // Recover final deduplicated stem so paired `<stem>.win.ez` matches `<stem>.ui.ez`
        std::string paired_stem = ui_rel.substr(src_prefix.size());
        paired_stem.resize(paired_stem.size() - ui_ext.size());
        if (form.id != 0u) form_stem_by_id[form.id] = paired_stem;

        std::string paired_asm_name;
        if (const size_t aidx = assembly_index_for_form(raw, form); aidx < raw.program.assemblies.size()) {
            paired_asm_name = raw.program.assemblies[aidx].name;
        }

        if (is_mobile_form) {
            std::string mobile_ui;
            if (auto mit = doc.mobile_page_uis.find(form.name); mit != doc.mobile_page_uis.end() && !mit->second.empty()) {
                mobile_ui = mit->second;
            } else {
                mobile_ui = default_mobile_page_ui_ez(
                    raw.systemInfo.target, raw.userInfo.programName, form.name, fi == 0u);
            }
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(ui_rel), mobile_ui, out_err)) {
                return false;
            }
            continue;
        }

        const auto algui_desc = eobjparse::universal::describe(form);
        const bool is_algui_form =
            (algui_desc.id != 0u) ||
            (raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp);

        std::string ui_json_str;
        if (is_algui_form) {
            if (algui_desc.layoutId != 0u) ui_resource_const_ids.insert(algui_desc.layoutId);
            if (algui_desc.styleId != 0u) ui_resource_const_ids.insert(algui_desc.styleId);

            const auto* layout_c = eobjparse::universal::layout(raw.resource, form);
            const auto* style_c = eobjparse::universal::style(raw.resource, form);

            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
                yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
            yyjson_mut_doc_set_root(mdoc.get(), root);

            int64_t ver = 1;
            yyjson_mut_val* win_val = nullptr;
            if (layout_c && !layout_c->decodedValue.text.empty()) {
                const std::string& ltxt = layout_c->decodedValue.text;
                std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> ldoc(
                    yyjson_read(ltxt.data(), ltxt.size(), kJsoncFlags), yyjson_doc_free);
                if (ldoc) {
                    yyjson_val* lr = yyjson_doc_get_root(ldoc.get());
                    if (yyjson_val* lv = yyjson_obj_get(lr, "version"); yyjson_is_int(lv)) {
                        ver = yyjson_get_sint(lv);
                    }
                    if (yyjson_val* lw = yyjson_obj_get(lr, "window"); yyjson_is_obj(lw)) {
                        win_val = yyjson_val_mut_copy(mdoc.get(), lw);
                    }
                }
            }
            if (!win_val) {
                win_val = yyjson_mut_obj(mdoc.get());
                yyjson_mut_obj_add_strcpy(mdoc.get(), win_val, "title", form.name.c_str());
                yyjson_mut_obj_add_sint(mdoc.get(), win_val, "width", form.units.empty() ? 400 : form.units.front().width);
                yyjson_mut_obj_add_sint(mdoc.get(), win_val, "height", form.units.empty() ? 280 : form.units.front().height);
                yyjson_mut_obj_add_val(mdoc.get(), win_val, "children", yyjson_mut_arr(mdoc.get()));
            }

            yyjson_mut_obj_add_sint(mdoc.get(), root, "version", ver);
            yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "algui");
            yyjson_mut_obj_add_str(mdoc.get(), root, "kind",
                                   eobjparse::universal::is_page(form) ? "algui_page" : "algui_window");
            yyjson_mut_obj_add_strcpy(mdoc.get(), root, "name", form.name.c_str());
            if (!paired_asm_name.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), root, "assembly", paired_asm_name.c_str());
            }
            if (style_c && !style_c->decodedValue.text.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), root, "styleCss", style_c->decodedValue.text.c_str());
            }
            yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_val);
            ui_json_str = serialize_yyjson_mut(mdoc.get(), true);
        } else {
            // Win32 form export
            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
                yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
            yyjson_mut_doc_set_root(mdoc.get(), root);

            yyjson_mut_obj_add_sint(mdoc.get(), root, "version", 1);
            yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "win32");
            yyjson_mut_obj_add_str(mdoc.get(), root, "kind", "win32_form");
            yyjson_mut_obj_add_strcpy(mdoc.get(), root, "name", form.name.c_str());
            if (!paired_asm_name.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), root, "assembly", paired_asm_name.c_str());
            }

            std::unordered_map<uint32_t, std::vector<size_t>> children_by_parent;
            std::vector<std::string> used_ext_libs;
            // 从各父组件 childIds 里的 0 分页分隔符还原子组件所属子夹，
            // 保存为 JSON 时带上 tabPage，保证「子夹: N」不丢失。
            std::unordered_map<uint32_t, int32_t> tab_page_of_unit;
            for (const auto& pu : form.units) {
                if (pu.childIds.empty()) continue;
                if (std::find(pu.childIds.begin(), pu.childIds.end(), 0u) == pu.childIds.end()) continue;
                int32_t page = 0;
                for (uint32_t cid : pu.childIds) {
                    if (cid == 0u) {
                        ++page;
                        continue;
                    }
                    tab_page_of_unit[cid] = page;
                }
            }
            yyjson_mut_val* win_obj = nullptr;
            if (!form.units.empty()) {
                const uint32_t root_id = form.units.front().id;
                std::unordered_set<uint32_t> known_ids;
                for (const auto& u : form.units) known_ids.insert(u.id);
                for (size_t ui = 1; ui < form.units.size(); ++ui) {
                    uint32_t pid = form.units[ui].parent;
                    if (pid == 0u || !known_ids.count(pid)) pid = root_id;
                    children_by_parent[pid].push_back(ui);
                }
                win_obj = build_win32_unit_json(
                    mdoc.get(), form, 0, children_by_parent, sdk, root_dir, forms_prefix, paired_stem, used_paths, used_ext_libs, tab_page_of_unit, true, out_err);
                if (!win_obj) return false;
            } else {
                win_obj = yyjson_mut_obj(mdoc.get());
            }
            if (!used_ext_libs.empty()) {
                yyjson_mut_val* using_arr = yyjson_mut_arr(mdoc.get());
                for (const std::string& lib_stem : used_ext_libs) {
                    yyjson_mut_arr_add_strcpy(mdoc.get(), using_arr, lib_stem.c_str());
                }
                yyjson_mut_obj_add_val(mdoc.get(), root, "using", using_arr);
            }
            yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_obj);
            if (!form.menus.empty()) {
                yyjson_mut_obj_add_val(mdoc.get(), root, "menus", build_win32_menus_json(mdoc.get(), form.menus));
            }
            ui_json_str = serialize_yyjson_mut(mdoc.get(), true);
        }

        if (opts.emit_ui_dsl) {
            easy_lang::UiConvertOptions uopts;
            uopts.pretty = true;
            uopts.default_backend = is_algui_form ? "algui" : "win32";
            const auto conv = easy_lang::json_to_eui(ui_json_str, uopts);
            if (!conv.ok) {
                out_err = "转换窗口「" + form.name + "」为 .ui.ez 失败: " + conv.error;
                return false;
            }
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(ui_rel), conv.output, out_err)) {
                return false;
            }
        } else {
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(ui_rel), ui_json_str, out_err)) {
                return false;
            }
        }
    }

    // 3. Export Assemblies (`<sourceDir>/*.ez`, `*.cls.ez`, `*.win.ez`)
    const auto visible = compute_program_tree_assembly_visibility(raw);
    for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
        if (i < visible.size() && visible[i] == 0u) continue;
        const auto& a = raw.program.assemblies[i];

        std::string suffix = ".ez";
        std::string stem;
        if (a.IsWindow() || (a.owner != 0u && form_stem_by_id.count(a.owner) > 0u)) {
            suffix = ".win.ez";
            if (auto it = form_stem_by_id.find(a.owner); it != form_stem_by_id.end()) {
                stem = it->second;
            }
        } else if (a.IsClass()) {
            suffix = ".cls.ez";
        }
        if (stem.empty()) {
            stem = sanitize_filename_stem(a.name, "asm_" + std::to_string(i + 1));
        }

        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, stem, suffix);
        const fs::path dst_file = root_dir / utf8_to_fs_path(rel);
        std::string body = ensure_version_header(ec::core::format_assembly_source(raw, i, &sdk));
        if (is_mobile_project) {
            std::string mobile_preamble;
            std::string existing_src;
            if (read_text_file_utf8_ez(dst_file, existing_src)) {
                mobile_preamble = extract_mobile_preamble(existing_src);
            }
            if (mobile_preamble.empty() && !doc.path_utf8.empty()) {
                const fs::path orig_root = resolve_ez_project_root(utf8_to_fs_path(doc.path_utf8));
                if (!orig_root.empty() && read_text_file_utf8_ez(orig_root / utf8_to_fs_path(rel), existing_src)) {
                    mobile_preamble = extract_mobile_preamble(existing_src);
                }
            }
            if (mobile_preamble.empty() && !doc.path_utf8.empty()) {
                mobile_preamble = lookup_mobile_preamble(doc.path_utf8, a.id);
            }
            if (!mobile_preamble.empty()) {
                body = inject_mobile_preamble(std::move(body), mobile_preamble);
                store_mobile_preamble(fs_path_to_utf8(manifest_path), a.id, std::move(mobile_preamble));
            }
        }
        if (!write_text_atomic_ez(dst_file, body, out_err)) {
            return false;
        }
    }

    // 4. Export Globals (`<sourceDir>/globals.global.ez`) — 排除隐藏的易模块全局变量桩
    if (std::any_of(raw.program.globals.begin(), raw.program.globals.end(),
                    [](const auto& g) { return (g.flags & 0x0200u) == 0u; })) {
        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "globals", ".global.ez");
        const std::string body = ensure_version_header(ec::core::format_globals_source(raw, &sdk));
        if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), body, out_err)) {
            return false;
        }
    }

    // 5. Export DataTypes (`<sourceDir>/types.type.ez`) — 排除隐藏的易模块数据类型桩
    if (std::any_of(raw.program.dataTypes.begin(), raw.program.dataTypes.end(),
                    [](const auto& dt) { return (dt.flags & 0x02u) == 0u; })) {
        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "types", ".type.ez");
        const std::string body = ensure_version_header(ec::core::format_datatypes_source(raw, &sdk));
        if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), body, out_err)) {
            return false;
        }
    }

    // 6. Export External / DLL Commands (`<sourceDir>/extern.extern.ez`) — 排除隐藏的易模块 DLL 桩
    if (std::any_of(raw.program.dllCommands.begin(), raw.program.dllCommands.end(),
                    [](const auto& d) { return (d.flags & 0x04u) == 0u; })) {
        const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "extern", ".extern.ez");
        const std::string body = ensure_version_header(ec::core::format_dll_commands_source(raw, &sdk));
        if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), body, out_err)) {
            return false;
        }
    }

    // 7. Export Constants & Binary Assets (`<sourceDir>/consts.const.ez` + `<assetsDir>/*`)
    {
        std::string const_buf;
        for (size_t ci = 0; ci < raw.resource.constants.size(); ++ci) {
            const auto& c = raw.resource.constants[ci];
            if (c.hidden) continue;
            if (ui_resource_const_ids.count(c.id) > 0u) continue;
            const std::string cname = ec::core::clean_field(c.name);
            if (cname.empty()) continue;
            const std::string pub = eobjparse::sections::IsConstantPublic(c.type) ? "公开" : "";
            const std::string rem = ec::core::clean_field(c.remark);

            auto append_decl = [&](std::string_view directive, const std::string& val_expr) {
                const_buf += std::string(directive) + " " + cname + ", " + val_expr;
                if (!pub.empty() || !rem.empty()) {
                    const_buf += ", " + pub;
                    if (!rem.empty()) const_buf += ", " + rem;
                }
                const_buf.push_back('\n');
            };

            if (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound) {
                const auto& bin = !c.decodedValue.binary.empty() ? c.decodedValue.binary : c.rawValue;
                const std::string ext = guess_binary_asset_ext(c.kind, bin);
                const std::string ast_stem = sanitize_filename_stem(
                    cname, (c.kind == edk::ids::ResourceKind::Picture ? "pic_" : "snd_") + std::to_string(ci + 1));
                const std::string rel = alloc_unique_rel_path(used_paths, assets_prefix, ast_stem, ext);
                if (!write_bytes_atomic_ez(root_dir / utf8_to_fs_path(rel), bin.data(), bin.size(), out_err)) {
                    return false;
                }
                append_decl(c.kind == edk::ids::ResourceKind::Picture ? ".图片" : ".声音",
                            "\"@file:" + rel + "\"");
                continue;
            }

            if (c.kind == edk::ids::ResourceKind::Constant) {
                using CVK = eobjparse::sections::ConstantValue::Kind;
                if (c.decodedValue.kind == CVK::Text && text_constant_needs_asset_file(c.decodedValue.text)) {
                    const std::string ast_stem = sanitize_filename_stem(cname, "const_" + std::to_string(ci + 1));
                    const std::string rel = alloc_unique_rel_path(used_paths, assets_prefix, ast_stem, ".txt");
                    if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel), c.decodedValue.text, out_err)) {
                        return false;
                    }
                    append_decl(".常量", "\"@file:" + rel + "\"");
                } else {
                    std::string val_expr;
                    switch (c.decodedValue.kind) {
                        case CVK::Empty:    val_expr = ""; break;
                        case CVK::Number:   val_expr = ec::core::format_double_val(c.decodedValue.number); break;
                        case CVK::Boolean:  val_expr = (c.decodedValue.booleanRaw != 0) ? "真" : "假"; break;
                        case CVK::DateTime: val_expr = ec::core::format_ole_date_val(c.decodedValue.dateTime); break;
                        case CVK::Text:     val_expr = "\"" + c.decodedValue.text + "\""; break;
                        case CVK::UInt64:   val_expr = std::to_string(c.decodedValue.uint64Value); break;
                        default:            val_expr = ec::core::format_constant_display(c); break;
                    }
                    append_decl(".常量", val_expr);
                }
            }
        }
        if (!const_buf.empty()) {
            const std::string rel = alloc_unique_rel_path(used_paths, src_prefix, "consts", ".const.ez");
            if (!write_text_atomic_ez(root_dir / utf8_to_fs_path(rel),
                                      ensure_version_header(std::move(const_buf)), out_err)) {
                return false;
            }
        }
    }

    // 8. Clean up orphaned managed source files in exclusive sourceDir (e.g. after renaming/deleting an assembly
    //    or consolidating split *.global.ez / *.type.ez / *.extern.ez files) so they are never reloaded as duplicates.
    {
        const fs::path src_dir_abs = root_dir / utf8_to_fs_path(src_dir_rel);
        std::string norm_src_dir = src_dir_rel;
        std::replace(norm_src_dir.begin(), norm_src_dir.end(), '\\', '/');
        while (!norm_src_dir.empty() && norm_src_dir.back() == '/') norm_src_dir.pop_back();

        bool shared_with_sibling_eproj = false;
        std::error_code sec;
        for (const auto& entry : fs::directory_iterator(root_dir, sec)) {
            if (sec) break;
            if (!entry.is_regular_file(sec)) continue;
            if (!easy_lang::is_eproj_path(entry.path())) continue;
            std::error_code eq_ec;
            if (fs::equivalent(entry.path(), manifest_path, eq_ec) && !eq_ec) continue;
            easy_lang::EzManifest other_mf;
            if (easy_lang::load_ez_manifest_file(entry.path(), other_mf)) {
                std::string other_src = other_mf.effective_source_dir();
                std::replace(other_src.begin(), other_src.end(), '\\', '/');
                while (!other_src.empty() && other_src.back() == '/') other_src.pop_back();
                if (to_lower_ascii(other_src) == to_lower_ascii(norm_src_dir)) {
                    shared_with_sibling_eproj = true;
                    break;
                }
            }
        }

        if (!shared_with_sibling_eproj && fs::is_directory(src_dir_abs, sec) && !sec) {
            auto is_managed_source_file = [](const fs::path& p) -> bool {
                const std::string low = to_lower_ascii(fs_path_to_utf8(p.filename()));
                return low.ends_with(".ez") || low.ends_with(".ui.json");
            };
            std::vector<fs::path> stale_files;
            for (fs::recursive_directory_iterator it(src_dir_abs, sec), end; it != end && !sec; it.increment(sec)) {
                const fs::path cur = it->path();
                const std::string fname_low = to_lower_ascii(fs_path_to_utf8(cur.filename()));
                if (it->is_directory(sec)) {
                    if (fname_low == ".easy" || fname_low == ".git" || fname_low == ".openeasy_backup") {
                        it.disable_recursion_pending();
                    }
                    continue;
                }
                if (!it->is_regular_file(sec) || !is_managed_source_file(cur)) continue;
                std::error_code rel_ec;
                const fs::path rel_p = fs::relative(cur, root_dir, rel_ec);
                if (rel_ec) continue;
                std::string rel_str = fs_path_to_utf8(rel_p);
                std::replace(rel_str.begin(), rel_str.end(), '\\', '/');
                if (used_paths.count(to_lower_ascii(rel_str)) == 0u) {
                    stale_files.push_back(cur);
                }
            }
            for (const auto& stale : stale_files) {
                std::error_code rm_ec;
                fs::remove(stale, rm_ec);
            }
        }
    }

    // 9. Save `*.eproj` manifest (preserving mobile extra fields such as `packageName`, `entry`, `externalBindings`, `"target": "MobileApp"`)
    bool wrote_mobile_manifest = false;
    if (is_mobile_project && !existing_mobile_eproj_raw.empty()) {
        const std::string fresh_json = easy_lang::write_ez_manifest(manifest, true);
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> fresh_doc(
            yyjson_read(fresh_json.data(), fresh_json.size(), kJsoncFlags), yyjson_doc_free);
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> old_doc(
            yyjson_read(existing_mobile_eproj_raw.data(), existing_mobile_eproj_raw.size(), kJsoncFlags),
            yyjson_doc_free);
        yyjson_val* old_root = old_doc ? yyjson_doc_get_root(old_doc.get()) : nullptr;
        if (fresh_doc && old_root && yyjson_is_obj(old_root)) {
            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
                yyjson_doc_mut_copy(fresh_doc.get(), nullptr), yyjson_mut_doc_free);
            yyjson_mut_val* root = mdoc ? yyjson_mut_doc_get_root(mdoc.get()) : nullptr;
            if (root && yyjson_mut_is_obj(root)) {
                if (manifest.target == eobjparse::sections::CompileTarget::AndroidNativeApp) {
                    if (yyjson_val* old_target = yyjson_obj_get(old_root, "target");
                        old_target && yyjson_is_str(old_target)) {
                        const std::string_view tsv(yyjson_get_str(old_target), yyjson_get_len(old_target));
                        if (to_lower_ascii(trim_sv(tsv)) == "mobileapp") {
                            yyjson_mut_obj_remove_key(root, "target");
                            yyjson_mut_obj_add_str(mdoc.get(), root, "target", "MobileApp");
                        }
                    }
                }
                if (yyjson_val* old_entry = yyjson_obj_get(old_root, "entry");
                    old_entry && yyjson_is_obj(old_entry)) {
                    yyjson_mut_val* cur_entry = yyjson_mut_obj_get(root, "entry");
                    if (!cur_entry || !yyjson_mut_is_obj(cur_entry)) {
                        yyjson_mut_obj_remove_key(root, "entry");
                        yyjson_mut_obj_add_val(mdoc.get(), root, "entry",
                                               yyjson_val_mut_copy(mdoc.get(), old_entry));
                    } else {
                        size_t eidx = 0, emax = 0;
                        yyjson_val* ek = nullptr;
                        yyjson_val* ev = nullptr;
                        yyjson_obj_foreach(old_entry, eidx, emax, ek, ev) {
                            if (!yyjson_is_str(ek)) continue;
                            const char* kstr = yyjson_get_str(ek);
                            const size_t klen = yyjson_get_len(ek);
                            if (yyjson_mut_obj_getn(cur_entry, kstr, klen) == nullptr) {
                                yyjson_mut_obj_put(
                                    cur_entry,
                                    yyjson_mut_strncpy(mdoc.get(), kstr, klen),
                                    yyjson_val_mut_copy(mdoc.get(), ev));
                            }
                        }
                    }
                }
                size_t oidx = 0, omax = 0;
                yyjson_val* ok = nullptr;
                yyjson_val* ov = nullptr;
                yyjson_obj_foreach(old_root, oidx, omax, ok, ov) {
                    if (!yyjson_is_str(ok)) continue;
                    const char* kstr = yyjson_get_str(ok);
                    const size_t klen = yyjson_get_len(ok);
                    const std::string_view ksv(kstr, klen);
                    if (ksv == "standard" || ksv == "name" || ksv == "target" ||
                        ksv == "sourceDir" || ksv == "formsDir" || ksv == "assetsDir" ||
                        ksv == "version" || ksv == "entry" || ksv == "libraries" ||
                        ksv == "conditions" || ksv == "modules" || ksv == "sources" ||
                        ksv == "metadata" || ksv == "build") {
                        continue;
                    }
                    if (yyjson_mut_obj_getn(root, kstr, klen) == nullptr) {
                        yyjson_mut_obj_put(
                            root,
                            yyjson_mut_strncpy(mdoc.get(), kstr, klen),
                            yyjson_val_mut_copy(mdoc.get(), ov));
                    }
                }
                std::string merged_json = serialize_yyjson_mut(mdoc.get(), true);
                if (!merged_json.empty()) {
                    if (merged_json.back() != '\n') merged_json.push_back('\n');
                    if (!write_text_atomic_ez(manifest_path, merged_json, out_err)) {
                        return false;
                    }
                    wrote_mobile_manifest = true;
                }
            }
        }
    }
    if (!wrote_mobile_manifest) {
        if (!easy_lang::save_ez_manifest_file(manifest_path, manifest, &out_err)) {
            return false;
        }
    }

    // 9. Save `.easy/<stem>.workspace.json` (IDE-local state, separate from `*.eproj`)
    if (opts.write_workspace_state) {
        easy_lang::EzWorkspaceState ws;
        ws.version = 1;
        ws.open_tabs = opts.open_tabs;
        ws.active_tab = opts.active_tab;
        std::unordered_set<std::string> seen_ide_libs;
        for (const auto& raw_lib : opts.ide_enabled_libraries) {
            const std::string stem = normalize_lib_stem(raw_lib);
            if (!stem.empty() && seen_ide_libs.insert(stem).second) {
                ws.ide_enabled_libraries.push_back(stem);
            }
        }
        ws.active_condition_profile = opts.active_condition_profile;
        ws.active_build_target = opts.active_build_target;
        const fs::path ws_path = easy_lang::workspace_file_for_eproj(manifest_path);
        if (!easy_lang::save_ez_workspace_state_file(ws_path, ws, &out_err)) {
            return false;
        }
    }

    // 10. Create `.gitignore` ignoring `.easy/` and `debug_out/` if absent
    if (opts.write_gitignore) {
        const fs::path gi = root_dir / ".gitignore";
        ec.clear();
        if (!fs::exists(gi, ec)) {
            (void)write_text_atomic_ez(gi, ".easy/\ndebug_out/\nbuild/\n*.exe\n*.dll\n", out_err);
            out_err.clear();
        }
    }

    if (out_manifest_path) *out_manifest_path = manifest_path;
    return true;
}

bool load_project_from_ez_dir(
    const fs::path& dir_or_eproj,
    const SdkMetadataIndex& sdk,
    IdeProjectDoc& out_doc,
    easy_lang::EzWorkspaceState* out_ws,
    std::string& out_err,
    StatementPolicy stmt_policy) {
    out_err.clear();
    if (out_ws) *out_ws = easy_lang::EzWorkspaceState{};

    const fs::path resolved_manifest = resolve_ez_manifest_path(dir_or_eproj);
    const fs::path load_target = !resolved_manifest.empty() ? resolved_manifest : dir_or_eproj;

    bool is_mobile_manifest = false;
    if (!resolved_manifest.empty()) {
        easy_lang::EzManifest probe_mf;
        if (easy_lang::load_ez_manifest_file(resolved_manifest, probe_mf) &&
            eobjparse::sections::IsMobileNativeTarget(probe_mf.target)) {
            is_mobile_manifest = true;
        }
    }
    const StatementPolicy effective_stmt_policy =
        is_mobile_manifest ? StatementPolicy::PreservePending : stmt_policy;

    easy_lang::EzCompileLoadOptions opts;
    opts.require_manifest = true;
    opts.auto_inject_ui_providers = true;
    opts.strict_win32_blobs = true;
    opts.strict_assets = true;
    opts.skip_statement_bodies = true;
    opts.lenient_unknown_types = (effective_stmt_policy == StatementPolicy::PreservePending);

    opts.enrich_library = [&sdk](size_t slot, eobjparse::sections::LibraryDescriptor& desc) {
        if (slot == 0u) {
            desc.name = "Easy Runtime";
            if (const auto* s0 = sdk.find_library_info(0u)) {
                if (edk::runtime::from_guid(s0->guid) == edk::runtime::CoreKind::Ert) {
                    if (!s0->name.empty()) desc.name = s0->name;
                    desc.major = static_cast<uint32_t>(std::max<int32_t>(0, s0->major_ver));
                    desc.minor = static_cast<uint32_t>(std::max<int32_t>(0, s0->minor_ver));
                }
            }
            return;
        }
        const std::string want = normalize_lib_stem(desc.file);
        if (want.empty()) return;
        for (const auto& [sdk_slot, info] : sdk.library_infos()) {
            (void)sdk_slot;
            if (normalize_lib_stem(info.file_stem) == want) {
                if (desc.guid.empty() && !info.guid.empty()) desc.guid = info.guid;
                if (!info.name.empty()) desc.name = info.name;
                if (desc.major == 0u && desc.minor == 0u) {
                    desc.major = static_cast<uint32_t>(std::max<int32_t>(0, info.major_ver));
                    desc.minor = static_cast<uint32_t>(std::max<int32_t>(0, info.minor_ver));
                }
                break;
            }
        }
    };

    opts.resolve_external_type = [&sdk](const eobjparse::Project& proj, std::string_view type_name) -> uint32_t {
        return resolve_dsl_type_for_project(proj, sdk, type_name);
    };

    bool any_module_resolved = false;
    opts.resolve_module_path = [&any_module_resolved](const fs::path& root_dir, std::string_view recorded) -> fs::path {
        const std::string resolved = resolve_module_reference_path_cached(recorded, fs_path_to_utf8(root_dir));
        if (!resolved.empty()) any_module_resolved = true;
        return resolved.empty() ? fs::path{} : utf8_to_fs_path(resolved);
    };

    easy_lang::EzCompileLoadResult loaded;
    if (!easy_lang::load_ez_project_for_compile(load_target, loaded, opts)) {
        out_err = format_ez_load_diag_err(loaded.diagnostics);
        return false;
    }
    if (!loaded.diagnostics.empty()) {
        out_err = format_ez_load_diag_err(loaded.diagnostics);
    }

    const fs::path manifest_path = !loaded.manifest_path.empty() ? loaded.manifest_path : resolved_manifest;
    const std::string manifest_utf8 = fs_path_to_utf8(manifest_path);
    if (out_ws) {
        fs::path ws_path;
        if (loaded.scan.has_workspace && !loaded.scan.workspace_rel_path.empty()) {
            ws_path = loaded.root_dir / utf8_to_fs_path(loaded.scan.workspace_rel_path);
        } else if (!manifest_path.empty()) {
            ws_path = easy_lang::workspace_file_for_eproj(manifest_path);
        }
        std::error_code ws_ec;
        if (!ws_path.empty() && fs::is_regular_file(ws_path, ws_ec) && !ws_ec) {
            std::string ws_err;
            (void)easy_lang::load_ez_workspace_state_file(ws_path, *out_ws, &ws_err);
        }
    }

    eobjparse::Project proj = std::move(loaded.project);
    proj.resource.present = true;
    sync_library_requirements(proj);

    // Sync AlGUI forms so layout-declared controls bind to live SDK type IDs before compiling assembly code.
    bool resynced_universal_form = false;
    for (size_t fi = 0; fi < proj.resource.forms.size(); ++fi) {
        if (eobjparse::universal::is_form(proj.resource.forms[fi])) {
            (void)sync_universal_form(proj, fi, sdk);
            resynced_universal_form = true;
        }
    }

    // Compile each user assembly body via IDE's statement compiler (preserving comments, blank lines,
    // StatementPolicy, .属性 validation, and PackageInfo).
    // 先将用户程序集源码按 assembly.id 建索引，再把 PASS 1.5 的部分模块类型桩升级为完整模块桩
    // （含公开子程序/类方法/全局变量/DLL/常量），避免数组下标漂移且让后续语句编译直接拿到完整模块签名。
    std::unordered_map<uint32_t, std::string> asm_sources_by_id;
    const size_t initial_asm_count = std::min(proj.program.assemblies.size(), loaded.assembly_sources.size());
    for (size_t i = 0; i < initial_asm_count; ++i) {
        if (!loaded.assembly_sources[i].empty()) {
            asm_sources_by_id.emplace(proj.program.assemblies[i].id, loaded.assembly_sources[i]);
        }
    }
    if (!proj.moduleRecords.modules.empty() && any_module_resolved) {
        sync_missing_module_stubs(proj, fs_path_to_utf8(loaded.root_dir), {}, /*force_upgrade_partial=*/true);
    }

    // 惰性暂存辅助：PreservePending 交互式打开大工程时，除首个用户程序集立即编译外，其余程序集直接把
    // 原始语句行按 0x6A/kPendingText/0x40 暂存进 handler 语句流（O(行数)，跳过全量语法与符号编译），
    // 打开对应代码页可直接无损展示源码，在编辑/保存/构建时再按需实体化编译。
    auto stage_deferred_assembly_source = [&](size_t asm_index, std::string_view src_utf8) -> bool {
        if (asm_index >= proj.program.assemblies.size()) return false;
        auto& a = proj.program.assemblies[asm_index];
        for (const auto& f : proj.resource.forms) {
            if (eobjparse::universal::is_form(f) &&
                (f.record.assemblyId == a.id ||
                 (!f.name.empty() && a.name == "窗口程序集_" + f.name))) {
                return false;
            }
        }

        auto is_decl_kw = [](std::string_view trimmed, std::string_view kw) -> bool {
            if (!trimmed.starts_with(kw)) return false;
            if (trimmed.size() == kw.size()) return true;
            const unsigned char next = static_cast<unsigned char>(trimmed[kw.size()]);
            return next <= 0x20u || next == ',';
        };

        struct StagedSub {
            std::string name;
            std::vector<std::string_view> body_lines;
            bool body_started = false;
        };
        std::vector<std::string_view> lines;
        detail::split_lines(src_utf8, lines);
        std::vector<StagedSub> staged_subs;
        for (std::string_view raw : lines) {
            const std::string_view trimmed = trim_sv(raw);
            if (is_decl_kw(trimmed, ".包名") || is_decl_kw(trimmed, ".布局")) {
                return false;
            }
            if (is_decl_kw(trimmed, ".子程序")) {
                std::string_view rest = trim_sv(trimmed.substr(std::string_view(".子程序").size()));
                if (rest.find("，") != std::string_view::npos) return false;
                const size_t comma = rest.find(',');
                if (comma != std::string_view::npos) rest = rest.substr(0, comma);
                StagedSub sub;
                sub.name = std::string(trim_sv(rest));
                staged_subs.push_back(std::move(sub));
                continue;
            }
            if (staged_subs.empty()) continue;
            auto& sub = staged_subs.back();
            if (is_decl_kw(trimmed, ".参数") || is_decl_kw(trimmed, ".局部变量") ||
                is_decl_kw(trimmed, ".属性")) {
                if (sub.body_started) return false;
                continue;
            }
            if (!sub.body_started && trimmed.empty()) continue;
            sub.body_started = true;
            sub.body_lines.push_back(raw);
        }

        std::vector<eobjparse::sections::Handler*> asm_handlers;
        for (auto& h : proj.program.handlers) {
            if (h.assembly == a.id) asm_handlers.push_back(&h);
        }
        if (staged_subs.size() != asm_handlers.size()) return false;
        for (size_t k = 0; k < staged_subs.size(); ++k) {
            if (staged_subs[k].name != asm_handlers[k]->name) return false;
        }

        const auto charset = proj.Charset();
        std::vector<eobjparse::sections::HandlerCode> next_codes;
        next_codes.resize(asm_handlers.size());
        std::vector<uint8_t> stream;
        for (size_t k = 0; k < staged_subs.size(); ++k) {
            auto& blines = staged_subs[k].body_lines;
            while (!blines.empty() && trim_sv(blines.back()).empty()) {
                blines.pop_back();
            }
            stream.clear();
            stream.reserve(blines.size() * 48u + 32u);
            if (blines.empty()) {
                detail::push_call_header(stream, 0x6Au, 0u,
                                         eobjparse::program::CallLibrary::kPendingText,
                                         1u, {}, {}, charset);
                stream.push_back(0x36u);
                stream.push_back(0x01u);
            } else {
                for (std::string_view ln : blines) {
                    if (trim_sv(ln).empty()) {
                        detail::push_call_header(stream, 0x6Au, 0u,
                                                 eobjparse::program::CallLibrary::kPendingText,
                                                 1u, {}, {}, charset);
                    } else {
                        detail::push_call_header(stream, 0x6Au, 0u,
                                                 eobjparse::program::CallLibrary::kPendingText,
                                                 0x40u, ln, {}, charset);
                    }
                    stream.push_back(0x36u);
                    stream.push_back(0x01u);
                }
            }
            next_codes[k].statements.assign(stream.data(), stream.size());
            if (!eobjparse::program::ReindexHandlerBlocks(next_codes[k])) {
                return false;
            }
        }

        for (size_t k = 0; k < asm_handlers.size(); ++k) {
            auto& h = *asm_handlers[k];
            h.code = std::move(next_codes[k]);
            detail::sync_handler_tables(h, charset);
        }
        if (a.members.empty() && !asm_handlers.empty()) {
            a.members.reserve(asm_handlers.size());
            for (const auto* hp : asm_handlers) a.members.push_back(hp->id);
        }
        a.variableCount = static_cast<uint32_t>(a.variableList.size());
        a.variablesRaw = eobjparse::sections::EncodeVariables(a.variableList, charset, false);
        return true;
    };

    clear_deferred_ez_project(manifest_utf8);
    clear_mobile_preambles(manifest_utf8);
    const bool is_mobile_native = eobjparse::sections::IsMobileNativeTarget(proj.systemInfo.target);
    const StatementPolicy asm_stmt_policy =
        is_mobile_native ? StatementPolicy::PreservePending : effective_stmt_policy;
    bool compiled_first_user_asm = false;
    for (size_t i = 0; i < proj.program.assemblies.size(); ++i) {
        const auto sit = asm_sources_by_id.find(proj.program.assemblies[i].id);
        if (sit == asm_sources_by_id.end() || sit->second.empty()) continue;
        if (is_mobile_native) {
            std::string pre = extract_mobile_preamble(sit->second);
            if (!pre.empty()) {
                store_mobile_preamble(manifest_utf8, proj.program.assemblies[i].id, std::move(pre));
            }
        }
        if (asm_stmt_policy == StatementPolicy::PreservePending && compiled_first_user_asm) {
            if (stage_deferred_assembly_source(i, sit->second)) {
                register_deferred_ez_assembly(manifest_utf8, proj.program.assemblies[i].id);
                continue;
            }
        }
        CodeCommitResult ares;
        if (!commit_assembly_source(
                proj, i, ensure_version_header(sit->second), sdk, ares, asm_stmt_policy)) {
            std::string rel_label = proj.program.assemblies[i].name;
            if (auto it = loaded.assembly_rel_paths.find(proj.program.assemblies[i].id);
                it != loaded.assembly_rel_paths.end() && !it->second.empty()) {
                rel_label = it->second;
            }
            out_err = "编译 " + rel_label + " 失败: " + format_commit_diag_err(ares);
            return false;
        }
        compiled_first_user_asm = true;
    }

    // Ensure form rawUnitTable & rawPayload remain byte-valid after sync_universal_form.
    if (proj.resource.present && !proj.resource.forms.empty() && resynced_universal_form) {
        for (auto& f : proj.resource.forms) {
            for (auto& u : f.units) {
                if (u.cursorData.empty()) u.cursorData.resize(4u);
            }
            if (f.itemOrder.empty()) {
                for (size_t u_idx = 0; u_idx < f.units.size(); ++u_idx) {
                    f.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
                }
                for (size_t m_idx = 0; m_idx < f.menus.size(); ++m_idx) {
                    f.itemOrder.push_back(eobjparse::sections::FormItemRef{true, m_idx});
                }
            }
        }
        eobjparse::sections::WriteResourceOptions ropt;
        ropt.rebuildConstantValues = false;
        const auto res_bytes = eobjparse::sections::WriteProgramResource(
            proj.resource, eobjparse::text::Charset::Utf8, ropt);
        if (auto reparsed = eobjparse::sections::ReadProgramResource(
                res_bytes, eobjparse::text::Charset::Utf8)) {
            proj.resource = std::move(*reparsed);
        }
    }

    // Re-bind mainMethod entry point in case commit_assembly_source rebuilt handler records.
    auto find_handler_by_name = [&](std::string_view name) -> uint32_t {
        if (name.empty()) return 0u;
        for (const auto& h : proj.program.handlers) {
            if (h.name == name) {
                const auto* owner_asm = proj.program.FindAssembly(h.assembly);
                if (is_imported_module_handler(proj, h, owner_asm)) continue;
                if (!owner_asm || !owner_asm->IsClass()) return h.id;
            }
        }
        return 0u;
    };
    proj.program.mainMethod = find_handler_by_name(loaded.manifest.entry.subprogram);
    if (proj.program.mainMethod == 0u) {
        proj.program.mainMethod = find_handler_by_name("_启动子程序");
    }

    out_doc = IdeProjectDoc{};
    out_doc.raw = std::move(proj);
    out_doc.project_format = ProjectFormat::EzDir;
    out_doc.path_utf8 = manifest_utf8;
    out_doc.file_sha256 = ec::platform::sha256_file_hex(out_doc.path_utf8);
    out_doc.source_charset = eobjparse::text::Charset::Utf8;
    out_doc.loaded = true;
    out_doc.dirty = false;

    // 移动原生工程：自动扫描 <sourceDir>/*.ui.ez 载入各页面声明，并补齐配对 Form 记录供手机可视化设计器直接打开
    if (eobjparse::sections::IsMobileNativeTarget(out_doc.raw.systemInfo.target)) {
        const fs::path src_dir = loaded.root_dir /
            utf8_to_fs_path(loaded.manifest.effective_source_dir());
        std::vector<std::pair<std::string, std::string>> discovered_pages;
        std::error_code sec;
        if (fs::is_directory(src_dir, sec)) {
            for (const auto& entry : fs::directory_iterator(src_dir, sec)) {
                if (!entry.is_regular_file(sec)) continue;
                const std::string fname = fs_path_to_utf8(entry.path().filename());
                const std::string fname_low = to_lower_ascii(fname);
                constexpr std::string_view kUiExt = ".ui.ez";
                if (fname_low.size() <= kUiExt.size() || !fname_low.ends_with(kUiExt)) continue;
                const std::string stem = fname.substr(0, fname.size() - kUiExt.size());
                std::string ui_text;
                if (read_text_file_utf8_ez(entry.path(), ui_text)) {
                    discovered_pages.emplace_back(stem, std::move(ui_text));
                }
            }
        }
        std::sort(discovered_pages.begin(), discovered_pages.end(),
                  [](const auto& a, const auto& b) {
                      if (a.first == "主页面" && b.first != "主页面") return true;
                      if (b.first == "主页面" && a.first != "主页面") return false;
                      return a.first < b.first;
                  });
        uint32_t next_fid = 0x52010001u;
        uint32_t next_unit_id = 0x16010001u;
        for (const auto& f : out_doc.raw.resource.forms) {
            if (edk::ids::AllType(f.id) == edk::ids::kKindForm && f.id >= next_fid) {
                next_fid = f.id + 1u;
            }
            for (const auto& u : f.units) {
                if (edk::ids::AllType(u.id) == edk::ids::kKindFormUnit && u.id >= next_unit_id) {
                    next_unit_id = u.id + 1u;
                }
            }
        }
        for (auto& [stem, ui_text] : discovered_pages) {
            out_doc.mobile_page_uis[stem] = ui_text;
            bool exists = false;
            for (const auto& f : out_doc.raw.resource.forms) {
                if (f.name == stem) { exists = true; break; }
            }
            if (!exists) {
                eobjparse::sections::Form form;
                form.id = next_fid++;
                form.name = stem;
                form.remark = "移动原生页面（@后端: mobile）";
                for (auto& a : out_doc.raw.program.assemblies) {
                    if (a.name == stem || a.name == ("窗口程序集_" + stem)) {
                        form.record.assemblyId = a.id;
                        a.owner = form.id;
                        break;
                    }
                }
                eobjparse::sections::FormUnit root;
                root.id = next_unit_id++;
                root.dataType = eobjparse::universal::kMobilePageDataType;
                root.name = stem;
                root.width = 390;
                root.height = 844;
                root.flags = 1u;
                root.tabIndex = -1;
                root.complete = true;
                const uint32_t allocated_floor =
                    std::max(edk::ids::Low24(form.id), edk::ids::Low24(root.id));
                if (allocated_floor >= edk::ids::Low24(out_doc.raw.program.allocatedId)) {
                    out_doc.raw.program.allocatedId = allocated_floor + 1u;
                }
                form.units.push_back(std::move(root));
                out_doc.raw.resource.forms.push_back(std::move(form));
            }
        }
    }
    return true;
}

namespace {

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

namespace {

std::string escape_dsl_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\r') out += "\\r";
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string json_scalar_to_fne_str(yyjson_val* v) {
    if (!v) return {};
    if (yyjson_is_str(v)) return yyjson_get_str(v);
    if (yyjson_is_bool(v)) return yyjson_get_bool(v) ? "真" : "假";
    if (yyjson_is_sint(v)) return std::to_string(yyjson_get_sint(v));
    if (yyjson_is_uint(v)) return std::to_string(yyjson_get_uint(v));
    if (yyjson_is_real(v)) {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "%.12g", yyjson_get_real(v));
        return buf;
    }
    return {};
}

void collect_fne_props_from_json(yyjson_val* obj, Win32UnitPropList& out) {
    if (!yyjson_is_obj(obj)) return;
    size_t idx = 0, max = 0;
    yyjson_val *k = nullptr, *v = nullptr;
    yyjson_obj_foreach(obj, idx, max, k, v) {
        if (!yyjson_is_str(k) || !v) continue;
        const std::string_view key = yyjson_get_str(k);
        if (key == "type" || key == "name" || key == "rect" ||
            key == "left" || key == "top" || key == "width" || key == "height" ||
            key == "children" || key == "dataType" || key == "legacyBlob" ||
            key == "opaqueBlob" || key == "tabIndex" || key == "tabPage" ||
            key == "remark" || key == "tabStop" || key == "locked" || key == "cursor") {
            continue;
        }
        if (key == "properties" && yyjson_is_obj(v)) {
            size_t pi = 0, pm = 0;
            yyjson_val *pk = nullptr, *pv = nullptr;
            yyjson_obj_foreach(v, pi, pm, pk, pv) {
                if (!yyjson_is_str(pk) || !pv || yyjson_is_obj(pv) || yyjson_is_arr(pv)) continue;
                out.emplace_back(yyjson_get_str(pk), json_scalar_to_fne_str(pv));
            }
            continue;
        }
        if (yyjson_is_obj(v) || yyjson_is_arr(v) || yyjson_is_null(v)) continue;
        std::string fne_key(key);
        if (key == "title") fne_key = "标题";
        else if (key == "text") fne_key = "内容";
        else if (key == "tag") fne_key = "标记";
        else if (key == "visible") fne_key = "可视";
        else if (key == "disabled") fne_key = "禁止";
        else if (key == "checked") fne_key = "选中";
        out.emplace_back(std::move(fne_key), json_scalar_to_fne_str(v));
    }
}

} // namespace

bool format_win32_form_to_ui_dsl(
    const eobjparse::sections::Form& form,
    const SdkMetadataIndex& sdk,
    std::string& out_dsl,
    std::string& out_err,
    const std::vector<Win32UnitPropList>* live_fne_props) {
    out_dsl.clear();
    out_err.clear();

    std::unordered_map<uint32_t, std::vector<size_t>> children_by_parent;
    std::unordered_map<uint32_t, int32_t> child_tab_page;
    if (!form.units.empty()) {
        const uint32_t root_id = form.units.front().id;
        std::unordered_map<uint32_t, size_t> id_to_idx;
        id_to_idx.reserve(form.units.size());
        for (size_t ui = 0; ui < form.units.size(); ++ui) {
            id_to_idx[form.units[ui].id] = ui;
        }
        std::vector<bool> attached(form.units.size(), false);
        attached[0] = true;
        for (size_t ui = 0; ui < form.units.size(); ++ui) {
            const auto& u = form.units[ui];
            if (u.childIds.empty()) continue;
            const bool has_tab_seps =
                std::find(u.childIds.begin(), u.childIds.end(), 0u) != u.childIds.end();
            int32_t tab_page = 0;
            for (uint32_t cid : u.childIds) {
                if (cid == 0u) {
                    ++tab_page;
                    continue;
                }
                auto it = id_to_idx.find(cid);
                if (it == id_to_idx.end() || it->second == 0 || it->second == ui || attached[it->second]) {
                    continue;
                }
                attached[it->second] = true;
                children_by_parent[u.id].push_back(it->second);
                if (has_tab_seps) {
                    child_tab_page[cid] = tab_page;
                }
            }
        }
        for (size_t ui = 1; ui < form.units.size(); ++ui) {
            if (attached[ui]) continue;
            uint32_t pid = form.units[ui].parent;
            if (pid == 0u || !id_to_idx.count(pid)) pid = root_id;
            attached[ui] = true;
            children_by_parent[pid].push_back(ui);
        }
    }

    auto indent_str = [](int depth) {
        return std::string(static_cast<size_t>(depth) * 4u, ' ');
    };

    std::vector<std::string> used_ext_libs;
    std::string body_dsl;
    if (form.units.empty()) {
        out_dsl = "@后端: win32\n\n窗口 " + (form.name.empty() ? std::string("_启动窗口") : form.name) + " {\n}\n";
        return true;
    }

    auto emit_unit = [&](auto&& self, size_t ui, int depth, bool is_root) -> void {
        const auto& u = form.units[ui];
        const std::string ind = indent_str(depth);
        const std::string body_ind = indent_str(depth + 1);
        if (is_root) {
            body_dsl += ind + "窗口 " + (form.name.empty() ? u.name : form.name) + " {\n";
        } else {
            const std::string tname = resolve_win32_unit_dsl_type_name(sdk, u.dataType, &used_ext_libs);
            body_dsl += ind + tname + (u.name.empty() ? std::string{} : (" " + u.name)) + " {\n";
        }

        // 与属性面板/支持库一致的属性名：左边 / 顶边 / 宽度 / 高度
        body_dsl += body_ind + "左边: " + std::to_string(u.left) +
                    ", 顶边: " + std::to_string(u.top) +
                    ", 宽度: " + std::to_string(u.width) +
                    ", 高度: " + std::to_string(u.height) + "\n";

        if (live_fne_props && ui < live_fne_props->size()) {
            for (const auto& [pk, pv] : (*live_fne_props)[ui]) {
                if (pk.empty()) continue;
                if (pv == "真" || pv == "假") {
                    body_dsl += body_ind + pk + ": " + pv + "\n";
                } else {
                    body_dsl += body_ind + pk + ": " + escape_dsl_str(pv) + "\n";
                }
            }
        }

        const bool visible  = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible);
        const bool disabled = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled);
        if (!visible) body_dsl += body_ind + "可视: 假\n";
        if (disabled) body_dsl += body_ind + "禁止: 真\n";
        if (!u.tag.empty()) body_dsl += body_ind + "标记: " + escape_dsl_str(u.tag) + "\n";
        if (!is_root) {
            if (auto tpit = child_tab_page.find(u.id); tpit != child_tab_page.end()) {
                body_dsl += body_ind + "子夹: " + std::to_string(tpit->second) + "\n";
            }
        }
        if (!is_root && u.tabIndex >= 0) body_dsl += body_ind + "停留顺序: " + std::to_string(u.tabIndex) + "\n";
        const std::string& rmk = is_root ? (form.remark.empty() ? u.remark : form.remark) : u.remark;
        if (!rmk.empty()) body_dsl += body_ind + "备注: " + escape_dsl_str(rmk) + "\n";

        if (auto it = children_by_parent.find(u.id); it != children_by_parent.end() && !it->second.empty()) {
            body_dsl += "\n";
            for (size_t ci : it->second) {
                self(self, ci, depth + 1, false);
            }
        }
        body_dsl += ind + "}\n";
    };

    emit_unit(emit_unit, 0, 0, true);
    out_dsl = "@后端: win32\n";
    if (!used_ext_libs.empty()) {
        out_dsl += "@使用 ";
        for (size_t i = 0; i < used_ext_libs.size(); ++i) {
            if (i > 0) out_dsl += ", ";
            out_dsl += used_ext_libs[i];
        }
        out_dsl += "\n";
    }
    out_dsl += "\n" + body_dsl;
    return true;
}

bool apply_win32_form_ui_dsl(
    IdeProjectDoc& doc,
    size_t form_index,
    std::string_view dsl_utf8,
    const SdkMetadataIndex& sdk,
    std::string& out_err,
    std::vector<std::pair<std::string, Win32UnitPropList>>* out_fne_props) {
    out_err.clear();
    if (out_fne_props) out_fne_props->clear();
    if (!doc.loaded || form_index >= doc.raw.resource.forms.size()) {
        out_err = "当前没有可编辑的 Win32 窗口";
        return false;
    }

    easy_lang::UiConvertOptions uopts;
    uopts.default_backend = "win32";
    const auto conv = easy_lang::eui_to_json(dsl_utf8, uopts);
    if (!conv.ok) {
        out_err = (conv.error_line > 0 ? ("第 " + std::to_string(conv.error_line) + " 行: ") : std::string{}) + conv.error;
        return false;
    }

    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> jdoc(
        yyjson_read(conv.output.data(), conv.output.size(), kJsoncFlags), yyjson_doc_free);
    if (!jdoc) {
        out_err = "界面 DSL 转换后的 JSON 无法解析";
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(jdoc.get());
    yyjson_val* win_obj = yyjson_obj_get(root, "window");
    if (!yyjson_is_obj(win_obj)) {
        out_err = "界面 DSL 缺少 窗口 节点";
        return false;
    }

    auto& form = doc.raw.resource.forms[form_index];
    if (form.units.empty()) {
        out_err = "当前窗体没有根窗口单元";
        return false;
    }

    // 记录旧控件，按名称匹配以无损保留原来的 Win32 属性二进制块（字体/标题/颜色等）及选择夹分页结构
    std::unordered_map<std::string, eobjparse::sections::FormUnit> old_by_name;
    std::unordered_map<uint32_t, std::unordered_map<uint32_t, int32_t>> old_tab_pages_by_parent;
    std::unordered_map<uint32_t, int32_t> old_tab_page_count;
    uint32_t max_uid = 0x16010001u;
    for (size_t i = 0; i < form.units.size(); ++i) {
        max_uid = std::max(max_uid, form.units[i].id);
        if (i > 0 && !form.units[i].name.empty()) {
            old_by_name[form.units[i].name] = form.units[i];
        }
        const auto& cids = form.units[i].childIds;
        if (std::find(cids.begin(), cids.end(), 0u) != cids.end()) {
            int32_t page = 0;
            auto& pmap = old_tab_pages_by_parent[form.units[i].id];
            for (uint32_t cid : cids) {
                if (cid == 0u) {
                    ++page;
                } else {
                    pmap[cid] = page;
                }
            }
            old_tab_page_count[form.units[i].id] = page + 1;
        }
    }

    auto apply_common = [](eobjparse::sections::FormUnit& u, yyjson_val* obj) {
        if (yyjson_val* r = yyjson_obj_get(obj, "rect"); yyjson_is_arr(r) && yyjson_arr_size(r) >= 4) {
            u.left   = static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 0)));
            u.top    = static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 1)));
            u.width  = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 2))));
            u.height = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 3))));
        }
        if (yyjson_val* v = yyjson_obj_get(obj, "left"); yyjson_is_int(v)) u.left = static_cast<int32_t>(yyjson_get_sint(v));
        if (yyjson_val* v = yyjson_obj_get(obj, "top"); yyjson_is_int(v)) u.top = static_cast<int32_t>(yyjson_get_sint(v));
        if (yyjson_val* v = yyjson_obj_get(obj, "width"); yyjson_is_int(v)) u.width = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(v)));
        if (yyjson_val* v = yyjson_obj_get(obj, "height"); yyjson_is_int(v)) u.height = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(v)));
        if (yyjson_val* v = yyjson_obj_get(obj, "tag"); yyjson_is_str(v)) u.tag = yyjson_get_str(v);
        if (yyjson_val* v = yyjson_obj_get(obj, "remark"); yyjson_is_str(v)) u.remark = yyjson_get_str(v);
        if (yyjson_val* v = yyjson_obj_get(obj, "tabIndex"); yyjson_is_int(v)) {
            u.tabIndex = static_cast<int32_t>(yyjson_get_sint(v));
        }
        auto set_flag = [&](edk::form::UnitFlag f, bool on) {
            const uint32_t bit = static_cast<uint32_t>(f);
            if (on) u.flags |= bit;
            else u.flags &= ~bit;
        };
        const bool vis = yyjson_obj_get(obj, "visible") ? yyjson_get_bool(yyjson_obj_get(obj, "visible")) : true;
        const bool dis = yyjson_obj_get(obj, "disabled") ? yyjson_get_bool(yyjson_obj_get(obj, "disabled")) : false;
        const bool tab = yyjson_obj_get(obj, "tabStop") ? yyjson_get_bool(yyjson_obj_get(obj, "tabStop")) : false;
        set_flag(edk::form::UnitFlag::Visible, vis);
        set_flag(edk::form::UnitFlag::Disabled, dis);
        set_flag(edk::form::UnitFlag::TabStop, tab);
    };

    std::vector<eobjparse::sections::FormUnit> new_units;
    eobjparse::sections::FormUnit root_u = form.units.front();
    if (const uint32_t live_root_dt = window_root_type(doc.raw); live_root_dt != 0u) {
        root_u.dataType = live_root_dt;
    }
    apply_common(root_u, win_obj);
    root_u.width  = std::max<int32_t>(120, root_u.width);
    root_u.height = std::max<int32_t>(80, root_u.height);
    if (yyjson_val* nm = yyjson_obj_get(root, "name"); yyjson_is_str(nm)) {
        const std::string new_name = yyjson_get_str(nm);
        if (!new_name.empty()) {
            form.name = new_name;
            root_u.name = new_name;
        }
    }
    if (out_fne_props) {
        Win32UnitPropList rp;
        collect_fne_props_from_json(win_obj, rp);
        if (!rp.empty()) out_fne_props->emplace_back(root_u.name, std::move(rp));
    }
    const uint32_t root_id = root_u.id;
    new_units.push_back(std::move(root_u));

    std::unordered_set<std::string> used_names;
    std::unordered_map<uint32_t, int32_t> explicit_tab_page;
    auto walk_children = [&](auto&& self, yyjson_val* arr, uint32_t parent_id) -> bool {
        if (!yyjson_is_arr(arr)) return true;
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(arr, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            const char* nm_c = yyjson_is_str(yyjson_obj_get(item, "name")) ? yyjson_get_str(yyjson_obj_get(item, "name")) : "";
            const char* ty_c = yyjson_is_str(yyjson_obj_get(item, "type")) ? yyjson_get_str(yyjson_obj_get(item, "type")) : "";
            const std::string uname = nm_c ? nm_c : "";
            const std::string utype = ty_c ? ty_c : "";
            if (uname.empty()) {
                out_err = "存在没有名称的组件节点";
                return false;
            }
            if (!used_names.insert(uname).second) {
                out_err = "组件名称重复：" + uname;
                return false;
            }

            eobjparse::sections::FormUnit u{};
            const bool is_placeholder_type = utype.empty() || utype.starts_with("组件_");
            if (auto it = old_by_name.find(uname); it != old_by_name.end()) {
                u = it->second;
                if (!is_placeholder_type) {
                    const uint32_t resolved_dt = resolve_dsl_type_for_project(doc.raw, sdk, utype);
                    if (resolved_dt == 0u) {
                        out_err = "找不到组件类型「" + utype + "」（组件 " + uname + "），请确认工程已引用对应支持库";
                        return false;
                    }
                    u.dataType = resolved_dt;
                }
            } else {
                uint32_t dt = 0u;
                if (!is_placeholder_type) {
                    dt = resolve_dsl_type_for_project(doc.raw, sdk, utype);
                }
                if (dt == 0u && is_placeholder_type) {
                    if (yyjson_val* dtv = yyjson_obj_get(item, "dataType"); yyjson_is_uint(dtv)) {
                        const uint32_t cand = static_cast<uint32_t>(yyjson_get_uint(dtv));
                        const uint32_t slot_1b = cand >> 16u;
                        if (slot_1b >= 1u && static_cast<size_t>(slot_1b) <= doc.raw.program.libraries.size()) {
                            dt = cand;
                        }
                    }
                }
                if (dt == 0u) {
                    out_err = "找不到组件类型「" + utype + "」（组件 " + uname + "），请确认工程已引用对应支持库";
                    return false;
                }
                u.id = ++max_uid;
                u.name = uname;
                u.dataType = dt;
                u.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
                u.cursorData.resize(4u);
            }
            u.parent = parent_id;
            u.childIds.clear();
            apply_common(u, item);
            if (yyjson_val* tpv = yyjson_obj_get(item, "tabPage"); tpv && yyjson_is_num(tpv)) {
                explicit_tab_page[u.id] = std::max<int32_t>(0, static_cast<int32_t>(yyjson_get_num(tpv)));
            }
            if (out_fne_props) {
                Win32UnitPropList up;
                collect_fne_props_from_json(item, up);
                if (!up.empty()) out_fne_props->emplace_back(u.name, std::move(up));
            }
            const uint32_t my_id = u.id;
            new_units.push_back(std::move(u));

            if (yyjson_val* ch = yyjson_obj_get(item, "children"); yyjson_is_arr(ch)) {
                if (!self(self, ch, my_id)) return false;
            }
        }
        return true;
    };

    if (!walk_children(walk_children, yyjson_obj_get(win_obj, "children"), root_id)) {
        return false;
    }

    // 重建每个父节点的 childIds 列表（保留/重建选择夹 0 分页分隔符）
    std::unordered_map<uint32_t, size_t> idx_by_id;
    std::vector<std::vector<uint32_t>> flat_kids(new_units.size());
    for (size_t i = 0; i < new_units.size(); ++i) {
        new_units[i].childIds.clear();
        idx_by_id[new_units[i].id] = i;
    }
    for (size_t i = 1; i < new_units.size(); ++i) {
        auto pit = idx_by_id.find(new_units[i].parent);
        if (pit != idx_by_id.end()) {
            flat_kids[pit->second].push_back(new_units[i].id);
        }
    }
    for (size_t i = 0; i < new_units.size(); ++i) {
        const uint32_t pid = new_units[i].id;
        const auto& kids = flat_kids[i];
        bool has_explicit = false;
        for (uint32_t cid : kids) {
            if (explicit_tab_page.count(cid) > 0) {
                has_explicit = true;
                break;
            }
        }
        int32_t old_pages = 0;
        if (auto oit = old_tab_page_count.find(pid); oit != old_tab_page_count.end()) {
            old_pages = oit->second;
        }
        if (has_explicit || old_pages >= 2) {
            const auto* old_map = old_tab_pages_by_parent.count(pid) ? &old_tab_pages_by_parent[pid] : nullptr;
            std::vector<std::pair<uint32_t, int32_t>> paged;
            paged.reserve(kids.size());
            int32_t total_pages = std::max<int32_t>(1, old_pages);
            for (uint32_t cid : kids) {
                int32_t p = 0;
                if (auto eit = explicit_tab_page.find(cid); eit != explicit_tab_page.end()) {
                    p = eit->second;
                } else if (old_map) {
                    if (auto mit = old_map->find(cid); mit != old_map->end()) p = mit->second;
                }
                if (p + 1 > total_pages) total_pages = p + 1;
                paged.emplace_back(cid, p);
            }
            for (int32_t p = 0; p < total_pages; ++p) {
                if (p > 0) new_units[i].childIds.push_back(0u);
                for (const auto& [cid, cp] : paged) {
                    if (cp == p) new_units[i].childIds.push_back(cid);
                }
            }
        } else {
            for (uint32_t cid : kids) {
                new_units[i].childIds.push_back(cid);
            }
        }
    }

    form.units = std::move(new_units);
    form.itemOrder.clear();
    for (size_t i = 0; i < form.units.size(); ++i) {
        form.itemOrder.push_back(eobjparse::sections::FormItemRef{false, i});
    }
    for (size_t i = 0; i < form.menus.size(); ++i) {
        form.itemOrder.push_back(eobjparse::sections::FormItemRef{true, i});
    }
    doc.dirty = true;
    return true;
}

} // namespace easycore_ide::core
