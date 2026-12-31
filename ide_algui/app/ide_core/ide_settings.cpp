#include "ide_core/ide_settings.hpp"
#include "edk/platform.hpp"
#include "edk/runtime_identity.hpp"

#include "ide_core/ide_project_store.hpp"
#include "platform/ec_platform_cpp.h"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

std::string get_env_utf8(const char* name) {
    return (name && name[0]) ? ec::platform::env_get(name) : std::string{};
}

std::string get_exe_dir_utf8() { return ec::platform::executable_dir(); }

std::string trim_copy(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

bool is_regular_file_safe(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && !ec;
}

bool is_dir_safe(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec) && !ec;
}

bool exists_safe(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec) && !ec;
}

fs::path platform_user_config_dir() {
#ifdef _WIN32
    if (const std::string app_data = get_env_utf8("APPDATA"); !app_data.empty())
        return utf8_to_fs_path(app_data) / "easy-core";
    if (const std::string prof = get_env_utf8("USERPROFILE"); !prof.empty())
        return utf8_to_fs_path(prof) / ".config" / "easy-core";
    return fs::path("easy-core");
#elif defined(__APPLE__)
    if (const std::string home = get_env_utf8("HOME"); !home.empty())
        return utf8_to_fs_path(home) / "Library" / "Application Support" / "easy-core";
    return fs::path(".easy-core");
#else
    if (const std::string xdg = get_env_utf8("XDG_CONFIG_HOME"); !xdg.empty())
        return utf8_to_fs_path(xdg) / "easy-core";
    if (const std::string home = get_env_utf8("HOME"); !home.empty())
        return utf8_to_fs_path(home) / ".config" / "easy-core";
    return fs::path(".easy-core");
#endif
}

void sanitize_hex_field(std::string& f) {
    f = trim_copy(f);
    if (f.empty()) return;
    uint8_t r = 0, g = 0, b = 0, a = 255;
    if (parse_ide_hex_color(f, r, g, b, a)) {
        f = format_ide_hex_color(r, g, b, a);
    } else {
        f.clear();
    }
}

void sanitize_color_scheme(IdeCodeColorScheme& cs) {
    for (const auto& field : kIdeCodeColorFields) sanitize_hex_field(cs.*field.member);
}

void sanitize_backdrop(IdeCodeBackdrop& bg) {
    bg.path = trim_copy(bg.path);
    bg.opacity = std::clamp(bg.opacity, 0, 100);
    bg.mode = std::clamp(bg.mode, 0, 3);
}

IdeEditorSettings sanitize_editor_settings(IdeEditorSettings s) {
    s.font_family = trim_copy(s.font_family);
    if (s.font_family.empty()) s.font_family = default_ide_code_font_family();
#ifndef _WIN32
    // 若跨平台共用 Windows 写出的 settings.json，Linux 上通常没有 SimSun，平滑回落到等宽中文字体
    if (s.font_family == "SimSun" || s.font_family == "NSimSun" || s.font_family == "宋体") {
        s.font_family = default_ide_code_font_family();
    }
#endif
    if (s.font_size < kMinIdeCodeFontSize || s.font_size > kMaxIdeCodeFontSize)
        s.font_size = default_ide_code_font_size();
    if (s.font_weight < 100 || s.font_weight > 900) s.font_weight = 400;
    if (s.statement_lead < kMinIdeStatementLead || s.statement_lead > kMaxIdeStatementLead)
        s.statement_lead = 4;
    s.code_header_position = std::clamp(s.code_header_position, 0, 1);
    s.param_expand_style = std::clamp(s.param_expand_style, 0, 1);
    s.hover_tip_style = std::clamp(s.hover_tip_style, 0, 1);
    s.color_scheme = trim_copy(s.color_scheme);
    std::unordered_map<std::string, bool> names;
    std::erase_if(s.profiles, [&](IdeCodeProfile& p) {
        p.name = trim_copy(p.name);
        if (p.name.empty() || !names.emplace(p.name, true).second) return true;
        if (!is_ide_code_scheme(p.base)) p.base = "classic_dark";
        sanitize_color_scheme(p.colors);
        sanitize_backdrop(p.backdrop);
        return false;
    });
    if (!is_ide_code_scheme(s.color_scheme) && !s.active_profile()) s.color_scheme.clear();
    sanitize_backdrop(s.backdrop_dark);
    sanitize_backdrop(s.backdrop_light);
    sanitize_color_scheme(s.custom_colors_dark);
    sanitize_color_scheme(s.custom_colors_light);
    return s;
}

void read_str(yyjson_val* obj, const char* key, std::string& dst) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_str(v))
        dst.assign(yyjson_get_str(v), yyjson_get_len(v));
}

void read_int(yyjson_val* obj, const char* key, int& dst) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_int(v))
        dst = static_cast<int>(yyjson_get_sint(v));
}

void read_bool(yyjson_val* obj, const char* key, bool& dst) {
    if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_bool(v))
        dst = yyjson_get_bool(v);
}

void put_or_replace_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, const std::string& val) {
    yyjson_mut_obj_remove_key(obj, key);
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

void put_or_replace_int(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, int val) {
    yyjson_mut_obj_remove_key(obj, key);
    yyjson_mut_obj_add_int(doc, obj, key, val);
}

void put_or_replace_bool(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, bool val) {
    yyjson_mut_obj_remove_key(obj, key);
    yyjson_mut_obj_add_bool(doc, obj, key, val);
}

void put_or_replace_real(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, double val) {
    yyjson_mut_obj_remove_key(obj, key);
    yyjson_mut_obj_add_real(doc, obj, key, val);
}

void read_color_scheme_obj(yyjson_val* obj, IdeCodeColorScheme& cs) {
    if (!yyjson_is_obj(obj)) return;
    for (const auto& field : kIdeCodeColorFields) read_str(obj, field.key, cs.*field.member);
}

void write_color_scheme_obj(yyjson_mut_doc* doc, yyjson_mut_val* parent, const char* key,
                            const IdeCodeColorScheme& cs) {
    yyjson_mut_obj_remove_key(parent, key);
    yyjson_mut_val* obj = nullptr;
    for (const auto& field : kIdeCodeColorFields) {
        const auto& value = cs.*field.member;
        if (value.empty()) continue;
        if (!obj) obj = yyjson_mut_obj_add_obj(doc, parent, key);
        yyjson_mut_obj_add_strncpy(doc, obj, field.key, value.data(), value.size());
    }
}

void read_backdrop(yyjson_val* obj, IdeCodeBackdrop& bg) {
    if (!yyjson_is_obj(obj)) return;
    read_str(obj, "path", bg.path);
    read_int(obj, "opacity", bg.opacity);
    read_int(obj, "mode", bg.mode);
}

void write_backdrop(yyjson_mut_doc* doc, yyjson_mut_val* parent, const char* key,
                    const IdeCodeBackdrop& bg) {
    yyjson_mut_obj_remove_key(parent, key);
    if (bg.path.empty() && bg.mode == 0 && bg.opacity == IdeCodeBackdrop{}.opacity) return;
    auto* obj = yyjson_mut_obj_add_obj(doc, parent, key);
    put_or_replace_str(doc, obj, "path", bg.path);
    put_or_replace_int(doc, obj, "opacity", bg.opacity);
    put_or_replace_int(doc, obj, "mode", bg.mode);
}

int hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

} // namespace

bool parse_ide_hex_color(std::string_view hex, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) noexcept {
    while (!hex.empty() && std::isspace(static_cast<unsigned char>(hex.front()))) hex.remove_prefix(1);
    while (!hex.empty() && std::isspace(static_cast<unsigned char>(hex.back()))) hex.remove_suffix(1);
    if (!hex.empty() && hex.front() == '#') hex.remove_prefix(1);
    if (hex.size() != 6 && hex.size() != 8) return false;
    auto pair = [&](size_t i, uint8_t& out) -> bool {
        const int hi = hex_nibble(hex[i]);
        const int lo = hex_nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out = static_cast<uint8_t>((hi << 4) | lo);
        return true;
    };
    uint8_t rr = 0, gg = 0, bb = 0, aa = 255;
    if (!pair(0, rr) || !pair(2, gg) || !pair(4, bb)) return false;
    if (hex.size() == 8 && !pair(6, aa)) return false;
    r = rr; g = gg; b = bb; a = aa;
    return true;
}

std::string format_ide_hex_color(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    char buf[16]{};
    if (a == 255u) {
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", r, g, b);
    } else {
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", r, g, b, a);
    }
    return buf;
}

static IdeCodeColorScheme base_syntax_colors(std::string_view scheme_id, bool light_theme) {
    if (scheme_id == "classic_light" || (scheme_id.empty() && light_theme)) {
        // 原版易语言默认配色（对齐 e.exe 内置 64 色表：白底黑字、纯蓝流程/类型、深红命令/数值、青绿字符串、藏青常量/括号、绿备注）
        return IdeCodeColorScheme{
            "#FFFFFF", "#000000", "#0000FF", "#0000FF",
            "#800000", "#000000", "#000080", "#008080",
            "#800000", "#008000", "#ADD6FFA0", "#EEF3FA"
        };
    }
    if (scheme_id == "high_contrast") {
        return IdeCodeColorScheme{
            "#0C0C0E", "#FFFFFF", "#58B8FF", "#3FE8C8",
            "#FFE875", "#9CE2FF", "#E59BFF", "#FFA67A",
            "#B8F29A", "#7CD967", "#2E66A8CC", "#1C1E26"
        };
    }
    if (scheme_id == "ocean_blue") {
        return IdeCodeColorScheme{
            "#162030", "#E2ECF8", "#68B6FF", "#56DEC4",
            "#F2DC88", "#9ED6FF", "#D2A8FF", "#F2A482",
            "#B6E2A2", "#78B872", "#2D5D94C0", "#1E2C42"
        };
    }
    if (scheme_id != "vs2026_dark") {
        // 经典暗色。命令用暖橙，流程用蓝，局部变量用浅蓝。
        return IdeCodeColorScheme{
            "#28282D", "#D4D4D4", "#61B5F5", "#BDCDE0",
            "#E6A15C", "#9CDCFE", "#E8B87F", "#D9B477",
            "#C7D8E7", "#91ABCB", "#355D86DA", "#303137"
        };
    }
    return IdeCodeColorScheme{
        "#1E1E1E", "#E4E4E4", "#569CD6", "#4EC9B0",
        "#DCDCAA", "#9CDCFE", "#C586C0", "#CE9178",
        "#B5CEA8", "#6A9955", "#264F78B9", "#28282A"
    };
}

IdeCodeColorScheme preset_ide_code_colors(std::string_view id, bool light_theme) {
    auto c = base_syntax_colors(id, light_theme);
    const bool light = id == "classic_light" || (id.empty() && light_theme);
    const bool classic = !light && (id.empty() || id == "classic_dark");
    c.global_variable = light ? "#000000" : "#EBC5A9";
    c.member = light ? "#000000" : "#D6BBEF";
    c.parameter = light ? "#000000" : "#A1DDCB";
    c.inactive = light ? "#6D717C" : "#A0A4AE";
    c.macro = light ? "#881798"
        : id == "high_contrast" ? "#F0A3FF"
        : id == "ocean_blue" ? "#DC9EFF"
        : id == "vs2026_dark" ? "#CE84E8"
        : "#D28CE8";
    c.header = classic ? "#303036" : "#00000000";
    c.header_text = classic ? "#B6BAC5" : light ? "#000000" : "#AAAAAA";
    c.rule = classic ? "#39393F" : light ? "#888888" : "#3C3C3C";
    c.gutter = classic ? "#242429" : light ? "#ECECEC" : "#333333";
    c.line_number = classic ? "#8F97A6" : light ? "#0085C4" : "#70A6D2";
    c.active_border = light ? "#D4E0F0" : classic ? "#40414A" :
        id == "high_contrast" ? "#2C2E39" : id == "ocean_blue" ? "#2E3C55" : "#38383D";
    c.flow = classic ? "#5B89B5" : light ? "#808080" : "#7494C4";
    c.bracket = classic ? "#C0CCDA" : light ? "#000080" : "#FFD700";
    return c;
}

