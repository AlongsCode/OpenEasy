#include "ez_project_internal.hpp"
#include "easy_lang/ui_dsl.hpp"

#include <charconv>
#include <cstdlib>
#include <fstream>

namespace easy_lang {

namespace ez_proj_detail {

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

bool ends_with_ci(std::string_view s, std::string_view suffix) noexcept {
    if (s.size() < suffix.size()) return false;
    const std::string_view tail = s.substr(s.size() - suffix.size());
    for (size_t i = 0; i < suffix.size(); ++i) {
        char a = tail[i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty()) {
        if (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n') {
            s.remove_prefix(1);
        } else if (s.starts_with("　")) {
            s.remove_prefix(3);
        } else {
            break;
        }
    }
    while (!s.empty()) {
        if (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n') {
            s.remove_suffix(1);
        } else if (s.size() >= 3 && s.ends_with("　")) {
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

std::string normalize_rel_dir(std::string_view raw) {
    raw = trim_sv(raw);
    if (raw.empty()) return {};
    const std::string posix = normalize_posix_path(raw);
    std::string out;
    size_t pos = 0;
    while (pos < posix.size()) {
        size_t sep = posix.find('/', pos);
        if (sep == std::string::npos) sep = posix.size();
        const std::string_view seg = std::string_view(posix).substr(pos, sep - pos);
        if (!seg.empty() && seg != ".") {
            if (!out.empty()) out.push_back('/');
            out.append(seg);
        }
        pos = (sep < posix.size()) ? (sep + 1) : posix.size();
    }
    return out;
}

bool is_same_or_subdir(std::string_view child, std::string_view parent) noexcept {
    if (parent.empty() || child.size() < parent.size()) return false;
    if (!child.starts_with(parent)) return false;
    return child.size() == parent.size() || child[parent.size()] == '/';
}

bool path_is_under_dir(std::string_view rel_path, std::string_view dir) noexcept {
    return !dir.empty() && rel_path.size() > dir.size() &&
           rel_path.starts_with(dir) && rel_path[dir.size()] == '/';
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
    out = oss.str();
    return true;
}

bool write_text_file(const std::filesystem::path& path, std::string_view content, std::string* error) {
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
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!ofs.good()) {
        if (error) *error = "写入文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    return true;
}

std::string get_str(yyjson_val* obj, const char* key, std::string_view def) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_str(v)) return std::string(def);
    const char* s = yyjson_get_str(v);
    return s ? std::string(s, yyjson_get_len(v)) : std::string(def);
}

uint32_t get_u32(yyjson_val* obj, const char* key, uint32_t def) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_uint(v)) return static_cast<uint32_t>(yyjson_get_uint(v));
    if (yyjson_is_sint(v)) {
        const int64_t x = yyjson_get_sint(v);
        return x >= 0 ? static_cast<uint32_t>(x) : def;
    }
    return def;
}

int32_t get_i32(yyjson_val* obj, const char* key, int32_t def) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_sint(v)) return static_cast<int32_t>(yyjson_get_sint(v));
    if (yyjson_is_uint(v)) return static_cast<int32_t>(yyjson_get_uint(v));
    return def;
}

bool get_bool(yyjson_val* obj, const char* key, bool def) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_bool(v)) return def;
    return yyjson_get_bool(v);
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

std::string strip_window_assembly_prefix(std::string_view asm_name) {
    static constexpr std::string_view kPrefix = "窗口程序集_";
    if (asm_name.starts_with(kPrefix) && asm_name.size() > kPrefix.size()) {
        return std::string(asm_name.substr(kPrefix.size()));
    }
    return std::string(asm_name);
}

} // namespace ez_proj_detail

