#include "easy_lang/ez_compiler.hpp"
#include "ez_compiler_internal.hpp"

#include "edk/abi.hpp"
#include "eobjparse/library_identity.hpp"

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace easy_lang {

namespace ez_detail {

// ----------------------------------------------------------------------------
// Shared String, File, Library & JSON Utilities
// ----------------------------------------------------------------------------

std::string_view strip_bom(std::string_view s) noexcept {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        return s.substr(3);
    }
    return s;
}

std::string to_lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool is_valid_utf8_text(std::string_view s) noexcept {
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) { ++i; continue; }
        size_t need = 0;
        uint32_t cp = 0;
        if ((c & 0xE0u) == 0xC0u) { need = 1; cp = c & 0x1Fu; }
        else if ((c & 0xF0u) == 0xE0u) { need = 2; cp = c & 0x0Fu; }
        else if ((c & 0xF8u) == 0xF0u) { need = 3; cp = c & 0x07u; }
        else return false;
        if (i + need >= n) return false;
        for (size_t k = 1; k <= need; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0u) != 0x80u) return false;
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if ((need == 1 && cp < 0x80u) || (need == 2 && cp < 0x800u) ||
            (need == 3 && cp < 0x10000u) || cp > 0x10FFFFu ||
            (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
        i += need + 1;
    }
    return true;
}

std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty()) {
        if (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n') {
            s.remove_prefix(1);
        } else if (s.starts_with("\xE3\x80\x80")) { // full-width space U+3000
            s.remove_prefix(3);
        } else {
            break;
        }
    }
    while (!s.empty()) {
        if (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n') {
            s.remove_suffix(1);
        } else if (s.size() >= 3 && s.ends_with("\xE3\x80\x80")) {
            s.remove_suffix(3);
        } else {
            break;
        }
    }
    return s;
}

std::string trim_str(std::string_view s) {
    return std::string(trim_sv(s));
}

std::string_view strip_embedded_nul_prefix(std::string_view s) noexcept {
    const size_t nul = s.find('\0');
    return (nul == std::string_view::npos) ? s : s.substr(0, nul);
}

std::string strip_all_nuls(std::string_view s) {
    if (s.find('\0') == std::string_view::npos) return std::string(s);
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch != '\0') out.push_back(ch);
    }
    return out;
}

bool read_text_file(const std::filesystem::path& path, std::string& out, std::string* error) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (error) *error = "无法读取文件: " + fs_path_to_utf8(path);
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (!ifs.good() && !ifs.eof()) {
        if (error) *error = "读取文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    out = strip_all_nuls(oss.str());
    return true;
}

bool read_binary_file(const std::filesystem::path& path, eobjparse::bytes& out, std::string* error) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        if (error) *error = "无法读取二进制文件: " + fs_path_to_utf8(path);
        return false;
    }
    const auto sz = ifs.tellg();
    if (sz < 0) {
        if (error) *error = "获取文件大小失败: " + fs_path_to_utf8(path);
        return false;
    }
    ifs.seekg(0);
    out.resize(static_cast<size_t>(sz));
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(out.mutable_data()), sz)) {
        if (error) *error = "读取二进制文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    return true;
}