const IdeCodeProfile* IdeEditorSettings::active_profile() const {
    const std::string_view id = color_scheme;
    if (!id.starts_with("custom:")) return nullptr;
    for (const auto& p : profiles) if (p.name == id.substr(7)) return &p;
    return nullptr;
}

const IdeCodeBackdrop& IdeEditorSettings::backdrop(bool light) const {
    if (const auto* p = active_profile()) return p->backdrop;
    return light ? backdrop_light : backdrop_dark;
}

IdeCodeColorScheme resolve_effective_code_colors(const IdeEditorSettings& settings, bool light_theme) {
    // 命名方案独立于外壳明暗。旧配置继续跟随明暗主题，保留原有覆盖项。
    const auto* p = settings.active_profile();
    std::string_view id = p ? p->base : settings.color_scheme;
    if (!p && light_theme) id = "classic_light";
    else if (!p && id == "classic_light") id = "classic_dark";
    auto out = preset_ide_code_colors(id, light_theme);
    const auto& ov = p ? p->colors : light_theme ? settings.custom_colors_light : settings.custom_colors_dark;
    for (const auto& field : kIdeCodeColorFields) {
        const auto& value = ov.*field.member;
        if (!value.empty()) out.*field.member = value;
    }
    return out;
}

std::string resolve_ide_settings_path() {
    // 0) 便携模式严格锁死：只要当前安装目录含 portable 标记，直接忽略所有外部环境变量和 %APPDATA%
    if (const std::string exe_dir = get_exe_dir_utf8(); !exe_dir.empty()) {
        const fs::path d = utf8_to_fs_path(exe_dir);
        for (const fs::path& r : {d, d.has_parent_path() ? d.parent_path() : fs::path{}}) {
            if (!r.empty() && exists_safe(r / "portable"))
                return fs_path_to_utf8((r / "config" / "settings.json").lexically_normal());
        }
    }

    // 1) 显式配置环境变量：OPENEASY_CONFIG > EASYCORE_CONFIG
    for (const char* env_var : {"OPENEASY_CONFIG", "EASYCORE_CONFIG"}) {
        if (const std::string env_cfg = trim_copy(get_env_utf8(env_var)); !env_cfg.empty()) {
            const bool ends_sep = env_cfg.back() == '\\' || env_cfg.back() == '/';
            const fs::path p = utf8_to_fs_path(env_cfg);
            if (ends_sep || is_dir_safe(p))
                return fs_path_to_utf8((p / "settings.json").lexically_normal());
            return fs_path_to_utf8(p.lexically_normal());
        }
    }

    std::vector<fs::path> roots;
    auto push_unique = [&](const fs::path& p) {
        if (p.empty()) return;
        const fs::path n = p.lexically_normal();
        for (const auto& ex : roots)
            if (ex == n) return;
        roots.push_back(n);
    };
    if (const std::string exe_dir = get_exe_dir_utf8(); !exe_dir.empty()) {
        const fs::path d = utf8_to_fs_path(exe_dir);
        push_unique(d);
        if (d.has_parent_path()) {
            push_unique(d.parent_path());
            if (d.parent_path().has_parent_path()) push_unique(d.parent_path().parent_path());
        }
    }
    for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
        if (const std::string env_home = trim_copy(get_env_utf8(env_var)); !env_home.empty())
            push_unique(utf8_to_fs_path(env_home));
    }

    for (const auto& r : roots) {
        const fs::path c = r / "config" / "settings.json";
        if (is_regular_file_safe(c)) return fs_path_to_utf8(c.lexically_normal());
    }
    for (const auto& r : roots) {
        if (is_dir_safe(r / "config") || exists_safe(r / "portable"))
            return fs_path_to_utf8((r / "config" / "settings.json").lexically_normal());
    }
    return fs_path_to_utf8((platform_user_config_dir() / "settings.json").lexically_normal());
}

IdeEditorSettings load_ide_editor_settings(const std::string& path_override_utf8) {
    IdeEditorSettings out;
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_str);
    if (!is_regular_file_safe(p)) return sanitize_editor_settings(out);

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return sanitize_editor_settings(out);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();

    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr doc(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, nullptr), &yyjson_doc_free);
    if (!doc) return sanitize_editor_settings(out);

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return sanitize_editor_settings(out);

    if (yyjson_val* ed = yyjson_obj_get(root, "editor"); yyjson_is_obj(ed)) {
        read_str(ed, "fontFamily", out.font_family);
        read_int(ed, "fontSize", out.font_size);
        read_int(ed, "fontWeight", out.font_weight);
        read_bool(ed, "fontItalic", out.font_italic);
        read_int(ed, "statementLead", out.statement_lead);
        read_int(ed, "codeHeaderPosition", out.code_header_position);
        read_int(ed, "paramExpandStyle", out.param_expand_style);
        read_int(ed, "hoverTipStyle", out.hover_tip_style);
        read_bool(ed, "autoSignatureHelp", out.auto_signature_help);
        read_bool(ed, "dottedBranchLines", out.dotted_branch_lines);
        read_bool(ed, "showBlockLines", out.show_block_lines);
        read_bool(ed, "showArgumentLines", out.show_argument_lines);
        // 旧版 showArgumentNames 曾同时控制未展开语句行尾药丸且默认 false；
        // 对齐原版易语言（默认展开显示 ※参数名：）后改用 showExpandedArgNames 持久化，
        // 老配置无该键时自动平滑升级为默认 true。
        read_bool(ed, "showExpandedArgNames", out.show_argument_names);
        read_bool(ed, "showLineNumbers", out.show_line_numbers);
        read_bool(ed, "showCodeGrid", out.show_code_grid);
        read_bool(ed, "scrollBeyondLastLine", out.scroll_beyond_last_line);
        read_str(ed, "colorScheme", out.color_scheme);
        read_color_scheme_obj(yyjson_obj_get(ed, "colorsDark"), out.custom_colors_dark);
        read_color_scheme_obj(yyjson_obj_get(ed, "colorsLight"), out.custom_colors_light);
        read_backdrop(yyjson_obj_get(ed, "backdropDark"), out.backdrop_dark);
        read_backdrop(yyjson_obj_get(ed, "backdropLight"), out.backdrop_light);
        size_t i, count;
        yyjson_val* item;
        yyjson_arr_foreach(yyjson_obj_get(ed, "colorProfiles"), i, count, item) {
            if (!yyjson_is_obj(item)) continue;
            auto& p = out.profiles.emplace_back();
            read_str(item, "name", p.name);
            read_str(item, "base", p.base);
            read_color_scheme_obj(yyjson_obj_get(item, "colors"), p.colors);
            read_backdrop(yyjson_obj_get(item, "backdrop"), p.backdrop);
        }
    }
    return sanitize_editor_settings(out);
}

bool save_ide_editor_settings(const IdeEditorSettings& raw_settings,
                              std::string* out_error,
                              const std::string& path_override_utf8) {
    const IdeEditorSettings s = sanitize_editor_settings(raw_settings);
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path target = utf8_to_fs_path(path_str);
    if (target.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }

    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            if (out_error) *out_error = "无法创建配置目录: " + ec.message();
            return false;
        }
    }

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(nullptr, &yyjson_mut_doc_free);

    // 若已有 settings.json，保留其中的 paths / compiler / designer / ui 等节点，仅更新 "editor"
    if (is_regular_file_safe(target)) {
        std::ifstream ifs(target, std::ios::binary);
        if (ifs) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string existing = ss.str();
            if (existing.size() >= 3 &&
                static_cast<unsigned char>(existing[0]) == 0xEF &&
                static_cast<unsigned char>(existing[1]) == 0xBB &&
                static_cast<unsigned char>(existing[2]) == 0xBF) {
                existing.erase(0, 3);
            }
            using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
            constexpr yyjson_read_flag kFlags =
                YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
            DocPtr old_doc(yyjson_read_opts(existing.data(), existing.size(), kFlags, nullptr, nullptr),
                           &yyjson_doc_free);
            if (old_doc && yyjson_is_obj(yyjson_doc_get_root(old_doc.get()))) {
                mdoc.reset(yyjson_doc_mut_copy(old_doc.get(), nullptr));
            }
        }
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        if (!mdoc) {
            if (out_error) *out_error = "初始化 JSON 文档失败";
            return false;
        }
        yyjson_mut_doc_set_root(mdoc.get(), yyjson_mut_obj(mdoc.get()));
    }

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* ed = yyjson_mut_obj_get(root, "editor");
    if (!yyjson_mut_is_obj(ed)) {
        yyjson_mut_obj_remove_key(root, "editor");
        ed = yyjson_mut_obj_add_obj(mdoc.get(), root, "editor");
    }
    put_or_replace_str(mdoc.get(), ed, "fontFamily", s.font_family);
    put_or_replace_int(mdoc.get(), ed, "fontSize", s.font_size);
    put_or_replace_int(mdoc.get(), ed, "fontWeight", s.font_weight);
    put_or_replace_bool(mdoc.get(), ed, "fontItalic", s.font_italic);
    put_or_replace_int(mdoc.get(), ed, "statementLead", s.statement_lead);
    put_or_replace_int(mdoc.get(), ed, "codeHeaderPosition", s.code_header_position);
    put_or_replace_int(mdoc.get(), ed, "paramExpandStyle", s.param_expand_style);
    put_or_replace_int(mdoc.get(), ed, "hoverTipStyle", s.hover_tip_style);
    put_or_replace_bool(mdoc.get(), ed, "autoSignatureHelp", s.auto_signature_help);
    put_or_replace_bool(mdoc.get(), ed, "dottedBranchLines", s.dotted_branch_lines);
    put_or_replace_bool(mdoc.get(), ed, "showBlockLines", s.show_block_lines);
    put_or_replace_bool(mdoc.get(), ed, "showArgumentLines", s.show_argument_lines);
    put_or_replace_bool(mdoc.get(), ed, "showExpandedArgNames", s.show_argument_names);
    put_or_replace_bool(mdoc.get(), ed, "showLineNumbers", s.show_line_numbers);
    put_or_replace_bool(mdoc.get(), ed, "showCodeGrid", s.show_code_grid);
    put_or_replace_bool(mdoc.get(), ed, "scrollBeyondLastLine", s.scroll_beyond_last_line);
    if (!s.color_scheme.empty()) {
        put_or_replace_str(mdoc.get(), ed, "colorScheme", s.color_scheme);
    } else {
        yyjson_mut_obj_remove_key(ed, "colorScheme");
    }
    write_color_scheme_obj(mdoc.get(), ed, "colorsDark", s.custom_colors_dark);
    write_color_scheme_obj(mdoc.get(), ed, "colorsLight", s.custom_colors_light);
    write_backdrop(mdoc.get(), ed, "backdropDark", s.backdrop_dark);
    write_backdrop(mdoc.get(), ed, "backdropLight", s.backdrop_light);
    yyjson_mut_obj_remove_key(ed, "colorProfiles");
    if (!s.profiles.empty()) {
        auto* arr = yyjson_mut_obj_add_arr(mdoc.get(), ed, "colorProfiles");
        for (const auto& p : s.profiles) {
            auto* item = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            put_or_replace_str(mdoc.get(), item, "name", p.name);
            put_or_replace_str(mdoc.get(), item, "base", p.base);
            write_color_scheme_obj(mdoc.get(), item, "colors", p.colors);
            write_backdrop(mdoc.get(), item, "backdrop", p.backdrop);
        }
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 settings.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');

    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            if (out_error) *out_error = "无法写入临时配置文件";
            return false;
        }
        ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        ofs.flush();
        if (!ofs) {
            if (out_error) *out_error = "写入临时配置文件失败";
            return false;
        }
    }