namespace {

bool equals_ascii_ci(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

} // namespace

// 0. Language Standard & Edition Helpers

std::optional<std::string_view> normalize_project_standard(std::string_view raw) noexcept {
    const std::string_view trimmed = ez_proj_detail::trim_sv(raw);
    if (equals_ascii_ci(trimmed, "easy") || equals_ascii_ci(trimmed, "e26")) {
        return kCanonicalProjectStandard;
    }
    return std::nullopt;
}

bool is_supported_project_standard(std::string_view raw) noexcept {
    return normalize_project_standard(raw).has_value();
}

std::string_view language_edition_to_string(LanguageEdition edition) noexcept {
    switch (edition) {
        case LanguageEdition::Easy26: return "e26";
        case LanguageEdition::Easy27: return "e27";
    }
    return "e26";
}

std::optional<LanguageEdition> language_edition_from_string(std::string_view raw) noexcept {
    const std::string_view trimmed = ez_proj_detail::trim_sv(raw);
    if (equals_ascii_ci(trimmed, "e26") || equals_ascii_ci(trimmed, "easy26") || trimmed == "26") {
        return LanguageEdition::Easy26;
    }
    if (equals_ascii_ci(trimmed, "e27") || equals_ascii_ci(trimmed, "easy27") || trimmed == "27") {
        return LanguageEdition::Easy27;
    }
    return std::nullopt;
}

// 2. *.eproj Manifest Reader / Writer

std::string EzManifest::effective_source_dir() const {
    const std::string norm = ez_proj_detail::normalize_rel_dir(source_dir);
    return norm.empty() ? std::string("src") : norm;
}

std::string EzManifest::effective_forms_dir() const {
    const std::string norm_forms = ez_proj_detail::normalize_rel_dir(forms_dir);
    if (!norm_forms.empty()) return norm_forms;
    const std::string norm_src = ez_proj_detail::normalize_rel_dir(source_dir);
    if (norm_src.empty()) return std::string("forms");
    return norm_src + "/forms";
}

std::string EzManifest::effective_assets_dir() const {
    const std::string norm_assets = ez_proj_detail::normalize_rel_dir(assets_dir);
    if (!norm_assets.empty()) return norm_assets;
    const std::string norm_src = ez_proj_detail::normalize_rel_dir(source_dir);
    if (norm_src.empty()) return std::string("assets");
    return norm_src + "/assets";
}

std::string_view compile_target_to_string(eobjparse::sections::CompileTarget target) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    switch (target) {
        case CT::UniversalApp:     return "UniversalApp";
        case CT::WindowsForm:      return "WinForm";
        case CT::WindowsConsole:   return "WinConsole";
        case CT::WindowsDll:       return "WinDll";
        case CT::WindowsModule:    return "WinModule";
        case CT::LinuxConsole:     return "LinuxConsole";
        case CT::LinuxModule:      return "LinuxModule";
        case CT::AndroidNativeApp: return "AndroidApp";
        case CT::HarmonyNativeApp: return "HarmonyApp";
    }
    return "UniversalApp";
}

std::optional<eobjparse::sections::CompileTarget> compile_target_from_string(std::string_view s) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    if (s == "UniversalApp")                                              return CT::UniversalApp;
    if (s == "WinForm" || s == "WindowsForm")                             return CT::WindowsForm;
    if (s == "WinConsole" || s == "WindowsConsole")                       return CT::WindowsConsole;
    if (s == "WinDll" || s == "WindowsDll")                               return CT::WindowsDll;
    if (s == "WinModule" || s == "WindowsModule")                         return CT::WindowsModule;
    if (s == "LinuxConsole")                                              return CT::LinuxConsole;
    if (s == "LinuxModule")                                               return CT::LinuxModule;
    if (s == "AndroidApp" || s == "AndroidNativeApp" || s == "MobileApp") return CT::AndroidNativeApp;
    if (s == "HarmonyApp" || s == "HarmonyNativeApp")                     return CT::HarmonyNativeApp;
    return std::nullopt;
}