bool write_bytes_file(const std::filesystem::path& path,
                      const void* data,
                      size_t size,
                      std::string* error) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            if (error) *error = "无法创建目录: " + fs_path_to_utf8(path.parent_path());
            return false;
        }
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        if (error) *error = "无法写入文件: " + fs_path_to_utf8(path);
        return false;
    }
    if (size > 0) {
        ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    if (!ofs.good()) {
        if (error) *error = "写入文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    return true;
}

bool write_text_file(const std::filesystem::path& path, std::string_view content, std::string* error) {
    if (content.find('\0') == std::string_view::npos) {
        return write_bytes_file(path, content.data(), content.size(), error);
    }
    const std::string cleaned = strip_all_nuls(content);
    return write_bytes_file(path, cleaned.data(), cleaned.size(), error);
}

std::string sanitize_filename_component(std::string_view raw, std::string_view fallback) {
    raw = strip_embedded_nul_prefix(raw);
    std::string out;
    out.reserve(raw.size());
    for (const char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20u || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
        } else {
            out.push_back(ch);
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    if (out.empty()) out = std::string(fallback);
    return out;
}

std::string strip_window_assembly_prefix(std::string_view asm_name) {
    static constexpr std::string_view kPrefix = "窗口程序集_";
    if (asm_name.starts_with(kPrefix) && asm_name.size() > kPrefix.size()) {
        return std::string(asm_name.substr(kPrefix.size()));
    }
    return std::string(asm_name);
}

bool parse_version_string(std::string_view s, EzVersion& out) noexcept {
    EzVersion v{0, 0, 0, 0};
    uint32_t* parts[4] = {&v.major, &v.minor, &v.build, &v.revision};
    size_t idx = 0;
    size_t pos = 0;
    while (pos < s.size() && idx < 4) {
        size_t dot = s.find('.', pos);
        if (dot == std::string_view::npos) dot = s.size();
        const std::string_view seg = s.substr(pos, dot - pos);
        if (seg.empty()) return false;
        uint32_t num = 0;
        const auto res = std::from_chars(seg.data(), seg.data() + seg.size(), num, 10);
        if (res.ec != std::errc{} || res.ptr != seg.data() + seg.size()) return false;
        *parts[idx++] = num;
        pos = (dot < s.size()) ? (dot + 1) : s.size();
    }
    if (idx == 0) return false;
    out = v;
    return true;
}

std::string strip_lib_stem(std::string_view raw) {
    raw = trim_sv(raw);
    const size_t slash = raw.find_last_of("/\\");
    if (slash != std::string_view::npos) raw = raw.substr(slash + 1);
    const std::string low = to_lower_ascii(raw);
    for (std::string_view ext : {".meta.json", ".fne", ".fnr", ".npk", ".opk", ".so", ".dll", ".dylib"}) {
        if (low.size() > ext.size() && low.ends_with(ext)) {
            raw.remove_suffix(ext.size());
            break;
        }
    }
    return std::string(raw);
}

bool same_guid(std::string_view a, std::string_view b) noexcept {
    auto next_hex = [](std::string_view s, size_t& idx) -> char {
        while (idx < s.size()) {
            char ch = s[idx++];
            if (ch == '{' || ch == '}' || ch == '-' || ch == ' ' || ch == '\t') continue;
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            return ch;
        }
        return '\0';
    };
    size_t ia = 0;
    size_t ib = 0;
    bool any = false;
    for (;;) {
        const char ca = next_hex(a, ia);
        const char cb = next_hex(b, ib);
        if (ca != cb) return false;
        if (ca == '\0') return any;
        any = true;
    }
}

bool is_core_library_ref(const eobjparse::sections::LibraryDescriptor& lib) noexcept {
    const std::string stem = to_lower_ascii(eobjparse::library_identity::stem(lib.file));
    return stem == "ert" || stem == "krnln" || stem == "krnl" ||
           eobjparse::library_identity::matches(lib.guid, edk::abi::kErtLibraryGuid) ||
           eobjparse::library_identity::matches(lib.guid, edk::abi::kCoreLibraryGuid);
}

std::string serialize_mut_doc(yyjson_mut_doc* doc, bool pretty) {
    const yyjson_write_flag flags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    size_t len = 0;
    char* raw = yyjson_mut_write(doc, flags, &len);
    std::string out;
    if (raw) {
        out.assign(raw, len);
        std::free(raw);
    }
    if (pretty && !out.empty() && out.back() != '\n') out.push_back('\n');
    return out;
}

std::string get_json_str(yyjson_val* obj, const char* key, std::string_view def) {
    if (!obj || !yyjson_is_obj(obj)) return std::string(def);
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_str(v)) return std::string(def);
    const char* s = yyjson_get_str(v);
    return s ? std::string(s, yyjson_get_len(v)) : std::string(def);
}

int32_t get_json_i32(yyjson_val* obj, const char* key, int32_t def) noexcept {
    if (!obj || !yyjson_is_obj(obj)) return def;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_sint(v)) return static_cast<int32_t>(yyjson_get_sint(v));
    if (yyjson_is_uint(v)) return static_cast<int32_t>(yyjson_get_uint(v));
    if (yyjson_is_real(v)) return static_cast<int32_t>(yyjson_get_real(v));
    return def;
}

bool get_json_bool(yyjson_val* obj, const char* key, bool def) noexcept {
    if (!obj || !yyjson_is_obj(obj)) return def;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_bool(v)) return def;
    return yyjson_get_bool(v);
}

void add_str_field(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

} // namespace ez_detail

// ----------------------------------------------------------------------------
// 1. Public Entry Point: `export_project_to_ez_dir`
// ----------------------------------------------------------------------------