#ifdef _WIN32
    if (::MoveFileExW(tmp.c_str(), target.c_str(),
                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
#endif
    fs::rename(tmp, target, ec);
    if (ec) {
        // Windows 上目标已存在时 std::filesystem::rename 在部分环境需先删旧文件或覆盖
        std::error_code ec2;
        fs::remove(target, ec2);
        ec.clear();
        fs::rename(tmp, target, ec);
        if (ec) {
            fs::remove(tmp, ec2);
            if (out_error) *out_error = "替换配置文件失败: " + ec.message();
            return false;
        }
    }
    return true;
}

namespace {

std::string lower_ascii_copy(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::string normalize_lib_stem(std::string_view raw) {
    std::string s = trim_copy(raw);
    if (s.empty()) return {};
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    const std::string low = lower_ascii_copy(s);
    if (low.ends_with(".fne") || low.ends_with(".fnl") || low.ends_with(".fnr") ||
        low.ends_with(".npk") || low.ends_with(".opk") || low.ends_with(".dll")) {
        s.resize(s.size() - 4);
    } else if (low.ends_with(".so")) {
        s.resize(s.size() - 3);
        if (s.size() > 3 && lower_ascii_copy(s.substr(0, 3)) == "lib") {
            s.erase(0, 3);
        }
    }
    return trim_copy(s);
}

bool write_json_atomic(const fs::path& target, const std::string& payload, std::string* out_error) {
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            if (out_error) *out_error = "无法创建配置目录: " + ec.message();
            return false;
        }
    }
    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            if (out_error) *out_error = "无法写入临时配置文件";
            return false;
        }
        ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        ofs.flush();
        if (!ofs) {
            if (out_error) *out_error = "写入临时配置文件失败";
            return false;
        }
    }
#ifdef _WIN32
    if (::MoveFileExW(tmp.c_str(), target.c_str(),
                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
#endif
    fs::rename(tmp, target, ec);
    if (ec) {
        std::error_code ec2;
        fs::remove(target, ec2);
        ec.clear();
        fs::rename(tmp, target, ec);
        if (ec) {
            fs::remove(tmp, ec2);
            if (out_error) *out_error = "替换配置文件失败: " + ec.message();
            return false;
        }
    }
    return true;
}

} // namespace

std::string normalize_core_aware_lib_stem(std::string_view file_or_stem) {
    return lower_ascii_copy(normalize_lib_stem(file_or_stem));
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
    if (!is_regular_file_safe(p)) return out;

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return out;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr doc(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, nullptr), &yyjson_doc_free);
    if (!doc) return out;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return out;

    if (yyjson_val* paths = yyjson_obj_get(root, "paths"); yyjson_is_obj(paths)) {
        if (yyjson_val* ld = yyjson_obj_get(paths, "libDir"); yyjson_is_str(ld)) {
            out.lib_dir = trim_copy(std::string_view(yyjson_get_str(ld), yyjson_get_len(ld)));
        }
    }

    if (yyjson_val* sl = yyjson_obj_get(root, "supportLibraries"); yyjson_is_obj(sl)) {
        if (yyjson_val* dir = yyjson_obj_get(sl, "metadataDir"); yyjson_is_str(dir)) {
            out.lib_dir = trim_copy(std::string_view(yyjson_get_str(dir), yyjson_get_len(dir)));
        }
        if (yyjson_val* cl = yyjson_obj_get(sl, "coreLib"); yyjson_is_str(cl)) {
            out.core_lib = trim_copy(std::string_view(yyjson_get_str(cl), yyjson_get_len(cl)));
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
                const std::string low = lower_ascii_copy(stem);
                bool dup = false;
                for (const auto& cur : extras) {
                    if (lower_ascii_copy(cur) == low) { dup = true; break; }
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
        const std::string low = lower_ascii_copy(stem);
        bool dup = false;
        for (const auto& cur : extras) {
            if (lower_ascii_copy(cur) == low) { dup = true; break; }
        }
        if (!dup) extras.push_back(stem);
    }
    std::vector<std::string> cleaned;
    cleaned.reserve(1u + extras.size());
    cleaned.emplace_back(kCanonicalCoreLibStem);
    for (auto& ex : extras) cleaned.push_back(std::move(ex));

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(nullptr, &yyjson_mut_doc_free);
    if (is_regular_file_safe(target)) {
        std::ifstream ifs(target, std::ios::binary);
        if (ifs) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string existing = ss.str();
            if (existing.size() >= 3 &&
                static_cast<unsigned char>(existing[0]) == 0xEF &&
                static_cast<unsigned char>(existing[1]) == 0xBB &&
                static_cast<unsigned char>(existing[2]) == 0xBF) {
                existing.erase(0, 3);
            }
            using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
            constexpr yyjson_read_flag kFlags =
                YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
            DocPtr old_doc(yyjson_read_opts(existing.data(), existing.size(), kFlags, nullptr, nullptr),
                           &yyjson_doc_free);
            if (old_doc && yyjson_is_obj(yyjson_doc_get_root(old_doc.get()))) {
                mdoc.reset(yyjson_doc_mut_copy(old_doc.get(), nullptr));
            }
        }
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        if (!mdoc) {
            if (out_error) *out_error = "初始化 JSON 文档失败";
            return false;
        }
        yyjson_mut_doc_set_root(mdoc.get(), yyjson_mut_obj(mdoc.get()));
    }

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* sl = yyjson_mut_obj_get(root, "supportLibraries");
    if (!yyjson_mut_is_obj(sl)) {
        yyjson_mut_obj_remove_key(root, "supportLibraries");
        sl = yyjson_mut_obj_add_obj(mdoc.get(), root, "supportLibraries");
    }
    put_or_replace_str(mdoc.get(), sl, "metadataDir", trim_copy(settings.lib_dir));
    const std::string trimmed_core = trim_copy(settings.core_lib);
    if (normalize_core_aware_lib_stem(trimmed_core) == kCanonicalCoreLibStem) {
        put_or_replace_str(mdoc.get(), sl, "coreLib", trimmed_core);
    } else {
        yyjson_mut_obj_remove_key(sl, "coreLib");
    }
    yyjson_mut_obj_remove_key(sl, "defaultEnabled");
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), sl, "defaultEnabled");
    for (const auto& stem : cleaned) {
        yyjson_mut_arr_add_strncpy(mdoc.get(), arr, stem.data(), stem.size());
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 settings.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return write_json_atomic(target, payload, out_error);
}

std::vector<IdeBuildAction> default_ide_post_build_actions() {
    IdeBuildAction hash_act;
    hash_act.name = "计算产物哈希 (MD5 + SHA-256)";
    hash_act.command = "@hash md5,sha256 \"$(TargetPath)\"";
    hash_act.enabled = true;
    hash_act.ignore_failure = false;
    return {std::move(hash_act)};
}

std::string join_ide_module_dirs(const std::vector<std::string>& dirs) {
    std::string out;
    for (const auto& d : dirs) {
        const std::string t = trim_copy(d);
        if (t.empty()) continue;
        if (!out.empty()) out.push_back(';');
        out += t;
    }
    return out;
}

std::vector<std::string> split_ide_module_dirs(std::string_view raw) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t end = raw.find_first_of(";\r\n", pos);
        if (end == std::string_view::npos) end = raw.size();
        const std::string item = trim_copy(raw.substr(pos, end - pos));
        if (!item.empty() && std::find(out.begin(), out.end(), item) == out.end()) {
            out.push_back(item);
        }
        pos = end + 1;
    }
    return out;
}

std::string normalize_ide_module_pref_key(std::string_view raw) {
    std::string k = trim_copy(raw);
    for (char& ch : k) {
        if (ch == '\\') ch = '/';
#ifdef _WIN32
        else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
#endif
    }
    return k;
}

