#include "ide_core/ide_settings_internal.hpp"

#include "ide_core/ide_project_store.hpp"
#include "platform/ec_platform_cpp.h"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <unordered_map>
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

namespace fs = std::filesystem;

namespace settings_detail {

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

std::string lower_ascii_copy(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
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

void put_or_replace_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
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

DocPtr read_json_doc_allow_comments(const fs::path& p) {
    if (!is_regular_file_safe(p)) return DocPtr(nullptr, &yyjson_doc_free);
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return DocPtr(nullptr, &yyjson_doc_free);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string raw = ss.str();
    if (raw.size() >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }
    constexpr yyjson_read_flag kFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    return DocPtr(yyjson_read_opts(raw.data(), raw.size(), kFlags, nullptr, nullptr), &yyjson_doc_free);
}

MutDocPtr load_or_create_settings_mut_doc(const fs::path& target, std::string* out_error) {
    MutDocPtr mdoc(nullptr, &yyjson_mut_doc_free);
    if (DocPtr old_doc = read_json_doc_allow_comments(target);
        old_doc && yyjson_is_obj(yyjson_doc_get_root(old_doc.get()))) {
        mdoc.reset(yyjson_doc_mut_copy(old_doc.get(), nullptr));
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        if (!mdoc) {
            if (out_error) *out_error = "初始化 JSON 文档失败";
            return MutDocPtr(nullptr, &yyjson_mut_doc_free);
        }
        yyjson_mut_doc_set_root(mdoc.get(), yyjson_mut_obj(mdoc.get()));
    }
    return mdoc;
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

bool write_mut_doc_atomic(yyjson_mut_doc* mdoc,
                          const fs::path& target,
                          const char* serialize_err_msg,
                          std::string* out_error) {
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc, YYJSON_WRITE_PRETTY_TWO_SPACES, nullptr, &len, nullptr);
    if (!raw) {
        if (out_error) *out_error = serialize_err_msg ? serialize_err_msg : "序列化 settings.json 失败";
        return false;
    }
    std::string payload(raw, len);
    std::free(raw);
    if (payload.empty() || payload.back() != '\n') payload.push_back('\n');
    return write_json_atomic(target, payload, out_error);
}

} // namespace settings_detail

namespace {

fs::path platform_user_config_dir() {
#ifdef _WIN32
    if (const std::string app_data = settings_detail::get_env_utf8("APPDATA"); !app_data.empty())
        return utf8_to_fs_path(app_data) / "easy-core";
    if (const std::string prof = settings_detail::get_env_utf8("USERPROFILE"); !prof.empty())
        return utf8_to_fs_path(prof) / ".config" / "easy-core";
    return fs::path("easy-core");
#elif defined(__APPLE__)
    if (const std::string home = settings_detail::get_env_utf8("HOME"); !home.empty())
        return utf8_to_fs_path(home) / "Library" / "Application Support" / "easy-core";
    return fs::path(".easy-core");
#else
    if (const std::string xdg = settings_detail::get_env_utf8("XDG_CONFIG_HOME"); !xdg.empty())
        return utf8_to_fs_path(xdg) / "easy-core";
    if (const std::string home = settings_detail::get_env_utf8("HOME"); !home.empty())
        return utf8_to_fs_path(home) / ".config" / "easy-core";
    return fs::path(".easy-core");
#endif
}

void sanitize_hex_field(std::string& f) {
    f = settings_detail::trim_copy(f);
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
    bg.path = settings_detail::trim_copy(bg.path);
    bg.opacity = std::clamp(bg.opacity, 0, 100);
    bg.mode = std::clamp(bg.mode, 0, 3);
}

IdeEditorSettings sanitize_editor_settings(IdeEditorSettings s) {
    s.font_family = settings_detail::trim_copy(s.font_family);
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
    s.color_scheme = settings_detail::trim_copy(s.color_scheme);
    std::unordered_map<std::string, bool> names;
    std::erase_if(s.profiles, [&](IdeCodeProfile& p) {
        p.name = settings_detail::trim_copy(p.name);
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

void read_color_scheme_obj(yyjson_val* obj, IdeCodeColorScheme& cs) {
    if (!yyjson_is_obj(obj)) return;
    for (const auto& field : kIdeCodeColorFields) settings_detail::read_str(obj, field.key, cs.*field.member);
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
    settings_detail::read_str(obj, "path", bg.path);
    settings_detail::read_int(obj, "opacity", bg.opacity);
    settings_detail::read_int(obj, "mode", bg.mode);
}

void write_backdrop(yyjson_mut_doc* doc, yyjson_mut_val* parent, const char* key,
                    const IdeCodeBackdrop& bg) {
    yyjson_mut_obj_remove_key(parent, key);
    if (bg.path.empty() && bg.mode == 0 && bg.opacity == IdeCodeBackdrop{}.opacity) return;
    auto* obj = yyjson_mut_obj_add_obj(doc, parent, key);
    settings_detail::put_or_replace_str(doc, obj, "path", bg.path);
    settings_detail::put_or_replace_int(doc, obj, "opacity", bg.opacity);
    settings_detail::put_or_replace_int(doc, obj, "mode", bg.mode);
}

int hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

IdeCodeColorScheme base_syntax_colors(std::string_view scheme_id, bool light_theme) {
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
    if (const std::string exe_dir = settings_detail::get_exe_dir_utf8(); !exe_dir.empty()) {
        const fs::path d = utf8_to_fs_path(exe_dir);
        for (const fs::path& r : {d, d.has_parent_path() ? d.parent_path() : fs::path{}}) {
            if (!r.empty() && settings_detail::exists_safe(r / "portable"))
                return fs_path_to_utf8((r / "config" / "settings.json").lexically_normal());
        }
    }

    // 1) 显式配置环境变量：OPENEASY_CONFIG > EASYCORE_CONFIG
    for (const char* env_var : {"OPENEASY_CONFIG", "EASYCORE_CONFIG"}) {
        if (const std::string env_cfg = settings_detail::trim_copy(settings_detail::get_env_utf8(env_var));
            !env_cfg.empty()) {
            const bool ends_sep = env_cfg.back() == '\\' || env_cfg.back() == '/';
            const fs::path p = utf8_to_fs_path(env_cfg);
            if (ends_sep || settings_detail::is_dir_safe(p))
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
    if (const std::string exe_dir = settings_detail::get_exe_dir_utf8(); !exe_dir.empty()) {
        const fs::path d = utf8_to_fs_path(exe_dir);
        push_unique(d);
        if (d.has_parent_path()) {
            push_unique(d.parent_path());
            if (d.parent_path().has_parent_path()) push_unique(d.parent_path().parent_path());
        }
    }
    for (const char* env_var : {"OPENEASY_HOME", "EASYCORE_HOME"}) {
        if (const std::string env_home = settings_detail::trim_copy(settings_detail::get_env_utf8(env_var));
            !env_home.empty())
            push_unique(utf8_to_fs_path(env_home));
    }

    for (const auto& r : roots) {
        const fs::path c = r / "config" / "settings.json";
        if (settings_detail::is_regular_file_safe(c)) return fs_path_to_utf8(c.lexically_normal());
    }
    for (const auto& r : roots) {
        if (settings_detail::is_dir_safe(r / "config") || settings_detail::exists_safe(r / "portable"))
            return fs_path_to_utf8((r / "config" / "settings.json").lexically_normal());
    }
    return fs_path_to_utf8((platform_user_config_dir() / "settings.json").lexically_normal());
}

IdeEditorSettings load_ide_editor_settings(const std::string& path_override_utf8) {
    IdeEditorSettings out;
    const std::string path_str = path_override_utf8.empty() ? resolve_ide_settings_path() : path_override_utf8;
    const fs::path p = utf8_to_fs_path(path_str);
    auto doc = settings_detail::read_json_doc_allow_comments(p);
    if (!doc) return sanitize_editor_settings(out);

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return sanitize_editor_settings(out);

    if (yyjson_val* ed = yyjson_obj_get(root, "editor"); yyjson_is_obj(ed)) {
        settings_detail::read_str(ed, "fontFamily", out.font_family);
        settings_detail::read_int(ed, "fontSize", out.font_size);
        settings_detail::read_int(ed, "fontWeight", out.font_weight);
        settings_detail::read_bool(ed, "fontItalic", out.font_italic);
        settings_detail::read_int(ed, "statementLead", out.statement_lead);
        settings_detail::read_int(ed, "codeHeaderPosition", out.code_header_position);
        settings_detail::read_int(ed, "paramExpandStyle", out.param_expand_style);
        settings_detail::read_int(ed, "hoverTipStyle", out.hover_tip_style);
        settings_detail::read_bool(ed, "autoSignatureHelp", out.auto_signature_help);
        settings_detail::read_bool(ed, "dottedBranchLines", out.dotted_branch_lines);
        settings_detail::read_bool(ed, "showBlockLines", out.show_block_lines);
        settings_detail::read_bool(ed, "showArgumentLines", out.show_argument_lines);
        // 旧版 showArgumentNames 曾同时控制未展开语句行尾药丸且默认 false；
        // 对齐原版易语言（默认展开显示 ※参数名：）后改用 showExpandedArgNames 持久化，
        // 老配置无该键时自动平滑升级为默认 true。
        settings_detail::read_bool(ed, "showExpandedArgNames", out.show_argument_names);
        settings_detail::read_bool(ed, "showLineNumbers", out.show_line_numbers);
        settings_detail::read_bool(ed, "showCodeGrid", out.show_code_grid);
        settings_detail::read_bool(ed, "scrollBeyondLastLine", out.scroll_beyond_last_line);
        settings_detail::read_str(ed, "colorScheme", out.color_scheme);
        read_color_scheme_obj(yyjson_obj_get(ed, "colorsDark"), out.custom_colors_dark);
        read_color_scheme_obj(yyjson_obj_get(ed, "colorsLight"), out.custom_colors_light);
        read_backdrop(yyjson_obj_get(ed, "backdropDark"), out.backdrop_dark);
        read_backdrop(yyjson_obj_get(ed, "backdropLight"), out.backdrop_light);
        size_t i, count;
        yyjson_val* item;
        yyjson_arr_foreach(yyjson_obj_get(ed, "colorProfiles"), i, count, item) {
            if (!yyjson_is_obj(item)) continue;
            auto& prof = out.profiles.emplace_back();
            settings_detail::read_str(item, "name", prof.name);
            settings_detail::read_str(item, "base", prof.base);
            read_color_scheme_obj(yyjson_obj_get(item, "colors"), prof.colors);
            read_backdrop(yyjson_obj_get(item, "backdrop"), prof.backdrop);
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

    // 若已有 settings.json，保留其中的 paths / compiler / designer / ui 等节点，仅更新 "editor"
    auto mdoc = settings_detail::load_or_create_settings_mut_doc(target, out_error);
    if (!mdoc) return false;

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    yyjson_mut_val* ed = yyjson_mut_obj_get(root, "editor");
    if (!yyjson_mut_is_obj(ed)) {
        yyjson_mut_obj_remove_key(root, "editor");
        ed = yyjson_mut_obj_add_obj(mdoc.get(), root, "editor");
    }
    settings_detail::put_or_replace_str(mdoc.get(), ed, "fontFamily", s.font_family);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "fontSize", s.font_size);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "fontWeight", s.font_weight);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "fontItalic", s.font_italic);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "statementLead", s.statement_lead);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "codeHeaderPosition", s.code_header_position);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "paramExpandStyle", s.param_expand_style);
    settings_detail::put_or_replace_int(mdoc.get(), ed, "hoverTipStyle", s.hover_tip_style);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "autoSignatureHelp", s.auto_signature_help);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "dottedBranchLines", s.dotted_branch_lines);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "showBlockLines", s.show_block_lines);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "showArgumentLines", s.show_argument_lines);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "showExpandedArgNames", s.show_argument_names);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "showLineNumbers", s.show_line_numbers);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "showCodeGrid", s.show_code_grid);
    settings_detail::put_or_replace_bool(mdoc.get(), ed, "scrollBeyondLastLine", s.scroll_beyond_last_line);
    if (!s.color_scheme.empty()) {
        settings_detail::put_or_replace_str(mdoc.get(), ed, "colorScheme", s.color_scheme);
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
            settings_detail::put_or_replace_str(mdoc.get(), item, "name", p.name);
            settings_detail::put_or_replace_str(mdoc.get(), item, "base", p.base);
            write_color_scheme_obj(mdoc.get(), item, "colors", p.colors);
            write_backdrop(mdoc.get(), item, "backdrop", p.backdrop);
        }
    }

    return settings_detail::write_mut_doc_atomic(mdoc.get(), target, "序列化 settings.json 失败", out_error);
}

} // namespace easycore_ide::core