bool export_project_to_ez_dir(const eobjparse::Project& proj,
                              const std::filesystem::path& out_dir,
                              const ExportEzOptions& opts,
                              std::string* err,
                              ExportEzResult* out_result) {
    return ez_detail::export_project_to_ez_dir_impl(proj, out_dir, opts, err, out_result);
}

// ----------------------------------------------------------------------------
// 2. Public Entry Point: `load_ez_project_for_compile`
// ----------------------------------------------------------------------------

bool load_ez_project_for_compile(const std::filesystem::path& dir_or_manifest,
                                 EzCompileLoadResult& out,
                                 const EzCompileLoadOptions& opts) {
    using namespace ez_detail;

    out = EzCompileLoadResult{};
    std::error_code ec;
    const bool is_reg = std::filesystem::is_regular_file(dir_or_manifest, ec) && !ec;
    ec.clear();
    const bool is_dir = !is_reg && std::filesystem::is_directory(dir_or_manifest, ec) && !ec;
    if (!is_reg && !is_dir) {
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(dir_or_manifest), 1, 1},
            "E1001",
            "工程路径不存在: " + fs_path_to_utf8(dir_or_manifest),
            true,
        });
        return false;
    }

    const std::filesystem::path manifest_path = resolve_eproj_manifest(dir_or_manifest);
    std::filesystem::path root_dir;
    if (!manifest_path.empty()) {
        root_dir = manifest_path.parent_path();
        if (root_dir.empty()) root_dir = ".";
    } else if (is_dir) {
        root_dir = dir_or_manifest;
    } else {
        root_dir = dir_or_manifest.parent_path();
        if (root_dir.empty()) root_dir = ".";
    }
    out.root_dir = root_dir;

    ec.clear();
    const bool has_manifest =
        !manifest_path.empty() && std::filesystem::is_regular_file(manifest_path, ec) && !ec;
    if (!has_manifest && opts.require_manifest) {
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(root_dir), 1, 1},
            "E1002",
            "目录中未找到 *.eproj 工程清单: " + fs_path_to_utf8(root_dir),
            true,
        });
        return false;
    }

    std::string io_err;
    if (has_manifest) {
        if (!load_ez_manifest_file(manifest_path, out.manifest, &io_err)) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{fs_path_to_utf8(manifest_path.filename()), 1, 1},
                "E1002",
                io_err,
                true,
            });
            return false;
        }
        out.manifest_path = manifest_path;
    } else {
        out.manifest.standard = std::string(kCanonicalProjectStandard);
        out.manifest.edition = LanguageEdition::Easy26;
        std::filesystem::path name_dir = root_dir;
        if (!name_dir.empty() && name_dir.filename().empty()) {
            name_dir = name_dir.parent_path();
        }
        out.manifest.name = fs_path_to_utf8(name_dir.filename());
        if (out.manifest.name.empty() || out.manifest.name == "." || out.manifest.name == "..") {
            out.manifest.name = "untitled";
        }
    }

    std::string scan_err;
    if (!scan_ez_project_dir(root_dir, out.scan, &scan_err, &out.manifest, manifest_path)) {
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(root_dir), 1, 1}, "E1001", scan_err, true});
        return false;
    }

    EzLoadContext ctx{out, opts, root_dir};

    // Read all source and UI files
    ctx.sources.reserve(out.scan.source_files.size());
    for (const auto& sf : out.scan.source_files) {
        std::string content;
        if (!read_text_file(root_dir / utf8_to_fs_path(sf.rel_path), content, &io_err)) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{sf.rel_path, 1, 1}, "E1003", io_err, true});
            return false;
        }
        ctx.sources.push_back(EzSourceInput{sf.rel_path, sf.kind, std::move(content)});
    }

    ctx.ui_inputs.reserve(out.scan.ui_files.size());
    for (const auto& uf : out.scan.ui_files) {
        std::string content;
        if (!read_text_file(root_dir / utf8_to_fs_path(uf.rel_path), content, &io_err)) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{uf.rel_path, 1, 1}, "E1004", io_err, true});
            return false;
        }
        ctx.ui_inputs.push_back(EzUiInput{uf.rel_path, uf.kind, uf.stem, std::move(content)});
    }

    // Multi-pass project assembly & declaration linking
    init_project_metadata_and_libraries(ctx);
    decode_and_build_ui_forms(ctx);
    sort_and_prepare_sources(ctx);
    run_decl_discovery_pass1(ctx);
    register_ec_module_stubs(ctx);
    run_decl_resolution_pass2(ctx);
    finalize_assembled_project(ctx);

    return out.ok;
}

} // namespace easy_lang