IdeGeneralSettings load_ide_general_settings(const std::string& path_override_utf8) {
    IdeGeneralSettings out;
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_u8);
    if (!is_regular_file_safe(p)) return out;

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return out;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr doc(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, nullptr), &yyjson_doc_free);
    if (!doc) return out;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return out;

    auto read_bool_v = [](yyjson_val* obj, const char* key, bool& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_bool(v)) dst = yyjson_get_bool(v);
    };
    auto read_int_v = [](yyjson_val* obj, const char* key, int32_t& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_int(v)) dst = static_cast<int32_t>(yyjson_get_sint(v));
        else if (yyjson_is_uint(v)) dst = static_cast<int32_t>(yyjson_get_uint(v));
    };
    auto read_str_v = [](yyjson_val* obj, const char* key, std::string& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_str(v)) {
            dst = trim_copy(std::string_view(yyjson_get_str(v), yyjson_get_len(v)));
        }
    };
    auto read_double_v = [](yyjson_val* obj, const char* key, double& dst) {
        if (yyjson_val* v = yyjson_obj_get(obj, key); yyjson_is_num(v)) {
            const double d = yyjson_get_num(v);
            if (std::isfinite(d)) dst = d;
        }
    };

    if (yyjson_val* ui = yyjson_obj_get(root, "ui"); yyjson_is_obj(ui)) {
        if (yyjson_val* v = yyjson_obj_get(ui, "lightTheme"); yyjson_is_bool(v)) {
            out.light_theme = yyjson_get_bool(v);
            out.light_theme_explicit = true;
        } else if (yyjson_val* tv = yyjson_obj_get(ui, "theme"); yyjson_is_str(tv)) {
            std::string t = trim_copy(std::string_view(yyjson_get_str(tv), yyjson_get_len(tv)));
            for (char& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (t == "light") {
                out.light_theme = true;
                out.light_theme_explicit = true;
            } else if (t == "dark") {
                out.light_theme = false;
                out.light_theme_explicit = true;
            }
        }
        read_bool_v(ui, "onboardingDone", out.onboarding_done);
        read_bool_v(ui, "showSplashScreen", out.show_splash_screen);
        read_bool_v(ui, "showStartWindow", out.show_start_window);
        if (yyjson_val* rta = yyjson_obj_get(ui, "recentTemplates"); yyjson_is_arr(rta)) {
            out.recent_templates.clear();
            size_t idx = 0, max = 0;
            yyjson_val* v = nullptr;
            yyjson_arr_foreach(rta, idx, max, v) {
                if (!yyjson_is_str(v)) continue;
                const char* s = yyjson_get_str(v);
                if (!s || !*s) continue;
                std::string key(s, yyjson_get_len(v));
                if (std::find(out.recent_templates.begin(), out.recent_templates.end(), key) ==
                    out.recent_templates.end()) {
                    out.recent_templates.push_back(std::move(key));
                    if (out.recent_templates.size() >= 8u) break;
                }
            }
        }
        read_bool_v(ui, "dslCollapsed", out.dsl_source_collapsed);
        read_str_v(ui, "toolboxViewMode", out.toolbox_view_mode);
        std::string low = out.toolbox_view_mode;
        for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        out.toolbox_view_mode = (low == "icon") ? "icon" : (low == "tile") ? "tile" : "list";
        read_str_v(ui, "treeIconStyle", out.tree_icon_style);
        {
            std::string tlow = out.tree_icon_style;
            for (char& ch : tlow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            out.tree_icon_style = (tlow == "phosphor") ? "phosphor" : "classic";
        }
        read_double_v(ui, "rightDockWidthShare", out.right_dock_share);
        out.right_dock_share = std::clamp(out.right_dock_share, 0.05, 0.60);
        read_str_v(ui, "windowPlacement", out.window_placement);
        read_str_v(ui, "dockLayout", out.dock_layout);
        {
            int32_t hvm = static_cast<int32_t>(out.hint_view_mode);
            read_int_v(ui, "hintViewMode", hvm);
            out.hint_view_mode = (hvm == 1) ? 1 : 0;
        }
        if (yyjson_val* ht = yyjson_obj_get(ui, "hintTable"); yyjson_is_obj(ht)) {
            auto norm_style = [](std::string s) -> std::string {
                for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (s == "dashed" || s == "dotted" || s == "dashdot") return s;
                return "solid";
            };
            auto norm_color = [](const std::string& in, const std::string& fallback) -> std::string {
                uint8_t r = 0, g = 0, b = 0, a = 255;
                if (!parse_ide_hex_color(in, r, g, b, a)) return fallback;
                return format_ide_hex_color(r, g, b, 255);
            };
            std::string s;
            read_str_v(ht, "lineStyle", s);
            if (!s.empty()) out.hint_table_line_style = norm_style(s);
            read_str_v(ht, "lineColor", s);
            if (!s.empty()) out.hint_table_line_color = norm_color(s, default_ide_hint_table_line_color());
            int32_t lw = out.hint_table_line_width;
            read_int_v(ht, "lineWidth", lw);
            out.hint_table_line_width = std::clamp(lw, 1, 4);
            read_str_v(ht, "fontFamily", out.hint_table_font_family);
            // 旧默认字体（Microsoft YaHei UI）迁移到更宽的新默认字体，用户自定义字体保留
            if (out.hint_table_font_family == "Microsoft YaHei UI") out.hint_table_font_family = default_ide_hint_table_font_family();
            if (out.hint_table_font_family.empty()) out.hint_table_font_family = default_ide_hint_table_font_family();
            int32_t fs = out.hint_table_font_size;
            read_int_v(ht, "fontSize", fs);
            out.hint_table_font_size = std::clamp(fs, 8, 32);
            read_bool_v(ht, "bold", out.hint_table_font_bold);
            if (yyjson_val* arr = yyjson_obj_get(ht, "colors"); yyjson_is_arr(arr)) {
                size_t idx = 0, max = 0;
                yyjson_val* val = nullptr;
                yyjson_arr_foreach(arr, idx, max, val) {
                    if (idx >= static_cast<size_t>(kIdeHintRoleCount)) break;
                    if (!yyjson_is_str(val)) continue;
                    const std::string hex(yyjson_get_str(val), yyjson_get_len(val));
                    out.hint_table_colors[idx] = norm_color(hex, out.hint_table_colors[idx]);
                }
            }
        }
    }

    // 旧版默认配色迁移：整组仍等于首版默认值时换为新默认（备注改绿等），用户自定义过则保留
    {
        static const char* kLegacyColors[kIdeHintRoleCount] = {
            "#9AA4B2", "#5A9BF5", "#6FD08C", "#D69A3C", "#C586FF", "#8B939E", "#4EC5D6"};
        bool legacy = true;
        for (size_t i = 0; i < static_cast<size_t>(kIdeHintRoleCount); ++i) {
            if (out.hint_table_colors[i] != kLegacyColors[i]) { legacy = false; break; }
        }
        if (legacy) out.hint_table_colors = default_ide_hint_table_colors();
    }

    if (yyjson_val* comp = yyjson_obj_get(root, "compiler"); yyjson_is_obj(comp)) {
        int32_t ep = static_cast<int32_t>(out.entry_preference);
        read_int_v(comp, "entryPreference", ep);
        // 兼容历史旧版 0 -> 1（窗口优先），严格对齐 easycl --entry-preference（1 = 窗口优先，2 = 子程序优先）
        out.entry_preference = (ep == 2) ? 2u : 1u;
        read_str_v(comp, "targetArch", out.target_arch);
        {
            std::string low = out.target_arch;
            for (char& ch : low) {
                if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            if (low == "x64") out.target_arch = "x64";
            else if (low == "linux-x64" || low == "linux_x64" || low == "linux64" || low == "linux")
                out.target_arch = "linux-x64";
            else if (low == "android-x64" || low == "android-arm64" || low == "android-armv7a") out.target_arch = low;
            else out.target_arch = "x86";
        }
        read_bool_v(comp, "saveBackup", out.save_backup);
        read_bool_v(comp, "saveAuthorInfo", out.save_author_info);
        read_bool_v(comp, "askWriteDeps", out.ask_write_deps);
        read_bool_v(comp, "saveBeforeBuild", out.save_before_build);
        read_bool_v(comp, "autoClearOutputOnDebug", out.auto_clear_output_on_debug);
        read_str_v(comp, "debugOutputFile", out.debug_output_file);
        bool bounds_check = !out.fast_array_access;
        read_bool_v(comp, "boundsCheck", bounds_check);
        out.fast_array_access = !bounds_check;
        read_bool_v(comp, "dllStackCheck", out.dll_stack_check);
        read_bool_v(comp, "checkByRef", out.check_byref);
        read_bool_v(comp, "checkDeadLoop", out.check_dead_loop);
        if (yyjson_val* v = yyjson_obj_get(comp, "noiseLevel"); yyjson_is_int(v) || yyjson_is_uint(v)) {
            const int32_t nl = yyjson_is_int(v) ? static_cast<int32_t>(yyjson_get_sint(v))
                                                : static_cast<int32_t>(yyjson_get_uint(v));
            out.noise_level = std::clamp(nl, 0, 10);
        }
        read_int_v(comp, "manifestMode", out.manifest_mode);
        out.manifest_mode = std::clamp(out.manifest_mode, 0, 2);
        read_str_v(comp, "manifestPath", out.custom_manifest_path);
        read_bool_v(comp, "runBuildActionsOnDebug", out.run_build_actions_on_debug);
        auto read_build_actions = [&](const char* key, std::vector<IdeBuildAction>& dst) {
            yyjson_val* arr = yyjson_obj_get(comp, key);
            if (!yyjson_is_arr(arr)) return;
            out.build_actions_explicit = true;
            dst.clear();
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(arr, idx, max_n, item) {
                IdeBuildAction act;
                if (yyjson_is_str(item)) {
                    act.command = trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
                } else if (yyjson_is_obj(item)) {
                    read_str_v(item, "name", act.name);
                    read_str_v(item, "command", act.command);
                    read_bool_v(item, "enabled", act.enabled);
                    read_bool_v(item, "ignoreFailure", act.ignore_failure);
                } else {
                    continue;
                }
                if (!act.command.empty()) dst.push_back(std::move(act));
            }
        };
        read_build_actions("preBuildActions", out.pre_build_actions);
        read_build_actions("postBuildActions", out.post_build_actions);
    }
    if (yyjson_val* paths = yyjson_obj_get(root, "paths"); yyjson_is_obj(paths)) {
        read_str_v(paths, "outputDir", out.default_output_dir);
        read_str_v(paths, "lastOpenDir", out.last_open_dir);
        read_str_v(paths, "lastSaveDir", out.last_save_dir);
        if (yyjson_val* dirs = yyjson_obj_get(paths, "moduleDirs"); yyjson_is_arr(dirs)) {
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(dirs, idx, max_n, item) {
                if (!yyjson_is_str(item)) continue;
                const std::string val = trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
                if (!val.empty() && std::find(out.module_dirs.begin(), out.module_dirs.end(), val) == out.module_dirs.end()) {
                    out.module_dirs.push_back(val);
                }
            }
        }
    }
    if (yyjson_val* des = yyjson_obj_get(root, "designer"); yyjson_is_obj(des)) {
        read_bool_v(des, "showGrid", out.show_design_grid);
        read_int_v(des, "gridWidth", out.grid_width);
        read_int_v(des, "gridHeight", out.grid_height);
        read_bool_v(des, "snapToGrid", out.snap_to_grid);
        read_bool_v(des, "nonVisualTray", out.nonvisual_component_tray);
        out.grid_width = std::clamp(out.grid_width, 2, 64);
        out.grid_height = std::clamp(out.grid_height, 2, 64);
    }
    if (yyjson_val* ed = yyjson_obj_get(root, "editor"); yyjson_is_obj(ed)) {
        read_int_v(ed, "autoSaveMinutes", out.auto_save_minutes);
        read_int_v(ed, "undoMemoryKb", out.undo_memory_kb);
        read_int_v(ed, "imeMode", out.ime_mode);
        read_bool_v(ed, "autoClosePairs", out.auto_close_pairs);
        read_bool_v(ed, "autoComplete", out.auto_complete);
        read_bool_v(ed, "autoFormat", out.auto_format);
        read_bool_v(ed, "declInsertWithDefaults", out.decl_insert_with_defaults);
        read_bool_v(ed, "autoInferVarType", out.auto_infer_var_type);
        read_bool_v(ed, "smartVarAutoCreateSilent", out.smart_var_auto_create_silent);
        read_bool_v(ed, "precompilePromptNewVar", out.precompile_prompt_new_var);
        read_bool_v(ed, "smartVarPrefixRouting", out.smart_var_prefix_routing);
        read_str_v(ed, "smartVarGlobalPrefixes", out.smart_var_global_prefixes);
        read_str_v(ed, "smartVarAsmPrefixes", out.smart_var_asm_prefixes);
        read_bool_v(ed, "smartVarStripPrefix", out.smart_var_strip_prefix);
        read_bool_v(ed, "autoBackupEnabled", out.auto_backup_enabled);
        read_int_v(ed, "autoBackupKeepCount", out.auto_backup_keep_count);
        read_bool_v(ed, "autoBackupOnBuild", out.auto_backup_on_build);
        read_bool_v(ed, "autoFillParamPlaceholders", out.auto_fill_param_placeholders);
        read_bool_v(ed, "mouseGesturesEnabled", out.mouse_gestures_enabled);
        out.auto_save_minutes = std::clamp(out.auto_save_minutes, 0, 120);
        out.undo_memory_kb = std::clamp(out.undo_memory_kb, 0, 65536);
        out.ime_mode = std::clamp(out.ime_mode, 0, 2);
        out.auto_backup_keep_count = std::clamp(out.auto_backup_keep_count, 1, 100);
    }
    if (yyjson_val* mods = yyjson_obj_get(root, "modules"); yyjson_is_obj(mods)) {
        out.modules_settings_explicit = true;
        auto read_str_list = [](yyjson_val* obj, const char* key, std::vector<std::string>& dst) {
            yyjson_val* arr = yyjson_obj_get(obj, key);
            if (!yyjson_is_arr(arr)) return;
            dst.clear();
            std::vector<std::string> seen;
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(arr, idx, max_n, item) {
                if (!yyjson_is_str(item)) continue;
                const std::string val = trim_copy(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
                if (val.empty()) continue;
                const std::string k = normalize_ide_module_pref_key(val);
                if (std::find(seen.begin(), seen.end(), k) == seen.end()) {
                    seen.push_back(k);
                    dst.push_back(val);
                }
            }
        };
        read_str_list(mods, "autoLoad", out.auto_load_modules);
        read_str_list(mods, "favorites", out.favorite_modules);
        if (yyjson_val* v = yyjson_obj_get(mods, "hideEcom"); yyjson_is_bool(v)) {
            out.hide_ecom_modules = yyjson_get_bool(v);
        }
        if (yyjson_val* v = yyjson_obj_get(mods, "sortByName"); yyjson_is_bool(v)) {
            out.sort_modules_by_name = yyjson_get_bool(v);
        }
        if (yyjson_val* pws = yyjson_obj_get(mods, "passwords"); yyjson_is_obj(pws)) {
            size_t idx = 0, max_n = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(pws, idx, max_n, k, v) {
                if (!yyjson_is_str(k) || !yyjson_is_str(v)) continue;
                const std::string key = normalize_ide_module_pref_key(
                    std::string_view(yyjson_get_str(k), yyjson_get_len(k)));
                const std::string pw(yyjson_get_str(v), yyjson_get_len(v));
                if (!key.empty() && !pw.empty()) {
                    out.saved_module_passwords[key] = pw;
                }
            }
        }
    }
    return out;
}

bool save_ide_general_settings(const IdeGeneralSettings& settings,
                               std::string* out_error,
                               const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    if (path_u8.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }
    const fs::path target = utf8_to_fs_path(path_u8);

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(nullptr, &yyjson_mut_doc_free);
    if (is_regular_file_safe(target)) {
        std::ifstream ifs(target, std::ios::binary);
        if (ifs) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string existing = ss.str();
            if (existing.size() >= 3 &&
                static_cast<unsigned char>(existing[0]) == 0xEF &&
                static_cast<unsigned char>(existing[1]) == 0xBB &&
                static_cast<unsigned char>(existing[2]) == 0xBF) {
                existing.erase(0, 3);
            }
            using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
            constexpr yyjson_read_flag kFlags =
                YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
            DocPtr old_doc(yyjson_read_opts(existing.data(), existing.size(), kFlags, nullptr, nullptr),
                           &yyjson_doc_free);
            if (old_doc && yyjson_is_obj(yyjson_doc_get_root(old_doc.get()))) {
                mdoc.reset(yyjson_doc_mut_copy(old_doc.get(), nullptr));
            }
        }
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        if (!mdoc) {
            if (out_error) *out_error = "初始化 JSON 文档失败";
            return false;
        }
        yyjson_mut_doc_set_root(mdoc.get(), yyjson_mut_obj(mdoc.get()));
    }

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    auto ensure_obj = [&](const char* key) -> yyjson_mut_val* {
        yyjson_mut_val* obj = yyjson_mut_obj_get(root, key);
        if (!yyjson_mut_is_obj(obj)) {
            yyjson_mut_obj_remove_key(root, key);
            obj = yyjson_mut_obj_add_obj(mdoc.get(), root, key);
        }
        return obj;
    };

    yyjson_mut_val* ui = ensure_obj("ui");
    if (settings.light_theme_explicit || settings.light_theme ||
        yyjson_mut_obj_get(ui, "lightTheme") != nullptr) {
        put_or_replace_bool(mdoc.get(), ui, "lightTheme", settings.light_theme);
    }
    put_or_replace_bool(mdoc.get(), ui, "onboardingDone", settings.onboarding_done);
    put_or_replace_bool(mdoc.get(), ui, "showSplashScreen", settings.show_splash_screen);
    put_or_replace_bool(mdoc.get(), ui, "showStartWindow", settings.show_start_window);
    {
        yyjson_mut_obj_remove_key(ui, "recentTemplates");
        yyjson_mut_val* rta = yyjson_mut_obj_add_arr(mdoc.get(), ui, "recentTemplates");
        if (rta) {
            size_t kept = 0;
            for (const std::string& key : settings.recent_templates) {
                if (key.empty()) continue;
                yyjson_mut_arr_add_strcpy(mdoc.get(), rta, key.c_str());
                if (++kept >= 8u) break;
            }
        }
    }
    put_or_replace_bool(mdoc.get(), ui, "dslCollapsed", settings.dsl_source_collapsed);
    put_or_replace_str(mdoc.get(), ui, "toolboxViewMode", settings.toolbox_view_mode == "icon" ? "icon"
                                                       : settings.toolbox_view_mode == "tile" ? "tile" : "list");
    put_or_replace_str(mdoc.get(), ui, "treeIconStyle",
                       settings.tree_icon_style == "phosphor" ? "phosphor" : "classic");
    put_or_replace_real(mdoc.get(), ui, "rightDockWidthShare", std::clamp(settings.right_dock_share, 0.05, 0.60));
    put_or_replace_str(mdoc.get(), ui, "windowPlacement", settings.window_placement.c_str());
    put_or_replace_str(mdoc.get(), ui, "dockLayout", settings.dock_layout.c_str());
    put_or_replace_int(mdoc.get(), ui, "hintViewMode", settings.hint_view_mode == 1 ? 1 : 0);
    {
        yyjson_mut_val* ht = yyjson_mut_obj_get(ui, "hintTable");
        if (!yyjson_mut_is_obj(ht)) {
            yyjson_mut_obj_remove_key(ui, "hintTable");
            ht = yyjson_mut_obj_add_obj(mdoc.get(), ui, "hintTable");
        }
        const std::string style = (settings.hint_table_line_style == "dashed" ||
                                   settings.hint_table_line_style == "dotted" ||
                                   settings.hint_table_line_style == "dashdot")
                                      ? settings.hint_table_line_style
                                      : std::string("solid");
        put_or_replace_str(mdoc.get(), ht, "lineStyle", style);
        put_or_replace_str(mdoc.get(), ht, "lineColor", settings.hint_table_line_color);
        put_or_replace_int(mdoc.get(), ht, "lineWidth", std::clamp<int32_t>(settings.hint_table_line_width, 1, 4));
        put_or_replace_str(mdoc.get(), ht, "fontFamily",
                           settings.hint_table_font_family.empty() ? std::string(default_ide_hint_table_font_family())
                                                                    : settings.hint_table_font_family);
        put_or_replace_int(mdoc.get(), ht, "fontSize", std::clamp<int32_t>(settings.hint_table_font_size, 8, 32));
        put_or_replace_bool(mdoc.get(), ht, "bold", settings.hint_table_font_bold);
        yyjson_mut_val* arr = yyjson_mut_arr(mdoc.get());
        const auto defaults = default_ide_hint_table_colors();
        for (int32_t i = 0; i < kIdeHintRoleCount; ++i) {
            const std::string& c = settings.hint_table_colors[static_cast<size_t>(i)];
            yyjson_mut_arr_add_str(mdoc.get(), arr, c.empty() ? defaults[static_cast<size_t>(i)].c_str() : c.c_str());
        }
        yyjson_mut_obj_remove_key(ht, "colors");
        yyjson_mut_obj_add_val(mdoc.get(), ht, "colors", arr);
    }

    yyjson_mut_val* comp = ensure_obj("compiler");
    put_or_replace_int(mdoc.get(), comp, "entryPreference", settings.entry_preference == 2u ? 2 : 1);
    {
        std::string low = settings.target_arch;
        for (char& ch : low) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        const char* norm_arch = (low == "android-x64" || low == "android-arm64" || low == "android-armv7a") ? low.c_str()
                              : (low == "x64") ? "x64"
                              : (low == "linux-x64" || low == "linux_x64" || low == "linux64" || low == "linux")
                                    ? "linux-x64"
                                    : "x86";
        put_or_replace_str(mdoc.get(), comp, "targetArch", norm_arch);
    }
    put_or_replace_bool(mdoc.get(), comp, "saveBackup", settings.save_backup);
    put_or_replace_bool(mdoc.get(), comp, "saveAuthorInfo", settings.save_author_info);
    put_or_replace_bool(mdoc.get(), comp, "askWriteDeps", settings.ask_write_deps);
    put_or_replace_bool(mdoc.get(), comp, "saveBeforeBuild", settings.save_before_build);
    put_or_replace_bool(mdoc.get(), comp, "autoClearOutputOnDebug", settings.auto_clear_output_on_debug);
    put_or_replace_str(mdoc.get(), comp, "debugOutputFile", trim_copy(settings.debug_output_file));
    put_or_replace_bool(mdoc.get(), comp, "boundsCheck", !settings.fast_array_access);
    put_or_replace_bool(mdoc.get(), comp, "dllStackCheck", settings.dll_stack_check);
    put_or_replace_bool(mdoc.get(), comp, "checkByRef", settings.check_byref);
    put_or_replace_bool(mdoc.get(), comp, "checkDeadLoop", settings.check_dead_loop);
    if (settings.noise_level >= 0) {
        put_or_replace_int(mdoc.get(), comp, "noiseLevel", std::clamp(settings.noise_level, 0, 10));
    }
    put_or_replace_int(mdoc.get(), comp, "manifestMode", std::clamp(settings.manifest_mode, 0, 2));
    put_or_replace_str(mdoc.get(), comp, "manifestPath", trim_copy(settings.custom_manifest_path));
    put_or_replace_bool(mdoc.get(), comp, "runBuildActionsOnDebug", settings.run_build_actions_on_debug);
    auto write_build_actions = [&](const char* key, const std::vector<IdeBuildAction>& list) {
        yyjson_mut_obj_remove_key(comp, key);
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), comp, key);
        for (const auto& act : list) {
            const std::string cmd = trim_copy(act.command);
            if (cmd.empty()) continue;
            yyjson_mut_val* obj = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            const std::string nm = trim_copy(act.name);
            yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "name", nm.data(), nm.size());
            yyjson_mut_obj_add_strncpy(mdoc.get(), obj, "command", cmd.data(), cmd.size());
            yyjson_mut_obj_add_bool(mdoc.get(), obj, "enabled", act.enabled);
            yyjson_mut_obj_add_bool(mdoc.get(), obj, "ignoreFailure", act.ignore_failure);
        }
    };
    if (settings.build_actions_explicit || !settings.pre_build_actions.empty() ||
        yyjson_mut_obj_get(comp, "preBuildActions") != nullptr) {
        write_build_actions("preBuildActions", settings.pre_build_actions);
    }
    if (settings.build_actions_explicit || !settings.post_build_actions.empty() ||
        yyjson_mut_obj_get(comp, "postBuildActions") != nullptr) {
        write_build_actions("postBuildActions", settings.post_build_actions);
    }

    yyjson_mut_val* paths = ensure_obj("paths");
    put_or_replace_str(mdoc.get(), paths, "outputDir", trim_copy(settings.default_output_dir));
    if (!settings.last_open_dir.empty()) {
        put_or_replace_str(mdoc.get(), paths, "lastOpenDir", trim_copy(settings.last_open_dir));
    }
    if (!settings.last_save_dir.empty()) {
        put_or_replace_str(mdoc.get(), paths, "lastSaveDir", trim_copy(settings.last_save_dir));
    }
    if (!settings.module_dirs.empty() || settings.module_dirs_explicit) {
        yyjson_mut_obj_remove_key(paths, "moduleDirs");
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), paths, "moduleDirs");
        for (const auto& raw_dir : settings.module_dirs) {
            const std::string clean = trim_copy(raw_dir);
            if (!clean.empty()) {
                yyjson_mut_arr_add_strcpy(mdoc.get(), arr, clean.c_str());
            }
        }
    }

    yyjson_mut_val* des = ensure_obj("designer");
    put_or_replace_bool(mdoc.get(), des, "showGrid", settings.show_design_grid);
    put_or_replace_int(mdoc.get(), des, "gridWidth", std::clamp(settings.grid_width, 2, 64));
    put_or_replace_int(mdoc.get(), des, "gridHeight", std::clamp(settings.grid_height, 2, 64));
    put_or_replace_bool(mdoc.get(), des, "snapToGrid", settings.snap_to_grid);
    put_or_replace_bool(mdoc.get(), des, "nonVisualTray", settings.nonvisual_component_tray);

    yyjson_mut_val* ed = ensure_obj("editor");
    put_or_replace_int(mdoc.get(), ed, "autoSaveMinutes", std::clamp(settings.auto_save_minutes, 0, 120));
    put_or_replace_int(mdoc.get(), ed, "undoMemoryKb", std::clamp(settings.undo_memory_kb, 0, 65536));
    put_or_replace_int(mdoc.get(), ed, "imeMode", std::clamp(settings.ime_mode, 0, 2));
    put_or_replace_bool(mdoc.get(), ed, "autoClosePairs", settings.auto_close_pairs);
    put_or_replace_bool(mdoc.get(), ed, "autoComplete", settings.auto_complete);
    put_or_replace_bool(mdoc.get(), ed, "autoFormat", settings.auto_format);
    put_or_replace_bool(mdoc.get(), ed, "declInsertWithDefaults", settings.decl_insert_with_defaults);
    put_or_replace_bool(mdoc.get(), ed, "autoInferVarType", settings.auto_infer_var_type);
    put_or_replace_bool(mdoc.get(), ed, "smartVarAutoCreateSilent", settings.smart_var_auto_create_silent);
    put_or_replace_bool(mdoc.get(), ed, "precompilePromptNewVar", settings.precompile_prompt_new_var);
    put_or_replace_bool(mdoc.get(), ed, "smartVarPrefixRouting", settings.smart_var_prefix_routing);
    put_or_replace_str(mdoc.get(), ed, "smartVarGlobalPrefixes", trim_copy(settings.smart_var_global_prefixes));
    put_or_replace_str(mdoc.get(), ed, "smartVarAsmPrefixes", trim_copy(settings.smart_var_asm_prefixes));
    put_or_replace_bool(mdoc.get(), ed, "smartVarStripPrefix", settings.smart_var_strip_prefix);
    put_or_replace_bool(mdoc.get(), ed, "autoBackupEnabled", settings.auto_backup_enabled);
    put_or_replace_int(mdoc.get(), ed, "autoBackupKeepCount", std::clamp(settings.auto_backup_keep_count, 1, 100));
    put_or_replace_bool(mdoc.get(), ed, "autoBackupOnBuild", settings.auto_backup_on_build);
    put_or_replace_bool(mdoc.get(), ed, "autoFillParamPlaceholders", settings.auto_fill_param_placeholders);
    put_or_replace_bool(mdoc.get(), ed, "mouseGesturesEnabled", settings.mouse_gestures_enabled);

    if (settings.modules_settings_explicit ||
        !settings.auto_load_modules.empty() ||
        !settings.favorite_modules.empty() ||
        !settings.saved_module_passwords.empty() ||
        settings.hide_ecom_modules ||
        settings.sort_modules_by_name ||
        yyjson_mut_obj_get(root, "modules") != nullptr) {
        yyjson_mut_val* mods = ensure_obj("modules");
        auto write_str_list = [&](const char* key, const std::vector<std::string>& src) {
            yyjson_mut_obj_remove_key(mods, key);
            yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), mods, key);
            std::vector<std::string> seen;
            for (const auto& item : src) {
                const std::string clean = trim_copy(item);
                if (clean.empty()) continue;
                const std::string k = normalize_ide_module_pref_key(clean);
                if (std::find(seen.begin(), seen.end(), k) == seen.end()) {
                    seen.push_back(k);
                    yyjson_mut_arr_add_strcpy(mdoc.get(), arr, clean.c_str());
                }
            }
        };
        write_str_list("autoLoad", settings.auto_load_modules);
        write_str_list("favorites", settings.favorite_modules);
        put_or_replace_bool(mdoc.get(), mods, "hideEcom", settings.hide_ecom_modules);
        put_or_replace_bool(mdoc.get(), mods, "sortByName", settings.sort_modules_by_name);
        yyjson_mut_obj_remove_key(mods, "passwords");
        yyjson_mut_val* pws = yyjson_mut_obj_add_obj(mdoc.get(), mods, "passwords");
        std::vector<std::pair<std::string, std::string>> sorted_pws(
            settings.saved_module_passwords.begin(), settings.saved_module_passwords.end());
        std::sort(sorted_pws.begin(), sorted_pws.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [k, v] : sorted_pws) {
            const std::string nk = normalize_ide_module_pref_key(k);
            if (!nk.empty() && !v.empty()) {
                yyjson_mut_obj_add_strcpy(mdoc.get(), pws, nk.c_str(), v.c_str());
            }
        }
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 settings.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return write_json_atomic(target, payload, out_error);
}