bool parse_ez_manifest(std::string_view jsonc_utf8, EzManifest& out, std::string* error) {
    using namespace ez_proj_detail;

    const std::string_view clean = strip_bom(jsonc_utf8);
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(clean.data()), clean.size(), kJsoncReadFlags, nullptr, &err);
    if (!doc) {
        if (error) {
            *error = std::string("工程清单 (.eproj) 解析失败 (byte ") + std::to_string(err.pos) + "): " +
                     (err.msg ? err.msg : "unknown error");
        }
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 根节点必须是对象";
        return false;
    }

    EzManifest m;
    const std::string raw_std = get_str(root, "standard");
    const auto norm_std = normalize_project_standard(raw_std);
    if (!norm_std.has_value()) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 缺少或不支持的 standard 字段（应为 \"easy\"，兼容旧版 \"e26\"）";
        return false;
    }
    m.standard = std::string(*norm_std);

    if (yyjson_val* ed = yyjson_obj_get(root, "edition"); ed && !yyjson_is_null(ed)) {
        if (!yyjson_is_str(ed)) {
            yyjson_doc_free(doc);
            if (error) *error = "工程清单 (.eproj) 字段 \"edition\" 必须是字符串";
            return false;
        }
        const std::string_view raw_ed = trim_sv(std::string_view(yyjson_get_str(ed), yyjson_get_len(ed)));
        if (!raw_ed.empty()) {
            const auto parsed_ed = language_edition_from_string(raw_ed);
            if (!parsed_ed.has_value()) {
                yyjson_doc_free(doc);
                if (error) *error = "工程清单 (.eproj) 包含不支持的 edition: \"" + std::string(raw_ed) + "\"";
                return false;
            }
            m.edition = *parsed_ed;
        }
    }

    m.name = get_str(root, "name");
    if (m.name.empty()) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 缺少必填字段 \"name\"";
        return false;
    }

    const std::string target_str = get_str(root, "target");
    const auto target_opt = compile_target_from_string(target_str);
    if (!target_opt.has_value()) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 包含无效的 target: \"" + target_str + "\"";
        return false;
    }
    m.target = *target_opt;

    auto parse_opt_dir = [&](const char* key, std::string& dst) -> bool {
        yyjson_val* v = yyjson_obj_get(root, key);
        if (!v || yyjson_is_null(v)) return true;
        if (!yyjson_is_str(v)) {
            if (error) {
                *error = std::string("工程清单 (.eproj) 字段 \"") + key + "\" 必须是字符串";
            }
            return false;
        }
        const std::string_view raw = trim_sv(std::string_view(yyjson_get_str(v), yyjson_get_len(v)));
        if (raw.empty()) {
            dst.clear();
            return true;
        }
        if (!is_safe_project_rel_path(raw)) {
            if (error) {
                *error = std::string("工程清单 (.eproj) 包含不安全的目录路径 \"") + key + "\": \"" +
                         std::string(raw) + "\"";
            }
            return false;
        }
        dst = normalize_rel_dir(raw);
        return true;
    };
    if (!parse_opt_dir("sourceDir", m.source_dir) ||
        !parse_opt_dir("formsDir", m.forms_dir) ||
        !parse_opt_dir("assetsDir", m.assets_dir)) {
        yyjson_doc_free(doc);
        return false;
    }

    if (yyjson_val* ver = yyjson_obj_get(root, "version")) {
        if (yyjson_is_str(ver)) {
            parse_version_string(std::string_view(yyjson_get_str(ver), yyjson_get_len(ver)), m.version);
        } else if (yyjson_is_obj(ver)) {
            m.version.major = get_u32(ver, "major", 1);
            m.version.minor = get_u32(ver, "minor", 0);
            m.version.build = get_u32(ver, "build", 0);
            m.version.revision = get_u32(ver, "revision", 0);
        }
    }

    if (yyjson_val* entry = yyjson_obj_get(root, "entry")) {
        if (yyjson_is_str(entry)) {
            const std::string e(yyjson_get_str(entry), yyjson_get_len(entry));
            if (e == "_启动子程序" || e.starts_with("_")) {
                m.entry.subprogram = e;
            } else {
                m.entry.window = e;
            }
        } else if (yyjson_is_obj(entry)) {
            m.entry.window = get_str(entry, "window");
            m.entry.subprogram = get_str(entry, "subprogram");
        }
    }

    if (yyjson_val* libs = yyjson_obj_get(root, "libraries"); libs && yyjson_is_arr(libs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(libs, idx, max, item) {
            EzLibraryRef ref;
            if (yyjson_is_str(item)) {
                ref.stem.assign(yyjson_get_str(item), yyjson_get_len(item));
            } else if (yyjson_is_obj(item)) {
                ref.stem = get_str(item, "stem");
                ref.guid = get_str(item, "guid");
                ref.min_version = get_str(item, "minVersion");
                ref.optional = get_bool(item, "optional", false);
            }
            if (!ref.stem.empty()) m.libraries.push_back(std::move(ref));
        }
    }

    if (yyjson_val* conds = yyjson_obj_get(root, "conditions"); conds && yyjson_is_obj(conds)) {
        m.conditions.active = get_str(conds, "active");
        if (yyjson_val* profs = yyjson_obj_get(conds, "profiles"); profs && yyjson_is_obj(profs)) {
            size_t idx = 0, max = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(profs, idx, max, k, v) {
                if (!yyjson_is_str(k) || !yyjson_is_arr(v)) continue;
                EzConditionProfile p;
                p.label.assign(yyjson_get_str(k), yyjson_get_len(k));
                size_t mi = 0, mmax = 0;
                yyjson_val* mval = nullptr;
                yyjson_arr_foreach(v, mi, mmax, mval) {
                    if (yyjson_is_str(mval)) {
                        p.macros.emplace_back(yyjson_get_str(mval), yyjson_get_len(mval));
                    }
                }
                m.conditions.profiles.push_back(std::move(p));
            }
        }
    }

    if (yyjson_val* mods = yyjson_obj_get(root, "modules"); mods && yyjson_is_arr(mods)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(mods, idx, max, item) {
            EzModuleRef mod;
            if (yyjson_is_str(item)) {
                mod.path = normalize_posix_path(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
            } else if (yyjson_is_obj(item)) {
                mod.path = normalize_posix_path(get_str(item, "path"));
                mod.alias = get_str(item, "alias");
                mod.optional = get_bool(item, "optional", false);
                mod.re_export = get_bool(item, "reExport", get_bool(item, "continuePublic", false));
            }
            if (!mod.path.empty()) m.modules.push_back(std::move(mod));
        }
    }

    if (yyjson_val* srcs = yyjson_obj_get(root, "sources"); srcs && yyjson_is_arr(srcs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(srcs, idx, max, item) {
            if (yyjson_is_str(item)) {
                m.sources.push_back(normalize_posix_path(std::string_view(yyjson_get_str(item), yyjson_get_len(item))));
            }
        }
    }

    if (yyjson_val* meta = yyjson_obj_get(root, "metadata"); meta && yyjson_is_obj(meta)) {
        m.metadata.author = get_str(meta, "author");
        m.metadata.email = get_str(meta, "email");
        m.metadata.homepage = get_str(meta, "homepage");
        m.metadata.copyright = get_str(meta, "copyright");
        m.metadata.description = get_str(meta, "description");
        m.metadata.remark = get_str(meta, "remark");
        m.metadata.icon = get_str(meta, "icon");
        m.metadata.debug_args = get_str(meta, "debugArgs");
    }

    if (yyjson_val* bld = yyjson_obj_get(root, "build"); bld && yyjson_is_obj(bld)) {
        m.build.default_arch = get_str(bld, "defaultArch");
        m.build.link = get_str(bld, "link");
        if (yyjson_val* cb = yyjson_obj_get(bld, "checkBounds"); cb && yyjson_is_bool(cb)) {
            m.build.check_bounds = yyjson_get_bool(cb);
        }
    }

    yyjson_doc_free(doc);
    out = std::move(m);
    return true;
}

std::string write_ez_manifest(const EzManifest& m, bool pretty) {
    using namespace ez_proj_detail;

    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return {};
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    const std::string_view std_sv =
        normalize_project_standard(m.standard).value_or(kCanonicalProjectStandard);
    yyjson_mut_obj_add_strncpy(doc, root, "standard", std_sv.data(), std_sv.size());
    if (m.edition != LanguageEdition::Easy26) {
        const std::string_view ed_sv = language_edition_to_string(m.edition);
        yyjson_mut_obj_add_strncpy(doc, root, "edition", ed_sv.data(), ed_sv.size());
    }
    yyjson_mut_obj_add_strncpy(doc, root, "name", m.name.data(), m.name.size());
    const std::string_view target_sv = compile_target_to_string(m.target);
    yyjson_mut_obj_add_strncpy(doc, root, "target", target_sv.data(), target_sv.size());

    if (const std::string src_dir = normalize_rel_dir(m.source_dir); !src_dir.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "sourceDir", src_dir.data(), src_dir.size());
    }
    if (const std::string forms_dir = normalize_rel_dir(m.forms_dir); !forms_dir.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "formsDir", forms_dir.data(), forms_dir.size());
    }
    if (const std::string assets_dir = normalize_rel_dir(m.assets_dir); !assets_dir.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "assetsDir", assets_dir.data(), assets_dir.size());
    }

    yyjson_mut_val* ver = yyjson_mut_obj(doc);
    yyjson_mut_obj_add_uint(doc, ver, "major", m.version.major);
    yyjson_mut_obj_add_uint(doc, ver, "minor", m.version.minor);
    yyjson_mut_obj_add_uint(doc, ver, "build", m.version.build);
    yyjson_mut_obj_add_uint(doc, ver, "revision", m.version.revision);
    yyjson_mut_obj_add_val(doc, root, "version", ver);

    if (!m.entry.empty()) {
        yyjson_mut_val* entry = yyjson_mut_obj(doc);
        if (!m.entry.window.empty()) {
            yyjson_mut_obj_add_strncpy(doc, entry, "window", m.entry.window.data(), m.entry.window.size());
        }
        if (!m.entry.subprogram.empty()) {
            yyjson_mut_obj_add_strncpy(doc, entry, "subprogram", m.entry.subprogram.data(), m.entry.subprogram.size());
        }
        yyjson_mut_obj_add_val(doc, root, "entry", entry);
    }

    yyjson_mut_val* libs = yyjson_mut_arr(doc);
    for (const auto& lib : m.libraries) {
        if (lib.guid.empty() && lib.min_version.empty() && !lib.optional) {
            yyjson_mut_arr_add_strncpy(doc, libs, lib.stem.data(), lib.stem.size());
        } else {
            yyjson_mut_val* obj = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strncpy(doc, obj, "stem", lib.stem.data(), lib.stem.size());
            if (!lib.guid.empty()) {
                yyjson_mut_obj_add_strncpy(doc, obj, "guid", lib.guid.data(), lib.guid.size());
            }
            if (!lib.min_version.empty()) {
                yyjson_mut_obj_add_strncpy(doc, obj, "minVersion", lib.min_version.data(), lib.min_version.size());
            }
            if (lib.optional) {
                yyjson_mut_obj_add_bool(doc, obj, "optional", true);
            }
            yyjson_mut_arr_append(libs, obj);
        }
    }
    yyjson_mut_obj_add_val(doc, root, "libraries", libs);

    if (!m.conditions.empty()) {
        yyjson_mut_val* conds = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, conds, "active", m.conditions.active.data(), m.conditions.active.size());
        yyjson_mut_val* profs = yyjson_mut_obj(doc);
        for (const auto& p : m.conditions.profiles) {
            yyjson_mut_val* arr = yyjson_mut_arr(doc);
            for (const auto& mac : p.macros) {
                yyjson_mut_arr_add_strncpy(doc, arr, mac.data(), mac.size());
            }
            yyjson_mut_val* pk = yyjson_mut_strncpy(doc, p.label.data(), p.label.size());
            yyjson_mut_obj_add(profs, pk, arr);
        }
        yyjson_mut_obj_add_val(doc, conds, "profiles", profs);
        yyjson_mut_obj_add_val(doc, root, "conditions", conds);
    }

    if (!m.modules.empty()) {
        yyjson_mut_val* mods = yyjson_mut_arr(doc);
        for (const auto& mod : m.modules) {
            if (mod.alias.empty() && !mod.optional && !mod.re_export) {
                yyjson_mut_arr_add_strncpy(doc, mods, mod.path.data(), mod.path.size());
            } else {
                yyjson_mut_val* obj = yyjson_mut_obj(doc);
                yyjson_mut_obj_add_strncpy(doc, obj, "path", mod.path.data(), mod.path.size());
                if (!mod.alias.empty()) {
                    yyjson_mut_obj_add_strncpy(doc, obj, "alias", mod.alias.data(), mod.alias.size());
                }
                if (mod.optional) {
                    yyjson_mut_obj_add_bool(doc, obj, "optional", true);
                }
                if (mod.re_export) {
                    yyjson_mut_obj_add_bool(doc, obj, "reExport", true);
                }
                yyjson_mut_arr_append(mods, obj);
            }
        }
        yyjson_mut_obj_add_val(doc, root, "modules", mods);
    }

    if (!m.sources.empty()) {
        yyjson_mut_val* srcs = yyjson_mut_arr(doc);
        for (const auto& s : m.sources) {
            yyjson_mut_arr_add_strncpy(doc, srcs, s.data(), s.size());
        }
        yyjson_mut_obj_add_val(doc, root, "sources", srcs);
    }

    if (!m.metadata.empty()) {
        yyjson_mut_val* meta = yyjson_mut_obj(doc);
        auto add_opt = [&](const char* k, const std::string& v) {
            if (!v.empty()) yyjson_mut_obj_add_strncpy(doc, meta, k, v.data(), v.size());
        };
        add_opt("author", m.metadata.author);
        add_opt("email", m.metadata.email);
        add_opt("homepage", m.metadata.homepage);
        add_opt("copyright", m.metadata.copyright);
        add_opt("description", m.metadata.description);
        add_opt("remark", m.metadata.remark);
        add_opt("icon", m.metadata.icon);
        add_opt("debugArgs", m.metadata.debug_args);
        yyjson_mut_obj_add_val(doc, root, "metadata", meta);
    }

    if (!m.build.empty()) {
        yyjson_mut_val* bld = yyjson_mut_obj(doc);
        if (!m.build.default_arch.empty()) {
            yyjson_mut_obj_add_strncpy(doc, bld, "defaultArch",
                                       m.build.default_arch.data(), m.build.default_arch.size());
        }
        if (!m.build.link.empty()) {
            yyjson_mut_obj_add_strncpy(doc, bld, "link", m.build.link.data(), m.build.link.size());
        }
        if (m.build.check_bounds.has_value()) {
            yyjson_mut_obj_add_bool(doc, bld, "checkBounds", *m.build.check_bounds);
        }
        yyjson_mut_obj_add_val(doc, root, "build", bld);
    }

    std::string out = serialize_mut_doc(doc, pretty);
    yyjson_mut_doc_free(doc);
    return out;
}

bool load_ez_manifest_file(const std::filesystem::path& path, EzManifest& out, std::string* error) {
    std::string raw;
    if (!ez_proj_detail::read_text_file(path, raw, error)) return false;
    return parse_ez_manifest(raw, out, error);
}

bool save_ez_manifest_file(const std::filesystem::path& path, const EzManifest& manifest, std::string* error) {
    return ez_proj_detail::write_text_file(path, write_ez_manifest(manifest, true), error);
}

} // namespace easy_lang