bool resolve_startup_light_theme(const IdeGeneralSettings& general,
                                 const IdeEditorSettings& editor,
                                 bool cli_start_light) noexcept {
    if (cli_start_light) return true;
    if (const auto* prof = editor.active_profile()) {
        return prof->base == "classic_light";
    }
    if (general.light_theme_explicit) return general.light_theme;
    if (editor.color_scheme == "classic_light") return true;
    return general.light_theme;
}

namespace {

std::string recent_file_dedup_key(std::string_view raw) {
    std::string k = trim_copy(raw);
#ifdef _WIN32
    for (char& ch : k) {
        if (ch == '/') ch = '\\';
        else ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
#endif
    return k;
}

std::vector<std::string> dedup_recent_files(const std::vector<std::string>& files) {
    std::vector<std::string> out;
    std::vector<std::string> seen_keys;
    out.reserve(files.size());
    seen_keys.reserve(files.size());
    for (const auto& f : files) {
        const std::string trimmed = trim_copy(f);
        if (trimmed.empty()) continue;
        const std::string key = recent_file_dedup_key(trimmed);
        if (std::find(seen_keys.begin(), seen_keys.end(), key) != seen_keys.end()) continue;
        seen_keys.push_back(key);
        out.push_back(trimmed);
    }
    return out;
}

} // namespace

std::vector<std::string> load_ide_recent_files(const std::string& path_override_utf8) {
    std::vector<std::string> raw_list;
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_u8);
    if (!is_regular_file_safe(p)) return raw_list;

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return raw_list;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr doc(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, nullptr), &yyjson_doc_free);
    if (!doc) return raw_list;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return raw_list;

    yyjson_val* ui = yyjson_obj_get(root, "ui");
    if (!yyjson_is_obj(ui)) return raw_list;
    yyjson_val* arr = yyjson_obj_get(ui, "recentFiles");
    if (!yyjson_is_arr(arr)) return raw_list;

    size_t idx = 0, max = 0;
    yyjson_val* val = nullptr;
    yyjson_arr_foreach(arr, idx, max, val) {
        if (!yyjson_is_str(val)) continue;
        raw_list.emplace_back(yyjson_get_str(val), yyjson_get_len(val));
    }
    return dedup_recent_files(raw_list);
}

bool save_ide_recent_files(const std::vector<std::string>& files,
                           std::string* out_error,
                           const std::string& path_override_utf8) {
    const std::string path_u8 = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    if (path_u8.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }
    const fs::path target = utf8_to_fs_path(path_u8);
    const std::vector<std::string> cleaned = dedup_recent_files(files);

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(nullptr, &yyjson_mut_doc_free);
    if (is_regular_file_safe(target)) {
        std::ifstream ifs(target, std::ios::binary);
        if (ifs) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string existing = ss.str();
            if (existing.size() >= 3 &&
                static_cast<unsigned char>(existing[0]) == 0xEF &&
                static_cast<unsigned char>(existing[1]) == 0xBB &&
                static_cast<unsigned char>(existing[2]) == 0xBF) {
                existing.erase(0, 3);
            }
            using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
            constexpr yyjson_read_flag kFlags =
                YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
            DocPtr old_doc(yyjson_read_opts(existing.data(), existing.size(), kFlags, nullptr, nullptr),
                           &yyjson_doc_free);
            if (old_doc && yyjson_is_obj(yyjson_doc_get_root(old_doc.get()))) {
                mdoc.reset(yyjson_doc_mut_copy(old_doc.get(), nullptr));
            }
        }
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        if (!mdoc) {
            if (out_error) *out_error = "初始化 JSON 文档失败";
            return false;
        }
        yyjson_mut_doc_set_root(mdoc.get(), yyjson_mut_obj(mdoc.get()));
    }

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* ui = yyjson_mut_obj_get(root, "ui");
    if (!yyjson_mut_is_obj(ui)) {
        yyjson_mut_obj_remove_key(root, "ui");
        ui = yyjson_mut_obj_add_obj(mdoc.get(), root, "ui");
    }
    yyjson_mut_obj_remove_key(ui, "recentFiles");
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), ui, "recentFiles");
    for (const auto& entry : cleaned) {
        yyjson_mut_arr_add_strncpy(mdoc.get(), arr, entry.data(), entry.size());
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 settings.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return write_json_atomic(target, payload, out_error);
}

std::vector<std::string> record_ide_recent_file(const std::string& file_path_utf8,
                                                size_t max_entries,
                                                const std::string& path_override_utf8) {
    std::vector<std::string> list = load_ide_recent_files(path_override_utf8);
    const std::string trimmed = trim_copy(file_path_utf8);
    if (!trimmed.empty()) {
        const std::string key = recent_file_dedup_key(trimmed);
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const std::string& existing) {
                                      return recent_file_dedup_key(existing) == key;
                                  }),
                   list.end());
        list.insert(list.begin(), trimmed);
    }
    if (list.size() > max_entries) {
        list.resize(max_entries);
    }
    (void)save_ide_recent_files(list, nullptr, path_override_utf8);
    return list;
}

void record_ide_recent_template(IdeGeneralSettings& settings,
                                std::string_view template_key,
                                size_t max_entries) {
    const std::string key = trim_copy(template_key);
    if (key.empty()) return;
    auto& list = settings.recent_templates;
    list.erase(std::remove(list.begin(), list.end(), key), list.end());
    list.insert(list.begin(), key);
    if (list.size() > max_entries) {
        list.resize(max_entries);
    }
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
    if (!is_regular_file_safe(p)) return out;

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return out;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    DocPtr doc(yyjson_read(raw.data(), raw.size(), 0), &yyjson_doc_free);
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
        e.sha256 = lower_ascii_copy(std::string_view(yyjson_get_str(key), yyjson_get_len(key)));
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

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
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
        const std::string hash = lower_ascii_copy(e.sha256.empty() ? k : e.sha256);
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

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 lib_meta_cache.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return write_json_atomic(utf8_to_fs_path(path_u8), payload, out_error);
}

namespace {

bool contains_header_control_chars(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c < 0x20u || c == 0x7Fu) return true;
    }
    return false;
}

std::string normalize_ai_protocol_str(std::string_view raw) {
    std::string p = lower_ascii_copy(trim_copy(raw));
    if (p == "responses") return "openai_responses";
    if (p == "anthropic" || p == "openai_responses") return p;
    return "openai_compat";
}

IdeAiMcpServerConfig sanitize_ai_mcp_server(IdeAiMcpServerConfig srv) {
    srv.id = normalize_ai_mcp_server_id(srv.id);
    srv.command = trim_copy(srv.command);
    srv.cwd = trim_copy(srv.cwd);
    if (srv.timeout_ms <= 0) srv.timeout_ms = 30000;
    srv.timeout_ms = std::clamp(srv.timeout_ms, 5000, 180000);
    std::map<std::string, std::string> clean_env;
    for (const auto& [k, v] : srv.env) {
        const std::string tk = trim_copy(k);
        if (tk.empty() || tk.find('=') != std::string::npos || contains_header_control_chars(tk)) continue;
        clean_env[tk] = v;
    }
    srv.env = std::move(clean_env);
    return srv;
}

bool read_mcp_servers_from_obj(yyjson_val* map_obj,
                               std::vector<IdeAiMcpServerConfig>& out_servers,
                               std::string* out_error) {
    if (!yyjson_is_obj(map_obj)) {
        if (out_error) *out_error = "mcpServers 必须是 JSON 对象（以服务名称为键）。";
        return false;
    }
    std::vector<IdeAiMcpServerConfig> parsed;
    std::unordered_map<std::string, size_t> seen_idx;
    size_t idx = 0, max = 0;
    yyjson_val* k = nullptr;
    yyjson_val* v = nullptr;
    yyjson_obj_foreach(map_obj, idx, max, k, v) {
        if (!yyjson_is_str(k)) continue;
        const std::string raw_id(yyjson_get_str(k), yyjson_get_len(k));
        if (!yyjson_is_obj(v)) {
            if (out_error) *out_error = "MCP 服务「" + raw_id + "」的配置项必须是对象。";
            return false;
        }
        IdeAiMcpServerConfig srv;
        srv.id = normalize_ai_mcp_server_id(raw_id);
        if (srv.id.empty()) {
            if (out_error) *out_error = "MCP 服务名「" + raw_id + "」无效（请使用字母、数字、下划线或短横线）。";
            return false;
        }
        read_str(v, "command", srv.command);
        srv.command = trim_copy(srv.command);
        if (srv.command.empty()) {
            if (out_error) *out_error = "MCP 服务「" + srv.id + "」缺少必填字段 command。";
            return false;
        }
        if (yyjson_val* args_v = yyjson_obj_get(v, "args"); args_v) {
            if (!yyjson_is_arr(args_v)) {
                if (out_error) *out_error = "MCP 服务「" + srv.id + "」的 args 必须是字符串数组。";
                return false;
            }
            size_t ai = 0, am = 0;
            yyjson_val* aitem = nullptr;
            yyjson_arr_foreach(args_v, ai, am, aitem) {
                if (yyjson_is_str(aitem)) {
                    srv.args.emplace_back(yyjson_get_str(aitem), yyjson_get_len(aitem));
                }
            }
        }
        if (yyjson_val* env_v = yyjson_obj_get(v, "env"); env_v) {
            if (!yyjson_is_obj(env_v)) {
                if (out_error) *out_error = "MCP 服务「" + srv.id + "」的 env 必须是字符串键值对象。";
                return false;
            }
            size_t ei = 0, em = 0;
            yyjson_val* ek = nullptr;
            yyjson_val* ev = nullptr;
            yyjson_obj_foreach(env_v, ei, em, ek, ev) {
                if (!yyjson_is_str(ek)) continue;
                const std::string key(yyjson_get_str(ek), yyjson_get_len(ek));
                if (yyjson_is_str(ev)) {
                    srv.env[key] = std::string(yyjson_get_str(ev), yyjson_get_len(ev));
                } else if (yyjson_is_int(ev)) {
                    srv.env[key] = std::to_string(yyjson_get_sint(ev));
                } else if (yyjson_is_bool(ev)) {
                    srv.env[key] = yyjson_get_bool(ev) ? "true" : "false";
                }
            }
        }
        read_str(v, "cwd", srv.cwd);
        bool enabled_val = true;
        if (yyjson_val* en_v = yyjson_obj_get(v, "enabled"); en_v && yyjson_is_bool(en_v)) {
            enabled_val = yyjson_get_bool(en_v);
        } else if (yyjson_val* dis_v = yyjson_obj_get(v, "disabled"); dis_v && yyjson_is_bool(dis_v)) {
            enabled_val = !yyjson_get_bool(dis_v);
        }
        srv.enabled = enabled_val;
        int t_ms = srv.timeout_ms;
        read_int(v, "timeoutMs", t_ms);
        srv.timeout_ms = t_ms;

        srv = sanitize_ai_mcp_server(std::move(srv));
        if (auto it = seen_idx.find(srv.id); it != seen_idx.end()) {
            parsed[it->second] = std::move(srv);
        } else {
            seen_idx.emplace(srv.id, parsed.size());
            parsed.push_back(std::move(srv));
        }
    }
    out_servers = std::move(parsed);
    return true;
}

void write_mcp_servers_to_mut_obj(yyjson_mut_doc* doc,
                                  yyjson_mut_val* parent,
                                  const char* key_name,
                                  const std::vector<IdeAiMcpServerConfig>& servers) {
    yyjson_mut_obj_remove_key(parent, key_name);
    yyjson_mut_val* map_obj = yyjson_mut_obj_add_obj(doc, parent, key_name);
    for (const auto& raw_srv : servers) {
        const IdeAiMcpServerConfig srv = sanitize_ai_mcp_server(raw_srv);
        if (srv.id.empty() || srv.command.empty()) continue;
        yyjson_mut_val* skey = yyjson_mut_strncpy(doc, srv.id.data(), srv.id.size());
        yyjson_mut_val* item = yyjson_mut_obj(doc);
        yyjson_mut_obj_add(map_obj, skey, item);
        put_or_replace_str(doc, item, "command", srv.command);
        yyjson_mut_val* args_arr = yyjson_mut_obj_add_arr(doc, item, "args");
        for (const auto& a : srv.args) {
            yyjson_mut_arr_add_strncpy(doc, args_arr, a.data(), a.size());
        }
        if (!srv.env.empty()) {
            yyjson_mut_val* env_obj = yyjson_mut_obj_add_obj(doc, item, "env");
            for (const auto& [ek, ev] : srv.env) {
                yyjson_mut_val* ekey = yyjson_mut_strncpy(doc, ek.data(), ek.size());
                yyjson_mut_val* eval = yyjson_mut_strncpy(doc, ev.data(), ev.size());
                yyjson_mut_obj_add(env_obj, ekey, eval);
            }
        }
        if (!srv.cwd.empty()) {
            put_or_replace_str(doc, item, "cwd", srv.cwd);
        }
        if (!srv.enabled) {
            put_or_replace_bool(doc, item, "enabled", false);
        }
        if (srv.timeout_ms != 30000) {
            put_or_replace_int(doc, item, "timeoutMs", srv.timeout_ms);
        }
    }
}

std::string normalize_ai_reasoning_effort_str(std::string_view raw) {
    const std::string p = lower_ascii_copy(trim_copy(raw));
    if (p == "off" || p == "none" || p == "disabled") return "off";
    if (p == "low" || p == "minimal") return "low";
    if (p == "medium" || p == "med") return "medium";
    if (p == "high") return "high";
    if (p == "xhigh" || p == "max") return "xhigh";
    return "auto";
}

IdeAiModelProfile sanitize_ai_profile(IdeAiModelProfile p) {
    p.id = trim_copy(p.id);
    p.name = trim_copy(p.name);
    p.protocol = normalize_ai_protocol_str(p.protocol);
    p.base_url = trim_copy(p.base_url);
    p.api_key = trim_copy(p.api_key);
    if (contains_header_control_chars(p.api_key)) p.api_key.clear();
    p.model = trim_copy(p.model);
    p.context_window = (p.context_window <= 0) ? 128000 : std::clamp(p.context_window, 4096, 2000000);
    p.max_tokens = (p.max_tokens <= 0) ? 8192 : std::clamp(p.max_tokens, 16, 65536);
    p.reasoning_effort = normalize_ai_reasoning_effort_str(p.reasoning_effort);
    return p;
}

IdeAiSettings sanitize_ai_settings(IdeAiSettings s) {
    s.protocol = normalize_ai_protocol_str(s.protocol);
    s.base_url = trim_copy(s.base_url);
    s.api_key = trim_copy(s.api_key);
    if (contains_header_control_chars(s.api_key)) s.api_key.clear();
    s.model = trim_copy(s.model);
    s.reasoning_effort = normalize_ai_reasoning_effort_str(s.reasoning_effort);
    s.max_turns = std::clamp(s.max_turns, 1, 1000);
    if (!std::isfinite(s.temperature)) {
        s.temperature = 0.2;
    } else {
        s.temperature = std::clamp(s.temperature, 0.0, 2.0);
    }
    s.active_profile_id = trim_copy(s.active_profile_id);

    std::unordered_map<std::string, bool> used_ids;
    int next_seq = 1;
    auto alloc_id = [&]() -> std::string {
        for (;;) {
            std::string cand = "profile_" + std::to_string(next_seq++);
            if (used_ids.find(cand) == used_ids.end()) return cand;
        }
    };
    for (auto& p : s.profiles) {
        p = sanitize_ai_profile(std::move(p));
        if (p.id.empty() || used_ids.find(p.id) != used_ids.end()) {
            p.id = alloc_id();
        }
        used_ids.emplace(p.id, true);
        if (p.name.empty()) {
            p.name = !p.model.empty() ? p.model : p.id;
        }
    }

    if (s.profiles.empty()) {
        IdeAiModelProfile def;
        def.id = "default";
        def.name = !s.model.empty() ? s.model : "默认配置";
        def.protocol = s.protocol;
        def.base_url = s.base_url;
        def.api_key = s.api_key;
        def.model = s.model;
        def.context_window = 128000;
        def.max_tokens = 8192;
        def.reasoning_effort = s.reasoning_effort;
        def.supports_vision = false;
        def.allow_insecure_http = s.allow_insecure_http;
        s.profiles.push_back(std::move(def));
        s.active_profile_id = "default";
    }

    std::vector<IdeAiMcpServerConfig> clean_mcp;
    std::unordered_map<std::string, size_t> seen_mcp;
    for (auto& srv : s.mcp_servers) {
        IdeAiMcpServerConfig c = sanitize_ai_mcp_server(std::move(srv));
        if (c.id.empty() || c.command.empty()) continue;
        if (auto it = seen_mcp.find(c.id); it != seen_mcp.end()) {
            clean_mcp[it->second] = std::move(c);
        } else {
            seen_mcp.emplace(c.id, clean_mcp.size());
            clean_mcp.push_back(std::move(c));
        }
    }
    s.mcp_servers = std::move(clean_mcp);

    sync_ai_settings_active_fields(s);
    return s;
}

} // namespace

std::string normalize_ai_mcp_server_id(std::string_view raw) {
    const std::string t = trim_copy(raw);
    std::string out;
    out.reserve(t.size());
    for (unsigned char c : t) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-') {
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == ' ' || c == '.' || c == '/' || c == ':') {
            if (!out.empty() && out.back() != '_') out.push_back('_');
        }
    }
    while (!out.empty() && (out.back() == '_' || out.back() == '-')) out.pop_back();
    while (!out.empty() && (out.front() == '_' || out.front() == '-')) out.erase(out.begin());
    if (out.size() > 32) out.resize(32);
    return out;
}

bool parse_ai_mcp_servers_json(std::string_view json_utf8,
                               std::vector<IdeAiMcpServerConfig>& out_servers,
                               std::string* out_error) {
    out_servers.clear();
    std::string raw(json_utf8);
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }
    const std::string trimmed = trim_copy(raw);
    if (trimmed.empty()) return true;

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    yyjson_read_err rerr{};
    DocPtr doc(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, &rerr), &yyjson_doc_free);
    if (!doc) {
        if (out_error) {
            *out_error = std::string("MCP 配置 JSON 语法错误：") +
                         (rerr.msg ? rerr.msg : "无法解析");
        }
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) {
        if (out_error) *out_error = "MCP 配置根节点必须是 JSON 对象（例如 {\"mcpServers\": {...}}）。";
        return false;
    }
    yyjson_val* map_obj = yyjson_obj_get(root, "mcpServers");
    if (!map_obj) map_obj = yyjson_obj_get(root, "servers");
    if (!map_obj) map_obj = root;
    return read_mcp_servers_from_obj(map_obj, out_servers, out_error);
}

std::string format_ai_mcp_servers_json(const std::vector<IdeAiMcpServerConfig>& servers) {
    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return "{\n  \"mcpServers\": {}\n}\n";
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    write_mcp_servers_to_mut_obj(mdoc.get(), root, "mcpServers", servers);
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) return "{\n  \"mcpServers\": {}\n}\n";
    std::string out(raw, len);
    std::free(raw);
    if (out.empty() || out.back() != '\n') out.push_back('\n');
    return out;
}

std::vector<IdeAiMcpServerConfig> load_effective_ai_mcp_servers(
    const IdeAiSettings& settings,
    std::string_view project_dir_utf8) {
    std::vector<IdeAiMcpServerConfig> merged;
    std::unordered_map<std::string, size_t> by_id;
    auto merge_list = [&](const std::vector<IdeAiMcpServerConfig>& list) {
        for (const auto& item : list) {
            IdeAiMcpServerConfig c = sanitize_ai_mcp_server(item);
            if (c.id.empty() || c.command.empty()) continue;
            if (auto it = by_id.find(c.id); it != by_id.end()) {
                merged[it->second] = std::move(c);
            } else {
                by_id.emplace(c.id, merged.size());
                merged.push_back(std::move(c));
            }
        }
    };
    merge_list(settings.mcp_servers);

    const std::string pdir = trim_copy(project_dir_utf8);
    if (!pdir.empty()) {
        const fs::path base = utf8_to_fs_path(pdir);
        const fs::path candidates[2] = {
            base / ".easylens" / "mcp.json",
            base / "mcp.json",
        };
        for (const auto& cand : candidates) {
            if (!is_regular_file_safe(cand)) continue;
            std::ifstream ifs(cand, std::ios::binary);
            if (!ifs) continue;
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::vector<IdeAiMcpServerConfig> local_list;
            if (parse_ai_mcp_servers_json(ss.str(), local_list, nullptr)) {
                merge_list(local_list);
            }
        }
    }
    return merged;
}

const IdeAiModelProfile* active_ai_profile(const IdeAiSettings& settings) noexcept {
    if (settings.profiles.empty()) return nullptr;
    if (!settings.active_profile_id.empty()) {
        for (const auto& p : settings.profiles) {
            if (p.id == settings.active_profile_id) return &p;
        }
    }
    return &settings.profiles.front();
}

void sync_ai_settings_active_fields(IdeAiSettings& settings) {
    const IdeAiModelProfile* active = active_ai_profile(settings);
    if (!active) return;
    settings.active_profile_id = active->id;
    settings.protocol = active->protocol;
    settings.base_url = active->base_url;
    settings.api_key = active->api_key;
    settings.model = active->model;
    settings.reasoning_effort = active->reasoning_effort;
    settings.allow_insecure_http = active->allow_insecure_http;
}

bool switch_active_ai_profile(IdeAiSettings& settings, std::string_view id_or_name) {
    const std::string want = trim_copy(id_or_name);
    if (want.empty() || settings.profiles.empty()) return false;
    const IdeAiModelProfile* found = nullptr;
    for (const auto& p : settings.profiles) {
        if (p.id == want) {
            found = &p;
            break;
        }
    }
    if (!found) {
        for (const auto& p : settings.profiles) {
            if (p.name == want) {
                found = &p;
                break;
            }
        }
    }
    if (!found) return false;
    settings.active_profile_id = found->id;
    sync_ai_settings_active_fields(settings);
    return true;
}

IdeAiSettings load_ide_ai_settings(const std::string& path_override_utf8) {
    IdeAiSettings out;
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_str);
    if (!is_regular_file_safe(p)) return sanitize_ai_settings(out);

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return sanitize_ai_settings(out);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr doc(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, nullptr), &yyjson_doc_free);
    if (!doc) return sanitize_ai_settings(out);
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return sanitize_ai_settings(out);

    if (yyjson_val* ai = yyjson_obj_get(root, "ai"); yyjson_is_obj(ai)) {
        read_str(ai, "protocol", out.protocol);
        read_str(ai, "baseUrl", out.base_url);
        read_str(ai, "apiKey", out.api_key);
        read_str(ai, "model", out.model);
        read_str(ai, "reasoningEffort", out.reasoning_effort);
        int max_turns = out.max_turns;
        read_int(ai, "maxTurns", max_turns);
        out.max_turns = max_turns;
        if (yyjson_val* tv = yyjson_obj_get(ai, "temperature"); yyjson_is_num(tv)) {
            out.temperature = yyjson_get_num(tv);
        }
        read_bool(ai, "autoCheck", out.auto_check);
        read_bool(ai, "allowInsecureHttp", out.allow_insecure_http);
        read_str(ai, "activeProfileId", out.active_profile_id);

        if (yyjson_val* arr = yyjson_obj_get(ai, "profiles"); yyjson_is_arr(arr)) {
            size_t idx = 0, max = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(arr, idx, max, item) {
                if (!yyjson_is_obj(item)) continue;
                IdeAiModelProfile prof;
                read_str(item, "id", prof.id);
                read_str(item, "name", prof.name);
                read_str(item, "protocol", prof.protocol);
                read_str(item, "baseUrl", prof.base_url);
                read_str(item, "apiKey", prof.api_key);
                read_str(item, "model", prof.model);
                int ctx_win = prof.context_window;
                read_int(item, "contextWindow", ctx_win);
                prof.context_window = ctx_win;
                int max_tok = prof.max_tokens;
                read_int(item, "maxTokens", max_tok);
                prof.max_tokens = max_tok;
                read_str(item, "reasoningEffort", prof.reasoning_effort);
                read_bool(item, "supportsVision", prof.supports_vision);
                read_bool(item, "allowInsecureHttp", prof.allow_insecure_http);
                out.profiles.push_back(std::move(prof));
            }
        }
        if (yyjson_val* mcps = yyjson_obj_get(ai, "mcpServers"); yyjson_is_obj(mcps)) {
            std::vector<IdeAiMcpServerConfig> loaded_mcps;
            if (read_mcp_servers_from_obj(mcps, loaded_mcps, nullptr)) {
                out.mcp_servers = std::move(loaded_mcps);
            }
        }
    }
    return sanitize_ai_settings(out);
}

bool save_ide_ai_settings(const IdeAiSettings& raw_settings,
                          std::string* out_error,
                          const std::string& path_override_utf8) {
    if (contains_header_control_chars(trim_copy(raw_settings.api_key))) {
        if (out_error) *out_error = "API Key 包含非法换行或控制字符，禁止保存。";
        return false;
    }
    for (const auto& p : raw_settings.profiles) {
        if (contains_header_control_chars(trim_copy(p.api_key))) {
            if (out_error) *out_error = "模型预设「" + (p.name.empty() ? p.id : p.name) + "」的 API Key 包含非法换行或控制字符，禁止保存。";
            return false;
        }
    }
    const IdeAiSettings s = sanitize_ai_settings(raw_settings);
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path target = utf8_to_fs_path(path_str);
    if (target.empty()) {
        if (out_error) *out_error = "配置文件路径为空";
        return false;
    }

    using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;
    MutDocPtr mdoc(nullptr, &yyjson_mut_doc_free);
    if (is_regular_file_safe(target)) {
        std::ifstream ifs(target, std::ios::binary);
        if (ifs) {
            std::ostringstream ss;
            ss << ifs.rdbuf();
            std::string existing = ss.str();
            if (existing.size() >= 3 &&
                static_cast<unsigned char>(existing[0]) == 0xEF &&
                static_cast<unsigned char>(existing[1]) == 0xBB &&
                static_cast<unsigned char>(existing[2]) == 0xBF) {
                existing.erase(0, 3);
            }
            using DocPtr = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
            constexpr yyjson_read_flag kFlags =
                YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
            DocPtr old_doc(yyjson_read_opts(existing.data(), existing.size(), kFlags, nullptr, nullptr),
                           &yyjson_doc_free);
            if (old_doc && yyjson_is_obj(yyjson_doc_get_root(old_doc.get()))) {
                mdoc.reset(yyjson_doc_mut_copy(old_doc.get(), nullptr));
            }
        }
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        if (!mdoc) {
            if (out_error) *out_error = "初始化 JSON 文档失败";
            return false;
        }
        yyjson_mut_doc_set_root(mdoc.get(), yyjson_mut_obj(mdoc.get()));
    }

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* ai = yyjson_mut_obj_get(root, "ai");
    if (!yyjson_mut_is_obj(ai)) {
        yyjson_mut_obj_remove_key(root, "ai");
        ai = yyjson_mut_obj_add_obj(mdoc.get(), root, "ai");
    }
    put_or_replace_str(mdoc.get(), ai, "protocol", s.protocol);
    put_or_replace_str(mdoc.get(), ai, "baseUrl", s.base_url);
    put_or_replace_str(mdoc.get(), ai, "apiKey", s.api_key);
    put_or_replace_str(mdoc.get(), ai, "model", s.model);
    if (s.reasoning_effort != "auto") {
        put_or_replace_str(mdoc.get(), ai, "reasoningEffort", s.reasoning_effort);
    } else {
        yyjson_mut_obj_remove_key(ai, "reasoningEffort");
    }
    put_or_replace_int(mdoc.get(), ai, "maxTurns", s.max_turns);
    yyjson_mut_obj_remove_key(ai, "temperature");
    yyjson_mut_obj_add_real(mdoc.get(), ai, "temperature", s.temperature);
    put_or_replace_bool(mdoc.get(), ai, "autoCheck", s.auto_check);
    put_or_replace_bool(mdoc.get(), ai, "allowInsecureHttp", s.allow_insecure_http);
    put_or_replace_str(mdoc.get(), ai, "activeProfileId", s.active_profile_id);

    yyjson_mut_obj_remove_key(ai, "profiles");
    yyjson_mut_val* profs_arr = yyjson_mut_obj_add_arr(mdoc.get(), ai, "profiles");
    for (const auto& p : s.profiles) {
        yyjson_mut_val* item = yyjson_mut_arr_add_obj(mdoc.get(), profs_arr);
        put_or_replace_str(mdoc.get(), item, "id", p.id);
        put_or_replace_str(mdoc.get(), item, "name", p.name);
        put_or_replace_str(mdoc.get(), item, "protocol", p.protocol);
        put_or_replace_str(mdoc.get(), item, "baseUrl", p.base_url);
        put_or_replace_str(mdoc.get(), item, "apiKey", p.api_key);
        put_or_replace_str(mdoc.get(), item, "model", p.model);
        put_or_replace_int(mdoc.get(), item, "contextWindow", p.context_window);
        put_or_replace_int(mdoc.get(), item, "maxTokens", p.max_tokens);
        if (p.reasoning_effort != "auto") {
            put_or_replace_str(mdoc.get(), item, "reasoningEffort", p.reasoning_effort);
        }
        put_or_replace_bool(mdoc.get(), item, "supportsVision", p.supports_vision);
        if (p.allow_insecure_http) {
            put_or_replace_bool(mdoc.get(), item, "allowInsecureHttp", true);
        }
    }
    if (!s.mcp_servers.empty()) {
        write_mcp_servers_to_mut_obj(mdoc.get(), ai, "mcpServers", s.mcp_servers);
    } else {
        yyjson_mut_obj_remove_key(ai, "mcpServers");
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = "序列化 settings.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return write_json_atomic(target, payload, out_error);
}

std::string resolve_effective_ai_api_key(const IdeAiSettings& settings) {
    const std::string flat_k = trim_copy(settings.api_key);
    if (contains_header_control_chars(flat_k)) return {};
    const IdeAiModelProfile* active = active_ai_profile(settings);
    const std::string prof_k = active ? trim_copy(active->api_key) : std::string{};
    if (contains_header_control_chars(prof_k)) return {};
    if (!flat_k.empty()) return flat_k;
    if (!prof_k.empty()) return prof_k;

    auto clean_env = [](const char* name) -> std::string {
        std::string k = trim_copy(get_env_utf8(name));
        if (k.empty() || contains_header_control_chars(k)) return {};
        return k;
    };
    if (std::string k = clean_env("EASYCORE_AI_API_KEY"); !k.empty()) return k;
    const std::string proto = !trim_copy(settings.protocol).empty()
        ? lower_ascii_copy(trim_copy(settings.protocol))
        : (active ? lower_ascii_copy(trim_copy(active->protocol)) : std::string{});
    const bool is_anthropic = proto == "anthropic";
    if (is_anthropic) {
        if (std::string k = clean_env("ANTHROPIC_API_KEY"); !k.empty()) return k;
        if (std::string k = clean_env("OPENAI_API_KEY"); !k.empty()) return k;
    } else {
        if (std::string k = clean_env("OPENAI_API_KEY"); !k.empty()) return k;
        if (std::string k = clean_env("ANTHROPIC_API_KEY"); !k.empty()) return k;
    }
    return {};
}

} // namespace easycore_ide::core
