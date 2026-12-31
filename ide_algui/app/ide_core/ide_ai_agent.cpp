#include "ide_core/ide_ai_agent.hpp"

#include "easy_lang/ui_dsl.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "eobjparse/universal_events.hpp"
#include "eobjparse/universal_layout.hpp"
#include "platform/ec_platform_cpp.h"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

using DocPtr    = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;

std::string trim_copy(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return true;
    const std::string h = lower_ascii(haystack);
    const std::string n = lower_ascii(needle);
    return h.find(n) != std::string::npos;
}

bool is_safe_leaf_utf8(std::string_view name) noexcept {
    if (name.empty() || name == "." || name == "..") return false;
    for (unsigned char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c < 0x20u) return false;
    }
    return true;
}

std::string get_exe_dir_utf8() { return ec::platform::executable_dir(); }

bool read_file_utf8_capped(const fs::path& p, size_t max_bytes, std::string& out) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || ec) return false;
    const auto sz = fs::file_size(p, ec);
    if (ec || sz > max_bytes) return false;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB &&
        static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

void parse_skill_frontmatter(std::string_view content, std::string& out_name, std::string& out_desc) {
    size_t pos = 0;
    auto next_line = [&](std::string_view& line) -> bool {
        if (pos >= content.size()) return false;
        size_t nl = content.find('\n', pos);
        if (nl == std::string_view::npos) nl = content.size();
        line = content.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = (nl < content.size()) ? (nl + 1) : nl;
        return true;
    };
    std::string_view first;
    if (!next_line(first) || trim_copy(first) != "---") return;
    std::string_view line;
    while (next_line(line)) {
        if (trim_copy(line) == "---") break;
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        const std::string key = lower_ascii(trim_copy(line.substr(0, colon)));
        std::string val = trim_copy(line.substr(colon + 1));
        if (val.size() >= 2 &&
            ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
            val = val.substr(1, val.size() - 2);
        }
        if (key == "name" && !val.empty()) out_name = val;
        else if (key == "description" && !val.empty()) out_desc = val;
    }
}

void scan_skills_dir(const fs::path& skills_dir,
                     const std::string& source_label,
                     std::map<std::string, AiSkillEntry>& by_name) {
    std::error_code ec;
    if (!fs::is_directory(skills_dir, ec) || ec) return;
    for (fs::directory_iterator it(skills_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code iec;
        if (it->is_symlink(iec) || iec) continue;
        if (!it->is_directory(iec) || iec) continue;
        const std::string dir_name = fs_path_to_utf8(it->path().filename());
        if (!is_safe_leaf_utf8(dir_name)) continue;
        const fs::path md = it->path() / "SKILL.md";
        std::string text;
        if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
        AiSkillEntry entry;
        entry.name = dir_name;
        parse_skill_frontmatter(text, entry.name, entry.description);
        if (!is_safe_leaf_utf8(entry.name)) entry.name = dir_name;
        entry.source = source_label;
        entry.path_utf8 = fs_path_to_utf8(md.lexically_normal());
        if (const auto prev = by_name.find(entry.name); prev != by_name.end() && !prev->second.library_stem.empty()) {
            entry.library_stem = prev->second.library_stem;
        }
        by_name[entry.name] = std::move(entry);
    }
}

void scan_library_skills_dir(const fs::path& libs_dir,
                             std::map<std::string, AiSkillEntry>& by_name) {
    std::error_code ec;
    if (!fs::is_directory(libs_dir, ec) || ec) return;
    for (fs::directory_iterator it(libs_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code iec;
        if (it->is_symlink(iec) || iec) continue;
        if (!it->is_directory(iec) || iec) continue;
        const std::string stem = fs_path_to_utf8(it->path().filename());
        if (!is_safe_leaf_utf8(stem)) continue;
        const fs::path md = it->path() / "SKILL.md";
        std::string text;
        if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
        AiSkillEntry entry;
        entry.name = "lib-" + stem;
        parse_skill_frontmatter(text, entry.name, entry.description);
        if (!is_safe_leaf_utf8(entry.name)) entry.name = "lib-" + stem;
        entry.source = "library";
        entry.path_utf8 = fs_path_to_utf8(md.lexically_normal());
        entry.library_stem = stem;
        by_name[entry.name] = std::move(entry);
    }
}

bool is_library_enabled_in_doc(const IdeProjectDoc& doc, std::string_view lib_stem) {
    if (lib_stem.empty()) return false;
    const std::string want = normalize_core_aware_lib_stem(lib_stem);
    for (const auto& l : doc.raw.program.libraries) {
        if (!l.file.empty() && normalize_core_aware_lib_stem(l.file) == want) return true;
        if (!l.name.empty() && lower_ascii(l.name) == want) return true;
    }
    return false;
}

const AiSkillEntry* find_skill_for_library(const AiWorkspaceKnowledge& kb, std::string_view lib_stem) {
    if (lib_stem.empty()) return nullptr;
    const std::string want = normalize_core_aware_lib_stem(lib_stem);
    const std::string want_low = lower_ascii(trim_copy(lib_stem));
    for (const auto& s : kb.skills) {
        if (s.library_stem.empty()) continue;
        if (lower_ascii(s.library_stem) == want_low ||
            normalize_core_aware_lib_stem(s.library_stem) == want) {
            return &s;
        }
    }
    return nullptr;
}

void add_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

std::string dump_mut_doc(yyjson_mut_doc* doc) {
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(doc, 0, nullptr, &len, nullptr);
    if (!raw) return R"({"ok":false,"error":"JSON序列化失败"})";
    std::string out(raw, len);
    std::free(raw);
    return out;
}

std::string make_error_json(std::string_view msg) {
    MutDocPtr d(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* r = yyjson_mut_obj(d.get());
    yyjson_mut_doc_set_root(d.get(), r);
    yyjson_mut_obj_add_bool(d.get(), r, "ok", false);
    add_str(d.get(), r, "error", msg);
    return dump_mut_doc(d.get());
}

std::string get_arg_str(yyjson_val* args, const char* key, std::string_view fallback = {}) {
    if (!args || !yyjson_is_obj(args)) return std::string(fallback);
    yyjson_val* v = yyjson_obj_get(args, key);
    if (v && yyjson_is_str(v)) return std::string(yyjson_get_str(v), yyjson_get_len(v));
    return std::string(fallback);
}

bool has_arg(yyjson_val* args, const char* key) {
    return args && yyjson_is_obj(args) && yyjson_obj_get(args, key) != nullptr;
}

std::optional<int64_t> get_arg_int(yyjson_val* args, const char* key) {
    if (!args || !yyjson_is_obj(args)) return std::nullopt;
    yyjson_val* v = yyjson_obj_get(args, key);
    if (v && yyjson_is_int(v)) return yyjson_get_sint(v);
    if (v && yyjson_is_num(v)) return static_cast<int64_t>(yyjson_get_num(v));
    return std::nullopt;
}

std::optional<bool> get_arg_bool(yyjson_val* args, const char* key) {
    if (!args || !yyjson_is_obj(args)) return std::nullopt;
    yyjson_val* v = yyjson_obj_get(args, key);
    if (v && yyjson_is_bool(v)) return yyjson_get_bool(v);
    return std::nullopt;
}

void run_in_host(const AiHostHooks& hooks, std::function<void()> fn) {
    if (hooks.run_on_ui_thread) {
        hooks.run_on_ui_thread(std::move(fn));
    } else {
        fn();
    }
}

const char* compile_target_name(eobjparse::sections::CompileTarget t) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    switch (t) {
        case CT::WindowsForm:    return "WinForm";
        case CT::WindowsConsole: return "WinConsole";
        case CT::WindowsDll:     return "WinDll";
        case CT::WindowsModule:  return "WinModule";
        case CT::LinuxConsole:   return "LinuxConsole";
        case CT::LinuxModule:      return "LinuxModule";
        case CT::UniversalApp:     return "UniversalApp";
        case CT::AndroidNativeApp: return "AndroidApp";
        case CT::HarmonyNativeApp: return "HarmonyApp";
        default:                   return "Unknown";
    }
}

bool parse_size_t_strict(std::string_view sv, size_t& out) noexcept {
    if (sv.empty()) return false;
    uint64_t val = 0;
    const char* begin = sv.data();
    const char* end = begin + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, val);
    if (ec != std::errc{} || ptr != end) return false;
    if (val > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) return false;
    out = static_cast<size_t>(val);
    return true;
}

bool resolve_form_index(const eobjparse::Project& proj, yyjson_val* args, size_t& out_idx,
                        bool allow_default_zero, std::string& out_err) {
    if (proj.resource.forms.empty()) {
        out_err = "当前工程没有任何窗口或页面。";
        return false;
    }
    yyjson_val* fv = yyjson_obj_get(args, "form");
    if (!fv) fv = yyjson_obj_get(args, "index");
    if (!fv) fv = yyjson_obj_get(args, "name");
    if (!fv) {
        if (allow_default_zero) {
            out_idx = 0;
            return true;
        }
        out_err = "请提供窗口/页面名称或索引（form）。";
        return false;
    }
    if (yyjson_is_int(fv)) {
        const int64_t idx = yyjson_get_sint(fv);
        if (idx < 0 || static_cast<size_t>(idx) >= proj.resource.forms.size()) {
            out_err = "窗口/页面索引越界：" + std::to_string(idx);
            return false;
        }
        out_idx = static_cast<size_t>(idx);
        return true;
    }
    if (yyjson_is_str(fv)) {
        const std::string name = trim_copy(std::string_view(yyjson_get_str(fv), yyjson_get_len(fv)));
        for (size_t i = 0; i < proj.resource.forms.size(); ++i) {
            if (proj.resource.forms[i].name == name) {
                out_idx = i;
                return true;
            }
        }
        // 支持数字字符串索引（无异常解析，防止超长数字抛出 std::out_of_range）
        size_t idx = 0;
        if (parse_size_t_strict(name, idx) && idx < proj.resource.forms.size()) {
            out_idx = idx;
            return true;
        }
        out_err = "未找到名为“" + name + "”的窗口或页面。";
        return false;
    }
    out_err = "参数 form 类型无效（应为名称字符串或整数索引）。";
    return false;
}

bool resolve_assembly_index(const eobjparse::Project& proj, yyjson_val* args, size_t& out_idx,
                            std::string& out_err) {
    if (proj.program.assemblies.empty()) {
        out_err = "当前工程没有任何程序集。";
        return false;
    }
    yyjson_val* av = yyjson_obj_get(args, "assembly");
    if (!av) av = yyjson_obj_get(args, "index");
    if (!av) av = yyjson_obj_get(args, "name");
    if (!av) {
        out_err = "请提供程序集名称或索引（assembly）。";
        return false;
    }
    if (yyjson_is_int(av)) {
        const int64_t idx = yyjson_get_sint(av);
        if (idx < 0 || static_cast<size_t>(idx) >= proj.program.assemblies.size()) {
            out_err = "程序集索引越界：" + std::to_string(idx);
            return false;
        }
        out_idx = static_cast<size_t>(idx);
        return true;
    }
    if (yyjson_is_str(av)) {
        const std::string name = trim_copy(std::string_view(yyjson_get_str(av), yyjson_get_len(av)));
        for (size_t i = 0; i < proj.program.assemblies.size(); ++i) {
            if (proj.program.assemblies[i].name == name) {
                out_idx = i;
                return true;
            }
        }
        // 也允许直接传窗口/页面名以定位其配套窗口程序集
        for (size_t fi = 0; fi < proj.resource.forms.size(); ++fi) {
            if (proj.resource.forms[fi].name == name) {
                const size_t ai = assembly_index_for_form(proj, proj.resource.forms[fi]);
                if (ai != std::string::npos) {
                    out_idx = ai;
                    return true;
                }
            }
        }
        size_t idx = 0;
        if (parse_size_t_strict(name, idx) && idx < proj.program.assemblies.size()) {
            out_idx = idx;
            return true;
        }
        out_err = "未找到名为“" + name + "”的程序集。";
        return false;
    }
    out_err = "参数 assembly 类型无效（应为名称字符串或整数索引）。";
    return false;
}

size_t find_form_matching_asm_name(const eobjparse::Project& proj, std::string_view want) {
    if (want.empty()) return std::string::npos;
    for (size_t fi = 0; fi < proj.resource.forms.size(); ++fi) {
        const auto& fn = proj.resource.forms[fi].name;
        if (fn.empty()) continue;
        const std::string sep = (fn[0] == '_') ? "" : "_";
        if (want == fn ||
            want == ("窗口程序集" + sep + fn) ||
            want == ("页面程序集" + sep + fn) ||
            want == ("窗口程序集_" + fn) ||
            want == ("页面程序集_" + fn)) {
            return fi;
        }
    }
    return std::string::npos;
}

bool validate_universal_layout_json(std::string_view json_text,
                                    const eobjparse::Project& proj,
                                    const std::string& owner_form_name,
                                    std::string& out_err) {
    constexpr yyjson_read_flag kJsoncReadFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    yyjson_read_err rerr{};
    DocPtr doc(yyjson_read_opts(const_cast<char*>(json_text.data()), json_text.size(),
                                kJsoncReadFlags, nullptr, &rerr),
               &yyjson_doc_free);
    if (!doc) {
        out_err = std::string("layout_json 语法错误（字节偏移 ") + std::to_string(rerr.pos) + "）：" +
                  (rerr.msg ? rerr.msg : "无效 JSON");
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) {
        out_err = "layout_json 根节点必须是 JSON 对象。";
        return false;
    }
    yyjson_val* win = yyjson_obj_get(root, "window");
    if (!yyjson_is_obj(win)) {
        out_err = "layout_json 缺少 \"window\" 对象。";
        return false;
    }

    std::vector<std::string> new_initial_pages;
    auto check_initial_page = [&](yyjson_val* obj) {
        if (!yyjson_is_obj(obj)) return;
        if (yyjson_val* ip = yyjson_obj_get(obj, "initialPage"); yyjson_is_str(ip)) {
            std::string t = trim_copy(std::string_view(yyjson_get_str(ip), yyjson_get_len(ip)));
            if (!t.empty()) new_initial_pages.push_back(std::move(t));
        }
        if (yyjson_val* props = yyjson_obj_get(obj, "props"); yyjson_is_obj(props)) {
            if (yyjson_val* ip = yyjson_obj_get(props, "initialPage"); yyjson_is_str(ip)) {
                std::string t = trim_copy(std::string_view(yyjson_get_str(ip), yyjson_get_len(ip)));
                if (!t.empty()) new_initial_pages.push_back(std::move(t));
            }
        }
    };
    check_initial_page(win);

    auto walk = [&](auto&& self, yyjson_val* children, unsigned depth) -> bool {
        if (!children) return true;
        if (depth > 64) {
            out_err = "layout_json 嵌套层数超过上限 64。";
            return false;
        }
        if (!yyjson_is_arr(children)) {
            out_err = "layout_json 中 children 字段必须是数组。";
            return false;
        }
        size_t i = 0, max = 0;
        yyjson_val* node = nullptr;
        yyjson_arr_foreach(children, i, max, node) {
            if (!yyjson_is_obj(node)) {
                out_err = "layout_json 子节点必须是对象。";
                return false;
            }
            yyjson_val* tv = yyjson_obj_get(node, "type");
            if (!yyjson_is_str(tv) || yyjson_get_len(tv) == 0) {
                out_err = "layout_json 子节点缺少非空字符串字段 \"type\"。";
                return false;
            }
            check_initial_page(node);
            if (yyjson_val* sub = yyjson_obj_get(node, "children")) {
                if (!self(self, sub, depth + 1)) return false;
            }
        }
        return true;
    };
    if (!walk(walk, yyjson_obj_get(win, "children"), 0)) return false;

    // 校验 initialPage 不形成页面循环引用
    if (!new_initial_pages.empty()) {
        eobjparse::universal::InitialPages graph;
        auto collect_links = [&](const std::string& form_name, const std::string& text) {
            DocPtr d(yyjson_read(text.data(), text.size(), kJsoncReadFlags), &yyjson_doc_free);
            if (!d) return;
            yyjson_val* w = yyjson_obj_get(yyjson_doc_get_root(d.get()), "window");
            auto visit = [&](auto&& self, yyjson_val* obj, unsigned depth) -> void {
                if (!yyjson_is_obj(obj) || depth > 64) return;
                for (yyjson_val* holder : {obj, yyjson_obj_get(obj, "props")}) {
                    if (yyjson_is_obj(holder)) {
                        if (yyjson_val* ip = yyjson_obj_get(holder, "initialPage"); yyjson_is_str(ip)) {
                            graph.link(form_name, std::string(yyjson_get_str(ip), yyjson_get_len(ip)));
                        }
                    }
                }
                if (yyjson_val* arr = yyjson_obj_get(obj, "children"); yyjson_is_arr(arr)) {
                    size_t i = 0, m = 0;
                    yyjson_val* ch = nullptr;
                    yyjson_arr_foreach(arr, i, m, ch) self(self, ch, depth + 1);
                }
            };
            visit(visit, w, 0);
        };
        for (const auto& f : proj.resource.forms) {
            if (f.name == owner_form_name) continue;
            if (const auto* lc = eobjparse::universal::layout(proj.resource, f)) {
                collect_links(f.name, lc->decodedValue.text);
            }
        }
        for (const auto& target : new_initial_pages) {
            if (const std::string cyc = graph.cycle(owner_form_name, target); !cyc.empty()) {
                out_err = cyc;
                return false;
            }
        }
    }
    return true;
}

void collect_layout_summary(const std::string& json_text,
                            int32_t& out_w,
                            int32_t& out_h,
                            size_t& out_node_count,
                            std::string& out_initial_page) {
    out_node_count = 0;
    out_initial_page.clear();
    constexpr yyjson_read_flag kJsoncReadFlags =
        YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
    DocPtr d(yyjson_read(json_text.data(), json_text.size(), kJsoncReadFlags), &yyjson_doc_free);
    if (!d) return;
    yyjson_val* w = yyjson_obj_get(yyjson_doc_get_root(d.get()), "window");
    if (!yyjson_is_obj(w)) return;
    if (yyjson_val* wv = yyjson_obj_get(w, "width"); yyjson_is_num(wv)) out_w = static_cast<int32_t>(yyjson_get_num(wv));
    if (yyjson_val* hv = yyjson_obj_get(w, "height"); yyjson_is_num(hv)) out_h = static_cast<int32_t>(yyjson_get_num(hv));
    auto visit = [&](auto&& self, yyjson_val* obj, unsigned depth) -> void {
        if (!yyjson_is_obj(obj) || depth > 64) return;
        if (out_initial_page.empty()) {
            for (yyjson_val* holder : {obj, yyjson_obj_get(obj, "props")}) {
                if (yyjson_is_obj(holder)) {
                    if (yyjson_val* ip = yyjson_obj_get(holder, "initialPage"); yyjson_is_str(ip)) {
                        out_initial_page.assign(yyjson_get_str(ip), yyjson_get_len(ip));
                    }
                }
            }
        }
        if (yyjson_val* arr = yyjson_obj_get(obj, "children"); yyjson_is_arr(arr)) {
            size_t i = 0, m = 0;
            yyjson_val* ch = nullptr;
            yyjson_arr_foreach(arr, i, m, ch) {
                ++out_node_count;
                self(self, ch, depth + 1);
            }
        }
    };
    visit(visit, w, 0);
}

bool apply_universal_ui_internal(IdeProjectDoc& doc,
                                 size_t form_idx,
                                 const SdkMetadataIndex& sdk,
                                 const AiHostHooks& hooks,
                                 const std::string& layout_json,
                                 const std::string* style_css,
                                 const char* desc,
                                 std::string& out_err) {
    if (hooks.commit_universal_ui) {
        if (!hooks.commit_universal_ui(form_idx, layout_json, style_css, desc, out_err)) {
            if (out_err.empty()) out_err = "宿主提交全平台界面失败。";
            return false;
        }
        return true;
    }
    auto& form = doc.raw.resource.forms[form_idx];
    auto* lc = eobjparse::universal::layout(doc.raw.resource, form);
    if (!lc) {
        out_err = "未找到全平台布局资源常量。";
        return false;
    }
    lc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
    lc->decodedValue.text = layout_json;
    lc->complete = true;
    if (style_css != nullptr) {
        auto* sc = eobjparse::universal::style(doc.raw.resource, form);
        if (sc) {
            sc->decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            sc->decodedValue.text = *style_css;
            sc->complete = true;
        }
    }
    if (!sync_universal_form(doc.raw, form_idx, sdk)) {
        out_err = "同步全平台组件节点到工程失败（请检查 layout_json 结构）。";
        return false;
    }
    doc.dirty = true;
    return true;
}

struct SubprogramBlock {
    std::string name;
    std::string text;
    int32_t     start_line = 1;
};

bool parse_subprogram_header_name(std::string_view line, std::string& out_name) {
    std::string_view sv = line;
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
    constexpr std::string_view kPrefix = ".子程序";
    if (!sv.starts_with(kPrefix)) return false;
    sv.remove_prefix(kPrefix.size());
    if (sv.empty() || (sv.front() != ' ' && sv.front() != '\t')) return false;
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
    size_t end = sv.find_first_of(",，\t \r\n");
    out_name = trim_copy(end == std::string_view::npos ? sv : sv.substr(0, end));
    return !out_name.empty();
}

void split_assembly_blocks(std::string_view source,
                           std::string& out_header,
                           std::vector<SubprogramBlock>& out_blocks) {
    out_header.clear();
    out_blocks.clear();

    size_t pos = 0;
    int32_t line_no = 1;
    bool in_sub = false;
    while (pos <= source.size()) {
        const size_t nl = source.find('\n', pos);
        const bool has_nl = (nl != std::string_view::npos);
        const size_t end = has_nl ? nl : source.size();
        std::string_view line = source.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        std::string sub_name;
        if (parse_subprogram_header_name(line, sub_name)) {
            in_sub = true;
            SubprogramBlock blk;
            blk.name = std::move(sub_name);
            blk.start_line = line_no;
            blk.text.append(line.data(), line.size());
            blk.text.push_back('\n');
            out_blocks.push_back(std::move(blk));
        } else if (!in_sub) {
            out_header.append(line.data(), line.size());
            out_header.push_back('\n');
        } else {
            out_blocks.back().text.append(line.data(), line.size());
            out_blocks.back().text.push_back('\n');
        }

        if (!has_nl) break;
        pos = nl + 1;
        ++line_no;
    }
    while (!out_header.empty() && out_header.back() == '\n') out_header.pop_back();
    if (!out_header.empty()) out_header.push_back('\n');
}

std::string number_source_lines(std::string_view text, int32_t first_line = 1) {
    std::string out;
    size_t pos = 0;
    int32_t ln = first_line;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        const bool has_nl = (nl != std::string_view::npos);
        if (!has_nl) nl = text.size();
        std::string_view line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        char prefix[24]{};
        std::snprintf(prefix, sizeof(prefix), "L%03d: ", ln);
        out += prefix;
        out.append(line.data(), line.size());
        out.push_back('\n');
        if (!has_nl) break;
        pos = nl + 1;
        ++ln;
    }
    return out;
}

std::string strip_version_header(std::string_view src) {
    std::string out;
    size_t pos = 0;
    bool skipped_version = false;
    while (pos < src.size()) {
        size_t nl = src.find('\n', pos);
        const bool has_nl = (nl != std::string_view::npos);
        if (!has_nl) nl = src.size();
        std::string_view line = src.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const std::string t = trim_copy(line);
        if (!skipped_version && t.starts_with(".版本")) {
            skipped_version = true;
        } else {
            out.append(line.data(), line.size());
            out.push_back('\n');
        }
        if (!has_nl) break;
        pos = nl + 1;
    }
    return out;
}

void append_commit_diagnostics_json(yyjson_mut_doc* doc,
                                    yyjson_mut_val* arr,
                                    const std::vector<CodeCompileDiagnostic>& diags,
                                    int32_t only_kind = -1) {
    for (const auto& d : diags) {
        if (only_kind >= 0 && d.kind != only_kind) continue;
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(doc, arr);
        yyjson_mut_obj_add_int(doc, o, "line", d.line);
        add_str(doc, o, "code", d.code);
        add_str(doc, o, "kind", d.kind == 0 ? "error" : "warning");
        add_str(doc, o, "subprogram", d.sub_name);
        add_str(doc, o, "message", d.message);
    }
}

// 16 项内置工具实现

AiToolExecutionResult tool_get_project_overview(IdeProjectDoc& doc, const SdkMetadataIndex& sdk) {
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);

    const auto& proj = doc.raw;
    const bool is_uni = proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const bool is_e26 = (doc.project_format == ProjectFormat::EzDir) || is_ez_project_path_utf8(doc.path_utf8);
    add_str(m.get(), root, "projectName", proj.userInfo.programName);
    add_str(m.get(), root, "projectFormat", is_e26 ? "e26" : "e");
    add_str(m.get(), root, "path", doc.path_utf8);
    add_str(m.get(), root, "target", compile_target_name(proj.systemInfo.target));
    yyjson_mut_obj_add_bool(m.get(), root, "isUniversal", is_uni);
    add_str(m.get(), root, "charset", proj.Charset() == eobjparse::text::Charset::Utf8 ? "utf-8" : "gbk");
    yyjson_mut_obj_add_bool(m.get(), root, "dirty", doc.dirty);

    yyjson_mut_val* forms_arr = yyjson_mut_obj_add_arr(m.get(), root, "forms");
    for (size_t i = 0; i < proj.resource.forms.size(); ++i) {
        const auto& f = proj.resource.forms[i];
        const auto uinfo = eobjparse::universal::describe(f);
        const bool uni_form = uinfo.id != 0;
        int32_t w = f.units.empty() ? 0 : f.units.front().width;
        int32_t h = f.units.empty() ? 0 : f.units.front().height;
        size_t node_count = f.units.size() > 0 ? f.units.size() - 1 : 0;
        std::string init_page;
        if (uni_form) {
            if (const auto* lc = eobjparse::universal::layout(proj.resource, f)) {
                collect_layout_summary(lc->decodedValue.text, w, h, node_count, init_page);
            }
        }
        const size_t asm_idx = assembly_index_for_form(proj, f);
        yyjson_mut_val* fo = yyjson_mut_arr_add_obj(m.get(), forms_arr);
        yyjson_mut_obj_add_uint(m.get(), fo, "index", i);
        yyjson_mut_obj_add_uint(m.get(), fo, "id", f.id);
        add_str(m.get(), fo, "name", f.name);
        yyjson_mut_obj_add_bool(m.get(), fo, "isUniversal", uni_form);
        yyjson_mut_obj_add_bool(m.get(), fo, "isPage", uinfo.page);
        yyjson_mut_obj_add_int(m.get(), fo, "width", w);
        yyjson_mut_obj_add_int(m.get(), fo, "height", h);
        yyjson_mut_obj_add_uint(m.get(), fo, "controlCount", node_count);
        if (!init_page.empty()) add_str(m.get(), fo, "initialPage", init_page);
        if (asm_idx != std::string::npos) {
            yyjson_mut_obj_add_uint(m.get(), fo, "assemblyIndex", asm_idx);
            add_str(m.get(), fo, "assemblyName", proj.program.assemblies[asm_idx].name);
        }
    }

    const auto visible = compute_program_tree_assembly_visibility(proj);
    yyjson_mut_val* asms_arr = yyjson_mut_obj_add_arr(m.get(), root, "assemblies");
    for (size_t i = 0; i < proj.program.assemblies.size(); ++i) {
        if (i < visible.size() && !visible[i]) continue;
        const auto& a = proj.program.assemblies[i];
        yyjson_mut_val* ao = yyjson_mut_arr_add_obj(m.get(), asms_arr);
        yyjson_mut_obj_add_uint(m.get(), ao, "index", i);
        yyjson_mut_obj_add_uint(m.get(), ao, "id", a.id);
        add_str(m.get(), ao, "name", a.name);
        add_str(m.get(), ao, "kind", a.IsWindow() ? "window" : a.IsClass() ? "class" : "normal");
        yyjson_mut_val* subs = yyjson_mut_obj_add_arr(m.get(), ao, "subprograms");
        for (uint32_t hid : a.members) {
            if (const auto* h = proj.program.FindHandler(hid)) {
                yyjson_mut_arr_add_strncpy(m.get(), subs, h->name.data(), h->name.size());
            }
        }
    }

    size_t const_cnt = 0, pic_cnt = 0, snd_cnt = 0;
    for (const auto& c : proj.resource.constants) {
        if (c.hidden) continue;
        if (c.kind == edk::ids::ResourceKind::Picture) ++pic_cnt;
        else if (c.kind == edk::ids::ResourceKind::Sound) ++snd_cnt;
        else ++const_cnt;
    }
    yyjson_mut_val* counts = yyjson_mut_obj_add_obj(m.get(), root, "counts");
    yyjson_mut_obj_add_uint(m.get(), counts, "globals", proj.program.globals.size());
    yyjson_mut_obj_add_uint(m.get(), counts, "dataTypes", proj.program.dataTypes.size());
    yyjson_mut_obj_add_uint(m.get(), counts, "dllCommands", proj.program.dllCommands.size());
    yyjson_mut_obj_add_uint(m.get(), counts, "constants", const_cnt);
    yyjson_mut_obj_add_uint(m.get(), counts, "pictures", pic_cnt);
    yyjson_mut_obj_add_uint(m.get(), counts, "sounds", snd_cnt);

    yyjson_mut_val* libs_arr = yyjson_mut_obj_add_arr(m.get(), root, "libraries");
    for (size_t i = 0; i < proj.program.libraries.size(); ++i) {
        const auto& l = proj.program.libraries[i];
        yyjson_mut_val* lo = yyjson_mut_arr_add_obj(m.get(), libs_arr);
        yyjson_mut_obj_add_uint(m.get(), lo, "slot", i);
        add_str(m.get(), lo, "file", l.file);
        add_str(m.get(), lo, "name", l.name);
        add_str(m.get(), lo, "guid", l.guid);
        if (const auto* li = sdk.find_library_info(static_cast<uint16_t>(i))) {
            add_str(m.get(), lo, "loadedStem", li->file_stem);
        }
    }

    yyjson_mut_val* mods_arr = yyjson_mut_obj_add_arr(m.get(), root, "modules");
    for (size_t i = 0; i < proj.moduleRecords.modules.size(); ++i) {
        const auto& mr = proj.moduleRecords.modules[i];
        yyjson_mut_val* mo = yyjson_mut_arr_add_obj(m.get(), mods_arr);
        yyjson_mut_obj_add_uint(m.get(), mo, "index", i);
        add_str(m.get(), mo, "name", mr.name);
        add_str(m.get(), mo, "path", mr.path);
        const std::string resolved = resolve_module_reference_path(mr.path, doc.path_utf8);
        if (!resolved.empty()) add_str(m.get(), mo, "resolvedPath", resolved);
    }

    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_read_assembly(IdeProjectDoc& doc, const SdkMetadataIndex& sdk, yyjson_val* args) {
    size_t asm_idx = 0;
    std::string err;
    if (!resolve_assembly_index(doc.raw, args, asm_idx, err)) {
        const std::string want_asm = trim_copy(get_arg_str(args, "assembly"));
        const size_t fi = find_form_matching_asm_name(doc.raw, want_asm);
        if (fi != std::string::npos) {
            const auto& fn = doc.raw.resource.forms[fi].name;
            const std::string canonical =
                (eobjparse::universal::is_page(doc.raw.resource.forms[fi]) ? "页面程序集" : "窗口程序集") +
                std::string((!fn.empty() && fn[0] == '_') ? "" : "_") + fn;
            MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(m.get());
            yyjson_mut_doc_set_root(m.get(), root);
            yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
            add_str(m.get(), root, "assemblyName", canonical);
            add_str(m.get(), root, "source", ".版本 2\n\n.程序集 " + canonical + "\n");
            add_str(m.get(), root, "note", "窗体配套程序集尚未创建，调用 bind_event 或 edit_assembly 会自动绑定创建，无需手动新建。");
            return {true, false, dump_mut_doc(m.get())};
        }
        return {false, false, make_error_json(err)};
    }

    const std::string full = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
    const std::string want_sub = trim_copy(get_arg_str(args, "subprogram"));

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);

    if (!want_sub.empty()) {
        std::string header;
        std::vector<SubprogramBlock> blocks;
        split_assembly_blocks(full, header, blocks);
        const auto it = std::find_if(blocks.begin(), blocks.end(),
                                     [&](const SubprogramBlock& b) { return b.name == want_sub; });
        if (it == blocks.end()) {
            return {false, false, make_error_json("程序集“" + doc.raw.program.assemblies[asm_idx].name +
                                                  "”中未找到子程序“" + want_sub + "”。")};
        }
        add_str(m.get(), root, "subprogram", it->name);
        yyjson_mut_obj_add_int(m.get(), root, "startLine", it->start_line);
        const std::string numbered = number_source_lines(it->text, it->start_line);
        add_str(m.get(), root, "source", numbered);
    } else {
        const std::string numbered = number_source_lines(full, 1);
        add_str(m.get(), root, "source", numbered);
    }
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_read_form_ui(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                        const AiHostHooks& hooks, yyjson_val* args) {
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const auto& form = doc.raw.resource.forms[form_idx];
    const auto uinfo = eobjparse::universal::describe(form);
    const bool is_uni = uinfo.id != 0;

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    add_str(m.get(), root, "name", form.name);
    yyjson_mut_obj_add_bool(m.get(), root, "isUniversal", is_uni);
    yyjson_mut_obj_add_bool(m.get(), root, "isPage", uinfo.page);

    if (is_uni) {
        const auto* lc = eobjparse::universal::layout(doc.raw.resource, form);
        const auto* sc = eobjparse::universal::style(doc.raw.resource, form);
        const std::string layout_txt = lc ? lc->decodedValue.text : "";
        const std::string style_txt = sc ? sc->decodedValue.text : "";
        int32_t w = form.units.empty() ? 400 : form.units.front().width;
        int32_t h = form.units.empty() ? 280 : form.units.front().height;
        size_t node_count = 0;
        std::string init_page;
        collect_layout_summary(layout_txt, w, h, node_count, init_page);
        yyjson_mut_obj_add_int(m.get(), root, "width", w);
        yyjson_mut_obj_add_int(m.get(), root, "height", h);
        add_str(m.get(), root, "layout_json", layout_txt);
        add_str(m.get(), root, "style_css", style_txt);
    } else {
        int32_t w = form.units.empty() ? 0 : form.units.front().width;
        int32_t h = form.units.empty() ? 0 : form.units.front().height;
        yyjson_mut_obj_add_int(m.get(), root, "width", w);
        yyjson_mut_obj_add_int(m.get(), root, "height", h);
        std::vector<Win32UnitPropList> live_props;
        const bool has_live = hooks.read_win32_properties && hooks.read_win32_properties(form_idx, live_props);
        std::string dsl_text, dsl_err;
        if (format_win32_form_to_ui_dsl(form, sdk, dsl_text, dsl_err, has_live ? &live_props : nullptr) &&
            !dsl_text.empty()) {
            add_str(m.get(), root, "ui_dsl", dsl_text);
        }
        yyjson_mut_val* units = yyjson_mut_obj_add_arr(m.get(), root, "units");
        for (size_t ui = 0; ui < form.units.size(); ++ui) {
            const auto& u = form.units[ui];
            yyjson_mut_val* uo = yyjson_mut_arr_add_obj(m.get(), units);
            yyjson_mut_obj_add_uint(m.get(), uo, "id", u.id);
            add_str(m.get(), uo, "name", u.name);
            yyjson_mut_obj_add_uint(m.get(), uo, "typeId", u.dataType);
            add_str(m.get(), uo, "type", ec::core::type_name(doc.raw, u.dataType, &sdk));
            yyjson_mut_obj_add_uint(m.get(), uo, "parentId", u.parent);
            yyjson_mut_val* rect = yyjson_mut_obj_add_arr(m.get(), uo, "rect");
            yyjson_mut_arr_add_int(m.get(), rect, u.left);
            yyjson_mut_arr_add_int(m.get(), rect, u.top);
            yyjson_mut_arr_add_int(m.get(), rect, u.width);
            yyjson_mut_arr_add_int(m.get(), rect, u.height);
            yyjson_mut_obj_add_bool(m.get(), uo, "visible",
                                    (u.flags & static_cast<uint32_t>(edk::form::UnitFlag::Visible)) != 0);
            yyjson_mut_obj_add_bool(m.get(), uo, "disabled",
                                    (u.flags & static_cast<uint32_t>(edk::form::UnitFlag::Disabled)) != 0);
            yyjson_mut_obj_add_bool(m.get(), uo, "locked", (u.flags & 0x10u) != 0);
            add_str(m.get(), uo, "tag", u.tag);
            if (has_live && ui < live_props.size() && !live_props[ui].empty()) {
                yyjson_mut_val* po = yyjson_mut_obj_add_obj(m.get(), uo, "properties");
                for (const auto& [pk, pv] : live_props[ui]) {
                    yyjson_mut_val* kv = yyjson_mut_strncpy(m.get(), pk.data(), pk.size());
                    yyjson_mut_val* vv = yyjson_mut_strncpy(m.get(), pv.data(), pv.size());
                    if (kv && vv) yyjson_mut_obj_add(po, kv, vv);
                }
            }
        }
    }
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_search_sdk(IdeProjectDoc& doc,
                                      const SdkMetadataIndex& sdk,
                                      const AiWorkspaceKnowledge& kb,
                                      yyjson_val* args) {
    const std::string query = trim_copy(get_arg_str(args, "query"));
    const std::string kind = lower_ascii(trim_copy(get_arg_str(args, "kind", "all")));
    const std::string lib_filter = lower_ascii(trim_copy(get_arg_str(args, "library")));
    const int64_t raw_limit = get_arg_int(args, "limit").value_or(25);
    const size_t limit = static_cast<size_t>(std::clamp<int64_t>(raw_limit, 1, 60));

    const edk::abi::OsFlag target_os = project_target_os(doc.raw);

    auto lib_label_for_slot = [&](uint16_t slot) -> std::string {
        if (const auto* li = sdk.find_library_info(slot)) {
            if (!li->file_stem.empty()) return li->file_stem;
            if (!li->name.empty()) return li->name;
        }
        if (slot < doc.raw.program.libraries.size()) {
            const auto& l = doc.raw.program.libraries[slot];
            if (!l.file.empty()) return l.file;
            if (!l.name.empty()) return l.name;
        }
        return slot == 0 ? "ert" : ("lib#" + std::to_string(slot));
    };

    auto lib_matches = [&](uint16_t slot, std::string_view extra_name = {}) -> bool {
        if (lib_filter.empty()) return true;
        if (!extra_name.empty() && contains_ci(extra_name, lib_filter)) return true;
        if (sdk.matches_library(slot, lib_filter)) return true;
        if (const auto* li = sdk.find_library_info(slot)) {
            if (contains_ci(li->file_stem, lib_filter) || contains_ci(li->name, lib_filter)) return true;
        }
        if (slot < doc.raw.program.libraries.size()) {
            const auto& l = doc.raw.program.libraries[slot];
            if (contains_ci(l.file, lib_filter) || contains_ci(l.name, lib_filter)) return true;
        }
        return false;
    };

    std::vector<std::string> query_tokens;
    {
        const std::string q_low = lower_ascii(query);
        std::vector<std::string> raw_tokens;
        size_t pos = 0;
        while (pos < q_low.size()) {
            while (pos < q_low.size() && (q_low[pos] == ' ' || q_low[pos] == '\t' || q_low[pos] == '.')) ++pos;
            const size_t start = pos;
            while (pos < q_low.size() && q_low[pos] != ' ' && q_low[pos] != '\t' && q_low[pos] != '.') ++pos;
            if (pos > start) raw_tokens.push_back(q_low.substr(start, pos - start));
        }
        auto is_noise = [](std::string_view tok) {
            return tok == "属性" || tok == "方法" || tok == "事件" || tok == "列表";
        };
        for (const auto& t : raw_tokens) {
            if (!is_noise(t)) query_tokens.push_back(t);
        }
        if (query_tokens.empty()) query_tokens = std::move(raw_tokens);
    }
    const std::string effective_q = (query_tokens.size() == 1) ? query_tokens.front() : lower_ascii(query);

    bool or_fallback = false;
    auto score_match = [&](std::string_view primary, std::string_view secondary,
                           std::string_view tertiary) -> int32_t {
        if (query_tokens.empty()) return 10;
        const std::string& q = effective_q;
        const std::string p = lower_ascii(primary);
        const std::string s = lower_ascii(secondary);
        if (!or_fallback) {
            if (p == q || (!s.empty() && s == q)) return 100;
            if (p.starts_with(q) || (!s.empty() && s.starts_with(q))) return 70;
            if (p.find(q) != std::string::npos || s.find(q) != std::string::npos) return 40;
            if (contains_ci(tertiary, q)) return 15;
            if (query_tokens.size() >= 2) {
                const std::string t = lower_ascii(tertiary);
                bool all_in_ps = true;
                bool all_in_pst = true;
                for (const auto& tok : query_tokens) {
                    const bool in_ps = (p.find(tok) != std::string::npos) || (!s.empty() && s.find(tok) != std::string::npos);
                    if (!in_ps) all_in_ps = false;
                    if (!in_ps && t.find(tok) == std::string::npos) {
                        all_in_pst = false;
                        break;
                    }
                }
                if (all_in_ps) return 85;
                if (all_in_pst) return 50;
            }
            return 0;
        }
        // 多词严格 AND 无命中时的 OR 兜底：比如一次搜 "读入文件 写到文件" 或 "取现行时间 取启动时间"
        const std::string t = lower_ascii(tertiary);
        int32_t total = 0;
        for (const auto& tok : query_tokens) {
            if (p == tok || (!s.empty() && s == tok)) total += 65;
            else if (p.starts_with(tok) || (!s.empty() && s.starts_with(tok))) total += 40;
            else if (p.find(tok) != std::string::npos || (!s.empty() && s.find(tok) != std::string::npos)) total += 24;
            else if (t.find(tok) != std::string::npos) total += 8;
        }
        return total;
    };

    struct ScoredHit {
        int32_t     score = 0;
        std::string kind;
        std::string sort_name;
        std::function<void(yyjson_mut_doc*, yyjson_mut_val*)> writer;
    };
    std::vector<ScoredHit> hits;

    const bool want_all    = (kind.empty() || kind == "all");
    const bool want_cmd    = want_all || kind == "command";
    const bool want_method = want_all || kind == "method" || kind == "command";
    const bool want_type   = want_all || kind == "type";
    const bool want_ctrl   = want_all || kind == "control";
    const bool want_prop   = want_all || kind == "property";
    const bool want_event  = want_all || kind == "event";
    const bool want_const  = want_all || kind == "constant";
    const bool want_mod    = want_all || kind == "module";

    auto collect_hits = [&]() {
    if (want_cmd) {
        for (const auto& cmd : sdk.commands()) {
            if (cmd.hidden || !sdk.command_available(cmd, target_os)) continue;
            if (!lib_matches(cmd.library_slot)) continue;
            const int32_t sc = score_match(cmd.name, cmd.english, cmd.explain);
            if (sc <= 0) continue;
            const std::string lib_name = lib_label_for_slot(cmd.library_slot);
            const SdkCommandMeta* ptr = &cmd;
            hits.push_back({sc + 5, "command", cmd.name, [&, ptr, lib_name](yyjson_mut_doc* d, yyjson_mut_val* o) {
                add_str(d, o, "kind", "command");
                add_str(d, o, "library", lib_name);
                add_str(d, o, "name", ptr->name);
                if (!ptr->english.empty()) add_str(d, o, "english", ptr->english);
                add_str(d, o, "returnType", ec::core::type_name(doc.raw, ptr->return_type, &sdk));
                yyjson_mut_val* args_arr = yyjson_mut_obj_add_arr(d, o, "args");
                for (const auto& a : ptr->args) {
                    yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, args_arr);
                    add_str(d, ao, "name", a.name);
                    add_str(d, ao, "type", ec::core::type_name(doc.raw, a.type, &sdk));
                    yyjson_mut_obj_add_bool(d, ao, "optional", (a.state & 0x02u) != 0);
                    yyjson_mut_obj_add_bool(d, ao, "byRef", (a.state & 0x01u) != 0);
                    if (!a.explain.empty()) add_str(d, ao, "explain", a.explain);
                }
                if (!ptr->explain.empty()) add_str(d, o, "explain", ptr->explain);
            }});
        }
    }

    if (want_type || want_ctrl || want_method || want_prop || want_event) {
        for (const auto& t : sdk.types()) {
            if (t.hidden || !sdk.type_available(t, target_os)) continue;
            if (!lib_matches(t.library_slot)) continue;
            const std::string lib_name = lib_label_for_slot(t.library_slot);
            const SdkTypeMeta* tptr = &t;

            if ((t.is_window_unit && want_ctrl) || (!t.is_window_unit && want_type) ||
                (t.is_window_unit && want_type && kind == "type")) {
                const int32_t sc = score_match(t.name, t.english, t.explain);
                if (sc > 0) {
                    const char* klabel = t.is_window_unit ? "control" : "type";
                    hits.push_back({sc + 10, klabel, t.name, [&, tptr, lib_name, klabel](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", klabel);
                        add_str(d, o, "library", lib_name);
                        add_str(d, o, "name", tptr->name);
                        if (!tptr->english.empty()) add_str(d, o, "english", tptr->english);
                        yyjson_mut_obj_add_bool(d, o, "isWindowUnit", tptr->is_window_unit);
                        yyjson_mut_obj_add_bool(d, o, "isEnum", tptr->is_enum);
                        yyjson_mut_obj_add_uint(d, o, "propertyCount", tptr->properties.size());
                        yyjson_mut_obj_add_uint(d, o, "methodCount", tptr->method_cmd_ids.size());
                        yyjson_mut_obj_add_uint(d, o, "eventCount", tptr->events.size());
                        if (!tptr->method_cmd_ids.empty()) {
                            yyjson_mut_val* marr = yyjson_mut_obj_add_arr(d, o, "methods");
                            size_t added = 0;
                            for (uint32_t cid : tptr->method_cmd_ids) {
                                const auto* mc = sdk.find_command_by_id(tptr->library_slot, cid);
                                if (!mc || mc->name.empty() || mc->ui_unavailable ||
                                    !sdk.command_available(*mc, target_os)) continue;
                                yyjson_mut_arr_add_strncpy(d, marr, mc->name.data(), mc->name.size());
                                if (++added >= 24) break;
                            }
                        }
                        if (!tptr->events.empty()) {
                            yyjson_mut_val* earr = yyjson_mut_obj_add_arr(d, o, "events");
                            size_t added = 0;
                            for (const auto& ev : tptr->events) {
                                if (ev.name.empty()) continue;
                                if (edk::abi::HasFlag(static_cast<edk::abi::EventState>(ev.state),
                                                      edk::abi::EventState::Hidden)) continue;
                                yyjson_mut_arr_add_strncpy(d, earr, ev.name.data(), ev.name.size());
                                if (++added >= 16) break;
                            }
                        }
                        if (!tptr->explain.empty()) add_str(d, o, "explain", tptr->explain);
                    }});
                }
            }

            if (want_method && !t.method_cmd_ids.empty()) {
                for (uint32_t cid : t.method_cmd_ids) {
                    const auto* mc = sdk.find_command_by_id(t.library_slot, cid);
                    if (!mc || mc->name.empty() || mc->ui_unavailable ||
                        !sdk.command_available(*mc, target_os)) continue;
                    const std::string owner_combo = t.name + "." + mc->name;
                    const std::string eng_combo =
                        (!t.english.empty() && !mc->english.empty()) ? (t.english + "." + mc->english) : mc->english;
                    const int32_t sc = std::max(score_match(mc->name, mc->english, mc->explain),
                                                score_match(owner_combo, eng_combo, mc->explain));
                    if (sc <= 0) continue;
                    hits.push_back({sc + 8, "method", owner_combo, [&, tptr, mc, lib_name](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "method");
                        add_str(d, o, "library", lib_name);
                        add_str(d, o, "owner", tptr->name);
                        if (!tptr->english.empty()) add_str(d, o, "ownerTag", tptr->english);
                        add_str(d, o, "name", mc->name);
                        if (!mc->english.empty()) add_str(d, o, "english", mc->english);
                        add_str(d, o, "returnType", ec::core::type_name(doc.raw, mc->return_type, &sdk));
                        yyjson_mut_val* args_arr = yyjson_mut_obj_add_arr(d, o, "args");
                        for (const auto& a : mc->args) {
                            yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, args_arr);
                            add_str(d, ao, "name", a.name);
                            add_str(d, ao, "type", ec::core::type_name(doc.raw, a.type, &sdk));
                            yyjson_mut_obj_add_bool(d, ao, "optional", (a.state & 0x02u) != 0);
                            yyjson_mut_obj_add_bool(d, ao, "byRef", (a.state & 0x01u) != 0);
                            if (!a.explain.empty()) add_str(d, ao, "explain", a.explain);
                        }
                        if (!mc->explain.empty()) add_str(d, o, "explain", mc->explain);
                    }});
                }
            }

            if (want_prop) {
                for (const auto& p : t.properties) {
                    if (p.name.empty()) continue;
                    const std::string owner_combo = t.name + "." + p.name;
                    const int32_t sc = std::max(score_match(p.name, p.english, p.explain),
                                                score_match(owner_combo, t.english, p.explain));
                    if (sc <= 0) continue;
                    const SdkPropertyMeta* pptr = &p;
                    hits.push_back({sc, "property", owner_combo, [&, tptr, pptr, lib_name](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "property");
                        add_str(d, o, "library", lib_name);
                        add_str(d, o, "owner", tptr->name);
                        if (!tptr->english.empty()) add_str(d, o, "ownerTag", tptr->english);
                        add_str(d, o, "name", pptr->name);
                        if (!pptr->english.empty()) add_str(d, o, "english", pptr->english);
                        add_str(d, o, "valueType", ec::core::type_name(doc.raw, pptr->value_type, &sdk));
                        if (!pptr->pick_options.empty()) {
                            yyjson_mut_val* opts = yyjson_mut_obj_add_arr(d, o, "options");
                            for (const auto& opt : pptr->pick_options) {
                                yyjson_mut_arr_add_strncpy(d, opts, opt.data(), opt.size());
                            }
                        }
                        if (!pptr->explain.empty()) add_str(d, o, "explain", pptr->explain);
                    }});
                }
            }

            if (want_event) {
                for (const auto& ev : t.events) {
                    if (ev.name.empty()) continue;
                    if (edk::abi::HasFlag(static_cast<edk::abi::EventState>(ev.state), edk::abi::EventState::Hidden))
                        continue;
                    const std::string owner_combo = t.name + "." + ev.name;
                    const int32_t sc = std::max(score_match(ev.name, ev.key, ev.explain),
                                                score_match(owner_combo, t.english, ev.explain));
                    if (sc <= 0) continue;
                    const SdkEventMeta* eptr = &ev;
                    hits.push_back({sc, "event", owner_combo, [&, tptr, eptr, lib_name](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "event");
                        add_str(d, o, "library", lib_name);
                        add_str(d, o, "owner", tptr->name);
                        if (!tptr->english.empty()) add_str(d, o, "ownerTag", tptr->english);
                        add_str(d, o, "name", eptr->name);
                        if (!eptr->key.empty()) add_str(d, o, "key", eptr->key);
                        if (eptr->return_type) add_str(d, o, "returnType", ec::core::type_name(doc.raw, eptr->return_type, &sdk));
                        yyjson_mut_val* args_arr = yyjson_mut_obj_add_arr(d, o, "args");
                        for (const auto& a : eptr->args) {
                            yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, args_arr);
                            add_str(d, ao, "name", a.name);
                            add_str(d, ao, "type", ec::core::type_name(doc.raw, a.type, &sdk));
                            yyjson_mut_obj_add_bool(d, ao, "byRef", a.by_ref);
                        }
                        if (!eptr->explain.empty()) add_str(d, o, "explain", eptr->explain);
                    }});
                }
            }
        }
    }

    if (want_const) {
        for (const auto& c : sdk.constants()) {
            if (c.name.empty()) continue;
            if (!lib_matches(c.library_slot)) continue;
            const int32_t sc = score_match(c.name, c.english, c.explain);
            if (sc <= 0) continue;
            const std::string lib_name = lib_label_for_slot(c.library_slot);
            const SdkConstMeta* cptr = &c;
            hits.push_back({sc, "constant", c.name, [cptr, lib_name](yyjson_mut_doc* d, yyjson_mut_val* o) {
                add_str(d, o, "kind", "constant");
                add_str(d, o, "library", lib_name);
                add_str(d, o, "name", cptr->name);
                if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                if (cptr->const_type == 3) add_str(d, o, "value", cptr->text_value);
                else if (cptr->const_type == 2) yyjson_mut_obj_add_bool(d, o, "value", cptr->num_value != 0.0);
                else if (cptr->const_type == 1) yyjson_mut_obj_add_real(d, o, "value", cptr->num_value);
                if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
            }});
        }
    }

    if (want_mod) {
        std::unordered_set<std::string> seen_mod_keys;
        auto push_mod_sym = [&](std::string mod_name, const char* sym_kind,
                                std::string sym_name, std::string sig, std::string remark) {
            if (!lib_filter.empty() && !contains_ci(mod_name, lib_filter)) return;
            const int32_t sc = score_match(sym_name, sig, remark);
            if (sc <= 0) return;
            const std::string dedup = mod_name + "\x1F" + sym_kind + "\x1F" + sym_name;
            if (!seen_mod_keys.insert(dedup).second) return;
            hits.push_back({sc, "module", sym_name,
                            [mod_name = std::move(mod_name), sym_kind, sym_name = std::move(sym_name),
                             sig = std::move(sig), remark = std::move(remark)](yyjson_mut_doc* d, yyjson_mut_val* o) {
                add_str(d, o, "kind", "module");
                add_str(d, o, "module", mod_name);
                add_str(d, o, "symbolKind", sym_kind);
                add_str(d, o, "name", sym_name);
                if (!sig.empty()) add_str(d, o, "signature", sig);
                if (!remark.empty()) add_str(d, o, "remark", remark);
            }});
        };

        // 1) 从磁盘解析工程引用的全部 .ec 模块（公开子程序/类/数据类型/常量）
        for (const auto& mr : doc.raw.moduleRecords.modules) {
            const std::string resolved = resolve_module_reference_path(mr.path, doc.path_utf8);
            if (resolved.empty()) continue;
            EcModuleSummary summary;
            std::string inspect_err;
            const std::string pwd = lookup_module_password(doc, resolved, mr.name);
            if (!inspect_ec_module_file(resolved, pwd, summary, inspect_err) || !summary.loaded) continue;
            const std::string mname = !mr.name.empty() ? mr.name : summary.name;
            for (const auto& s : summary.public_subs)    push_mod_sym(mname, "sub", s.name, s.signature, s.remark);
            for (const auto& s : summary.public_classes) push_mod_sym(mname, "class", s.name, s.signature, s.remark);
            for (const auto& s : summary.public_types)   push_mod_sym(mname, "type", s.name, s.signature, s.remark);
            for (const auto& s : summary.public_consts)  push_mod_sym(mname, "const", s.name, s.signature, s.remark);
        }

        // 2) SdkMetadataIndex 已预加载的模块命令索引
        for (const auto& mc : sdk.module_commands()) {
            push_mod_sym(mc.source, "sub", mc.name, mc.signature, mc.remark);
        }

        // 3) 工程内嵌的导入模块子程序桩（即使 .ec 原文件不在磁盘也能检索）
        for (const auto& h : doc.raw.program.handlers) {
            const auto* owner = doc.raw.program.FindAssembly(h.assembly);
            std::string_view mname;
            if (!is_imported_module_handler(doc.raw, h, owner, &mname)) continue;
            if (h.name.empty()) continue;
            std::string sig = "(";
            for (size_t pi = 0; pi < h.argumentVariables.size(); ++pi) {
                if (pi > 0) sig += ", ";
                sig += h.argumentVariables[pi].name + ": " +
                       ec::core::type_name(doc.raw, h.argumentVariables[pi].type, &sdk);
            }
            sig += ")";
            if (h.resultType) sig += " -> " + ec::core::type_name(doc.raw, h.resultType, &sdk);
            push_mod_sym(mname.empty() ? "模块" : std::string(mname), "sub", h.name, sig, h.remark);
        }
    }
    };

    collect_hits();
    if (hits.empty() && query_tokens.size() >= 2) {
        or_fallback = true;
        collect_hits();
    }

    std::stable_sort(hits.begin(), hits.end(), [](const ScoredHit& a, const ScoredHit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.sort_name < b.sort_name;
    });

    const size_t total_matches = hits.size();
    if (hits.size() > limit) hits.resize(limit);

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "totalMatches", total_matches);
    yyjson_mut_obj_add_uint(m.get(), root, "returned", hits.size());
    if (hits.empty()) {
        add_str(m.get(), root, "hint", "未找到对应符号；若已查过控件定义，请以该控件的 methods/events 列表为准，不要反复猜测不存在的事件或命令。");
    }
    yyjson_mut_val* items = yyjson_mut_obj_add_arr(m.get(), root, "items");
    std::vector<std::string> hit_libs;
    auto push_hit_lib = [&](std::string_view l) {
        if (l.empty()) return;
        const std::string low = lower_ascii(trim_copy(l));
        for (const auto& existing : hit_libs) {
            if (lower_ascii(existing) == low) return;
        }
        hit_libs.emplace_back(l);
    };
    if (!lib_filter.empty()) push_hit_lib(lib_filter);
    for (const auto& h : hits) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), items);
        h.writer(m.get(), o);
        if (yyjson_mut_val* lv = yyjson_mut_obj_get(o, "library"); lv && yyjson_mut_is_str(lv)) {
            push_hit_lib(std::string_view(yyjson_mut_get_str(lv), yyjson_mut_get_len(lv)));
        }
    }
    std::vector<const AiSkillEntry*> related_skills;
    for (const auto& l : hit_libs) {
        if (const AiSkillEntry* sk = find_skill_for_library(kb, l)) {
            if (std::find(related_skills.begin(), related_skills.end(), sk) == related_skills.end()) {
                related_skills.push_back(sk);
            }
        }
    }
    if (!related_skills.empty()) {
        yyjson_mut_val* rs = yyjson_mut_obj_add_arr(m.get(), root, "relatedSkills");
        for (const AiSkillEntry* sk : related_skills) {
            yyjson_mut_val* so = yyjson_mut_arr_add_obj(m.get(), rs);
            add_str(m.get(), so, "name", sk->name);
            add_str(m.get(), so, "library", sk->library_stem);
            add_str(m.get(), so, "description", sk->description);
        }
    }
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_list_skills(const AiWorkspaceKnowledge& kb,
                                       const IdeProjectDoc& doc,
                                       yyjson_val* args) {
    const bool only_enabled = get_arg_bool(args, "only_enabled").value_or(false);
    const std::string lib_filter = lower_ascii(trim_copy(get_arg_str(args, "library")));
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "skills");
    for (const auto& s : kb.skills) {
        const bool is_lib = !s.library_stem.empty();
        const bool enabled = is_lib ? is_library_enabled_in_doc(doc, s.library_stem) : true;
        if (only_enabled && !enabled) continue;
        if (!lib_filter.empty()) {
            if (!is_lib) continue;
            if (!contains_ci(s.library_stem, lib_filter) && !contains_ci(s.name, lib_filter)) continue;
        }
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), o, "name", s.name);
        add_str(m.get(), o, "source", s.source);
        add_str(m.get(), o, "description", s.description);
        if (is_lib) {
            add_str(m.get(), o, "library", s.library_stem);
            yyjson_mut_obj_add_bool(m.get(), o, "enabled", enabled);
        }
    }
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_read_skill(const AiWorkspaceKnowledge& kb, yyjson_val* args) {
    const std::string name = trim_copy(get_arg_str(args, "name"));
    if (name.empty()) return {false, false, make_error_json("请提供技能名称（name）。")};
    std::string content, err;
    if (!read_ai_skill_content(kb, name, content, err)) {
        return {false, false, make_error_json(err)};
    }
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "name", name);
    add_str(m.get(), root, "content", content);
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_create_page_or_form(IdeProjectDoc& doc,
                                               const SdkMetadataIndex& sdk,
                                               const AiHostHooks& hooks,
                                               yyjson_val* args) {
    const bool is_uni = doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const bool is_page = get_arg_bool(args, "is_page").value_or(false);
    const std::string want_name = trim_copy(get_arg_str(args, "name"));
    const int32_t width = static_cast<int32_t>(std::clamp<int64_t>(get_arg_int(args, "width").value_or(400), 80, 4096));
    const int32_t height = static_cast<int32_t>(std::clamp<int64_t>(get_arg_int(args, "height").value_or(280), 60, 4096));
    const bool has_layout = has_arg(args, "layout_json");
    const std::string layout_json = get_arg_str(args, "layout_json");
    const bool has_style = has_arg(args, "style_css");
    const std::string style_css = get_arg_str(args, "style_css");
    const bool set_initial_page = get_arg_bool(args, "set_initial_page").value_or(false);

    if (is_page && !is_uni) {
        return {false, false, make_error_json("仅全平台工程（UniversalApp）支持创建页面（is_page=true）。")};
    }

    const eobjparse::Project backup = doc.raw;
    std::string created_name;
    size_t form_idx = 0, asm_idx = std::string::npos;
    if (!insert_new_form(doc.raw, created_name, form_idx, asm_idx, is_page)) {
        doc.raw = backup;
        return {false, false, make_error_json("新建窗口/页面失败（请检查工程类型与已有窗体）。")};
    }

    if (!want_name.empty() && want_name != created_name) {
        std::string rerr;
        if (!rename_form(doc.raw, form_idx, want_name, rerr)) {
            doc.raw = backup;
            return {false, false, make_error_json("重命名新建窗口/页面失败：" + rerr)};
        }
        created_name = want_name;
        asm_idx = assembly_index_for_form(doc.raw, doc.raw.resource.forms[form_idx]);
    }

    if (is_uni) {
        std::string final_layout = layout_json;
        if (!has_layout || trim_copy(final_layout).empty()) {
            MutDocPtr ld(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* lr = yyjson_mut_obj(ld.get());
            yyjson_mut_doc_set_root(ld.get(), lr);
            yyjson_mut_obj_add_int(ld.get(), lr, "version", 1);
            yyjson_mut_val* lw = yyjson_mut_obj_add_obj(ld.get(), lr, "window");
            add_str(ld.get(), lw, "title", created_name);
            yyjson_mut_obj_add_int(ld.get(), lw, "width", width);
            yyjson_mut_obj_add_int(ld.get(), lw, "height", height);
            yyjson_mut_obj_add_arr(ld.get(), lw, "children");
            final_layout = dump_mut_doc(ld.get());
        }
        std::string verr;
        if (!validate_universal_layout_json(final_layout, doc.raw, created_name, verr)) {
            doc.raw = backup;
            return {false, false, make_error_json(verr)};
        }
        std::string cerr;
        if (!apply_universal_ui_internal(doc, form_idx, sdk, hooks, final_layout,
                                         has_style ? &style_css : nullptr, "AI 新建全平台界面", cerr)) {
            doc.raw = backup;
            return {false, false, make_error_json(cerr)};
        }

        if (set_initial_page && is_page && form_idx > 0 && !doc.raw.resource.forms.empty()) {
            auto& main_form = doc.raw.resource.forms[0];
            if (auto* mlc = eobjparse::universal::layout(doc.raw.resource, main_form)) {
                DocPtr md(yyjson_read(mlc->decodedValue.text.data(), mlc->decodedValue.text.size(), 0),
                          &yyjson_doc_free);
                if (md) {
                    MutDocPtr mcopy(yyjson_doc_mut_copy(md.get(), nullptr), &yyjson_mut_doc_free);
                    yyjson_mut_val* mw = yyjson_mut_obj_get(yyjson_mut_doc_get_root(mcopy.get()), "window");
                    if (yyjson_mut_is_obj(mw)) {
                        bool patched_host = false;
                        auto find_host = [&](auto&& self, yyjson_mut_val* arr, unsigned depth) -> void {
                            if (patched_host || !yyjson_mut_is_arr(arr) || depth > 64) return;
                            size_t i = 0, mx = 0;
                            yyjson_mut_val* nd = nullptr;
                            yyjson_mut_arr_foreach(arr, i, mx, nd) {
                                if (!yyjson_mut_is_obj(nd)) continue;
                                const char* t = yyjson_mut_get_str(yyjson_mut_obj_get(nd, "type"));
                                if (t && (std::string_view(t) == "page_host" || std::string_view(t) == "页面容器")) {
                                    yyjson_mut_obj_remove_key(nd, "props");
                                    yyjson_mut_obj_remove_key(nd, "initialPage");
                                    add_str(mcopy.get(), nd, "initialPage", created_name);
                                    patched_host = true;
                                    return;
                                }
                                self(self, yyjson_mut_obj_get(nd, "children"), depth + 1);
                            }
                        };
                        find_host(find_host, yyjson_mut_obj_get(mw, "children"), 0);
                        if (!patched_host) {
                            yyjson_mut_obj_remove_key(mw, "initialPage");
                            add_str(mcopy.get(), mw, "initialPage", created_name);
                        }
                        const std::string updated_main = dump_mut_doc(mcopy.get());
                        std::string cyc_err;
                        if (!validate_universal_layout_json(updated_main, doc.raw, main_form.name, cyc_err)) {
                            doc.raw = backup;
                            return {false, false, make_error_json(cyc_err)};
                        }
                        std::string m_err;
                        if (!apply_universal_ui_internal(doc, 0, sdk, hooks, updated_main, nullptr,
                                                         "AI 设置初始页面", m_err)) {
                            doc.raw = backup;
                            return {false, false, make_error_json(m_err)};
                        }
                    }
                }
            }
        }
    } else if (!doc.raw.resource.forms[form_idx].units.empty()) {
        doc.raw.resource.forms[form_idx].units.front().width = width;
        doc.raw.resource.forms[form_idx].units.front().height = height;
        std::string win_dsl = trim_copy(get_arg_str(args, "ui_dsl"));
        if (win_dsl.empty() && has_layout && trim_copy(layout_json).find("@后端") != std::string::npos) {
            win_dsl = layout_json;
        }
        if (!win_dsl.empty()) {
            std::string derr;
            std::vector<std::pair<std::string, Win32UnitPropList>> dsl_props;
            if (!apply_win32_form_ui_dsl(doc, form_idx, win_dsl, sdk, derr, &dsl_props)) {
                doc.raw = backup;
                return {false, false, make_error_json("新建 Win32 窗体应用 .ui.ez 失败：" + derr)};
            }
            if (!dsl_props.empty() && hooks.apply_win32_properties) {
                std::string perr;
                (void)hooks.apply_win32_properties(form_idx, dsl_props, perr);
            }
        }
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    add_str(m.get(), root, "formName", created_name);
    yyjson_mut_obj_add_bool(m.get(), root, "isPage", is_page);
    if (asm_idx != std::string::npos && asm_idx < doc.raw.program.assemblies.size()) {
        yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
        add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
    }
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_create_assembly(IdeProjectDoc& doc, const AiHostHooks& hooks, yyjson_val* args) {
    const std::string want_name = trim_copy(get_arg_str(args, "name"));
    const bool is_class = get_arg_bool(args, "is_class").value_or(false);

    const eobjparse::Project backup = doc.raw;
    size_t new_idx = std::string::npos;
    // 若要创建的名称对应已有窗口/页面的配套窗口程序集，直接按绑定窗口程序集创建，避免后续 bind_event 撞名生成 "窗口程序集_启动窗口1"
    if (!is_class) {
        const size_t fi = find_form_matching_asm_name(doc.raw, want_name);
        if (fi != std::string::npos) {
            if (!ensure_form_assembly(doc.raw, fi, new_idx) || new_idx >= doc.raw.program.assemblies.size()) {
                doc.raw = backup;
                return {false, false, make_error_json("为窗体创建绑定窗口程序集失败。")};
            }
            doc.dirty = true;
            if (hooks.on_project_mutated) hooks.on_project_mutated();
            MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* root = yyjson_mut_obj(m.get());
            yyjson_mut_doc_set_root(m.get(), root);
            yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
            yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", new_idx);
            add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[new_idx].name);
            yyjson_mut_obj_add_bool(m.get(), root, "isClass", false);
            add_str(m.get(), root, "boundForm", doc.raw.resource.forms[fi].name);
            return {true, true, dump_mut_doc(m.get())};
        }
    }

    new_idx = insert_new_assembly(doc.raw, is_class, want_name);
    if (new_idx >= doc.raw.program.assemblies.size()) {
        doc.raw = backup;
        return {false, false, make_error_json("新建程序集失败。")};
    }

    if (!want_name.empty() && doc.raw.program.assemblies[new_idx].name != want_name) {
        std::string rerr;
        if (!rename_assembly(doc.raw, new_idx, want_name, rerr)) {
            doc.raw = backup;
            return {false, false, make_error_json("新建程序集命名冲突：" + rerr)};
        }
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", new_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[new_idx].name);
    yyjson_mut_obj_add_bool(m.get(), root, "isClass", is_class);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_update_universal_ui(IdeProjectDoc& doc,
                                               const SdkMetadataIndex& sdk,
                                               const AiHostHooks& hooks,
                                               yyjson_val* args) {
    if (doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp) {
        return {false, false, make_error_json("当前工程不是全平台程序（UniversalApp），请使用 edit_win32_units 编辑传统窗体。")};
    }
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const auto& form = doc.raw.resource.forms[form_idx];
    if (!eobjparse::universal::is_form(form)) {
        return {false, false, make_error_json("目标窗体不是全平台 AlGUI 页面/窗口。")};
    }
    const bool has_layout = has_arg(args, "layout_json");
    const bool has_style = has_arg(args, "style_css");
    if (!has_layout && !has_style) {
        return {false, false, make_error_json("请至少提供 layout_json 或 style_css 之一。")};
    }

    const auto* existing_lc = eobjparse::universal::layout(doc.raw.resource, form);
    const std::string final_layout = has_layout ? get_arg_str(args, "layout_json")
                                                : (existing_lc ? existing_lc->decodedValue.text : "");
    const std::string style_css = get_arg_str(args, "style_css");
    const std::string desc = trim_copy(get_arg_str(args, "description", "AI 更新全平台界面"));

    std::string verr;
    if (!validate_universal_layout_json(final_layout, doc.raw, form.name, verr)) {
        return {false, false, make_error_json(verr)};
    }

    const eobjparse::Project backup = doc.raw;
    std::string cerr;
    if (!apply_universal_ui_internal(doc, form_idx, sdk, hooks, final_layout,
                                     has_style ? &style_css : nullptr, desc.c_str(), cerr)) {
        doc.raw = backup;
        return {false, false, make_error_json(cerr)};
    }
    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    add_str(m.get(), root, "formName", doc.raw.resource.forms[form_idx].name);
    const auto ctrls = universal_controls(doc.raw, &sdk);
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "controls");
    size_t count = 0;
    for (const auto& c : ctrls) {
        if (c.window != doc.raw.resource.forms[form_idx].name) continue;
        yyjson_mut_val* co = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), co, "name", c.name);
        add_str(m.get(), co, "type", c.tag);
        ++count;
    }
    yyjson_mut_obj_add_uint(m.get(), root, "controlCount", count);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_edit_win32_units(IdeProjectDoc& doc,
                                            const SdkMetadataIndex& sdk,
                                            const AiHostHooks& hooks,
                                            yyjson_val* args) {
    if (doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp) {
        return {false, false, make_error_json("全平台程序请使用 update_universal_ui 编辑布局 JSON 与 CSS。")};
    }
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const eobjparse::Project backup = doc.raw;
    const std::string ui_dsl_arg = trim_copy(get_arg_str(args, "ui_dsl"));
    if (!ui_dsl_arg.empty()) {
        std::string derr;
        std::vector<std::pair<std::string, Win32UnitPropList>> dsl_props;
        if (!apply_win32_form_ui_dsl(doc, form_idx, ui_dsl_arg, sdk, derr, &dsl_props)) {
            doc.raw = backup;
            return {false, false, make_error_json("应用 .ui.ez 界面源码失败：" + derr)};
        }
        if (!dsl_props.empty() && hooks.apply_win32_properties) {
            std::string perr;
            (void)hooks.apply_win32_properties(form_idx, dsl_props, perr);
        }
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
        yyjson_mut_obj_add_uint(m.get(), root, "unitCount", doc.raw.resource.forms[form_idx].units.size());
        if (!dsl_props.empty()) {
            yyjson_mut_val* parr = yyjson_mut_obj_add_arr(m.get(), root, "appliedProperties");
            for (const auto& [un, kvs] : dsl_props) {
                for (const auto& [pk, pv] : kvs) {
                    yyjson_mut_val* po = yyjson_mut_arr_add_obj(m.get(), parr);
                    add_str(m.get(), po, "unit", un);
                    add_str(m.get(), po, "name", pk);
                    add_str(m.get(), po, "value", pv);
                }
            }
        }
        return {true, true, dump_mut_doc(m.get())};
    }

    yyjson_val* ops = yyjson_obj_get(args, "operations");
    if (!yyjson_is_arr(ops) || yyjson_arr_size(ops) == 0) {
        return {false, false, make_error_json("请提供非空的 operations 数组或 ui_dsl 字符串。")};
    }

    const auto& form = doc.raw.resource.forms[form_idx];
    if (form.units.empty()) {
        return {false, false, make_error_json("目标窗体缺少根单元。")};
    }

    std::vector<FormUnitSnapshot> snaps;
    snaps.reserve(form.units.size());
    for (const auto& u : form.units) {
        FormUnitSnapshot s;
        s.id = u.id;
        s.data_type = u.dataType;
        s.parent_id = u.parent;
        s.name = u.name;
        s.left = u.left;
        s.top = u.top;
        s.width = u.width;
        s.height = u.height;
        s.locked = (u.flags & 0x10u) != 0;
        s.tag = u.tag;
        s.visible = (u.flags & static_cast<uint32_t>(edk::form::UnitFlag::Visible)) != 0;
        s.disabled = (u.flags & static_cast<uint32_t>(edk::form::UnitFlag::Disabled)) != 0;
        s.cursor_data.assign(u.cursorData.begin(), u.cursorData.end());
        s.properties.assign(u.properties.begin(), u.properties.end());
        snaps.push_back(std::move(s));
    }

    using PropList = std::vector<std::pair<std::string, std::string>>;
    std::vector<std::pair<std::string, PropList>> pending_props;
    auto collect_op_props = [&](const std::string& target_name, yyjson_val* op) {
        PropList pl;
        auto push_val = [&](const std::string& k, yyjson_val* v) {
            if (!v || k.empty()) return;
            if (yyjson_is_str(v)) pl.emplace_back(k, yyjson_get_str(v));
            else if (yyjson_is_bool(v)) pl.emplace_back(k, yyjson_get_bool(v) ? "真" : "假");
            else if (yyjson_is_int(v)) pl.emplace_back(k, std::to_string(yyjson_get_sint(v)));
            else if (yyjson_is_real(v)) pl.emplace_back(k, std::to_string(yyjson_get_real(v)));
        };
        if (yyjson_val* p = yyjson_obj_get(op, "caption")) push_val("标题", p);
        if (yyjson_val* p = yyjson_obj_get(op, "title"))   push_val("标题", p);
        if (yyjson_val* p = yyjson_obj_get(op, "标题"))    push_val("标题", p);
        if (yyjson_val* p = yyjson_obj_get(op, "text"))    push_val("内容", p);
        if (yyjson_val* p = yyjson_obj_get(op, "内容"))    push_val("内容", p);
        if (yyjson_val* pm = yyjson_obj_get(op, "properties"); yyjson_is_obj(pm)) {
            size_t pi = 0, pmx = 0;
            yyjson_val *pk = nullptr, *pv = nullptr;
            yyjson_obj_foreach(pm, pi, pmx, pk, pv) {
                if (yyjson_is_str(pk)) push_val(yyjson_get_str(pk), pv);
            }
        }
        if (!pl.empty()) pending_props.emplace_back(target_name, std::move(pl));
    };
    auto find_unit_idx = [&](const std::string& uname, std::optional<int64_t> uid) -> size_t {
        if (uid.has_value() && *uid > 0) {
            for (size_t i = 0; i < snaps.size(); ++i)
                if (snaps[i].id == static_cast<uint32_t>(*uid)) return i;
        }
        if (!uname.empty()) {
            for (size_t i = 0; i < snaps.size(); ++i)
                if (snaps[i].name == uname) return i;
        }
        return std::string::npos;
    };

    size_t i = 0, max = 0;
    yyjson_val* op = nullptr;
    yyjson_arr_foreach(ops, i, max, op) {
        if (!yyjson_is_obj(op)) {
            doc.raw = backup;
            return {false, false, make_error_json("operations 元素必须是 JSON 对象。")};
        }
        std::string action = lower_ascii(trim_copy(get_arg_str(op, "action")));
        if (action.empty()) action = lower_ascii(trim_copy(get_arg_str(op, "op")));
        const std::string uname = trim_copy(get_arg_str(op, "name"));
        const auto uid = get_arg_int(op, "id");

        if (action == "add") {
            const std::string type_str = trim_copy(get_arg_str(op, "type"));
            uint32_t dt = 0;
            if (const auto* tm = sdk.find_type_by_name(type_str)) {
                dt = tm->type_id;
            } else if (auto tid = get_arg_int(op, "type_id"); tid && *tid > 0) {
                dt = static_cast<uint32_t>(*tid);
            }
            if (dt == 0) {
                doc.raw = backup;
                return {false, false, make_error_json("未找到控件类型“" + type_str + "”（请先用 search_sdk 核对）。")};
            }
            std::string final_name = uname;
            if (final_name.empty()) {
                for (int seq = 1; seq < 10000; ++seq) {
                    const std::string cand = type_str + std::to_string(seq);
                    if (find_unit_idx(cand, std::nullopt) == std::string::npos) {
                        final_name = cand;
                        break;
                    }
                }
            } else if (find_unit_idx(final_name, std::nullopt) != std::string::npos) {
                doc.raw = backup;
                return {false, false, make_error_json("控件名“" + final_name + "”已存在。")};
            }
            uint32_t parent_id = snaps.front().id;
            if (const std::string pname = trim_copy(get_arg_str(op, "parent")); !pname.empty()) {
                const size_t pidx = find_unit_idx(pname, std::nullopt);
                if (pidx == std::string::npos) {
                    doc.raw = backup;
                    return {false, false, make_error_json("未找到父控件“" + pname + "”。")};
                }
                parent_id = snaps[pidx].id;
            }
            FormUnitSnapshot s;
            s.id = allocate_project_id(doc.raw, edk::ids::kKindFormUnit);
            s.data_type = dt;
            s.parent_id = parent_id;
            s.name = final_name;
            s.left = static_cast<int32_t>(get_arg_int(op, "left").value_or(16));
            s.top = static_cast<int32_t>(get_arg_int(op, "top").value_or(16));
            s.width = static_cast<int32_t>(std::max<int64_t>(8, get_arg_int(op, "width").value_or(88)));
            s.height = static_cast<int32_t>(std::max<int64_t>(8, get_arg_int(op, "height").value_or(32)));
            s.visible = get_arg_bool(op, "visible").value_or(true);
            s.disabled = get_arg_bool(op, "disabled").value_or(false);
            s.locked = get_arg_bool(op, "locked").value_or(false);
            s.tag = get_arg_str(op, "tag");
            const std::string added_name = s.name;
            snaps.push_back(std::move(s));
            collect_op_props(added_name, op);
        } else if (action == "update") {
            const size_t idx = find_unit_idx(uname, uid);
            if (idx == std::string::npos) {
                doc.raw = backup;
                return {false, false, make_error_json("未找到要修改的控件“" + uname + "”。")};
            }
            auto& s = snaps[idx];
            if (const std::string nn = trim_copy(get_arg_str(op, "new_name")); !nn.empty() && nn != s.name) {
                if (find_unit_idx(nn, std::nullopt) != std::string::npos) {
                    doc.raw = backup;
                    return {false, false, make_error_json("目标控件名“" + nn + "”已存在。")};
                }
                s.name = nn;
            }
            if (auto v = get_arg_int(op, "left")) s.left = static_cast<int32_t>(*v);
            if (auto v = get_arg_int(op, "top")) s.top = static_cast<int32_t>(*v);
            if (auto v = get_arg_int(op, "width")) s.width = static_cast<int32_t>(std::max<int64_t>(4, *v));
            if (auto v = get_arg_int(op, "height")) s.height = static_cast<int32_t>(std::max<int64_t>(4, *v));
            if (auto v = get_arg_bool(op, "visible")) s.visible = *v;
            if (auto v = get_arg_bool(op, "disabled")) s.disabled = *v;
            if (auto v = get_arg_bool(op, "locked")) s.locked = *v;
            if (has_arg(op, "tag")) s.tag = get_arg_str(op, "tag");
            if (idx > 0) {
                if (const std::string pname = trim_copy(get_arg_str(op, "parent")); !pname.empty()) {
                    const size_t pidx = find_unit_idx(pname, std::nullopt);
                    if (pidx == std::string::npos || pidx == idx) {
                        doc.raw = backup;
                        return {false, false, make_error_json("父控件“" + pname + "”无效。")};
                    }
                    s.parent_id = snaps[pidx].id;
                }
            }
            collect_op_props(s.name, op);
        } else if (action == "delete") {
            const size_t idx = find_unit_idx(uname, uid);
            if (idx == std::string::npos) {
                doc.raw = backup;
                return {false, false, make_error_json("未找到要删除的控件“" + uname + "”。")};
            }
            if (idx == 0) {
                doc.raw = backup;
                return {false, false, make_error_json("不能删除窗体根单元。")};
            }
            std::unordered_set<uint32_t> to_remove{snaps[idx].id};
            bool changed = true;
            while (changed) {
                changed = false;
                for (const auto& u : snaps) {
                    if (to_remove.contains(u.parent_id) && to_remove.insert(u.id).second) changed = true;
                }
            }
            std::erase_if(snaps, [&](const FormUnitSnapshot& u) { return to_remove.contains(u.id); });
        } else {
            doc.raw = backup;
            return {false, false, make_error_json("不支持的控件操作：" + action + "（仅支持 add/update/delete）。")};
        }
    }

    std::string serr;
    if (!sync_form_units_to_project(doc, form_idx, snaps, serr)) {
        doc.raw = backup;
        return {false, false, make_error_json("同步 Win32 窗体控件失败：" + serr)};
    }
    doc.dirty = true;
    std::string prop_warn;
    if (!pending_props.empty() && hooks.apply_win32_properties) {
        std::string perr;
        if (!hooks.apply_win32_properties(form_idx, pending_props, perr) && !perr.empty()) {
            prop_warn = perr;
        }
    }
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    yyjson_mut_obj_add_uint(m.get(), root, "unitCount", doc.raw.resource.forms[form_idx].units.size());
    if (!pending_props.empty()) {
        yyjson_mut_val* parr = yyjson_mut_obj_add_arr(m.get(), root, "appliedProperties");
        for (const auto& [un, kvs] : pending_props) {
            for (const auto& [pk, pv] : kvs) {
                yyjson_mut_val* po = yyjson_mut_arr_add_obj(m.get(), parr);
                add_str(m.get(), po, "unit", un);
                add_str(m.get(), po, "name", pk);
                add_str(m.get(), po, "value", pv);
            }
        }
    }
    if (!prop_warn.empty()) add_str(m.get(), root, "propertyWarning", prop_warn);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_edit_assembly(IdeProjectDoc& doc,
                                         const SdkMetadataIndex& sdk,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args) {
    size_t asm_idx = 0;
    std::string err;
    if (!resolve_assembly_index(doc.raw, args, asm_idx, err)) {
        const std::string want_asm = trim_copy(get_arg_str(args, "assembly"));
        const size_t fi = find_form_matching_asm_name(doc.raw, want_asm);
        if (fi == std::string::npos || !ensure_form_assembly(doc.raw, fi, asm_idx)) {
            return {false, false, make_error_json(err)};
        }
    }

    const std::string mode = lower_ascii(trim_copy(get_arg_str(args, "mode", "replace_all")));
    const std::string src_arg = get_arg_str(args, "source");
    const std::string sub_arg = trim_copy(get_arg_str(args, "subprogram"));

    std::string final_source;
    if (mode == "replace_all") {
        if (trim_copy(src_arg).empty()) {
            return {false, false, make_error_json("mode=replace_all 时必须提供非空 source。")};
        }
        final_source = src_arg;
    } else if (mode == "upsert_subprogram") {
        if (trim_copy(src_arg).empty()) {
            return {false, false, make_error_json("mode=upsert_subprogram 时必须提供非空 source。")};
        }
        const std::string existing = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
        std::string header;
        std::vector<SubprogramBlock> blocks;
        split_assembly_blocks(existing, header, blocks);

        std::string patch_header;
        std::vector<SubprogramBlock> incoming;
        split_assembly_blocks(src_arg, patch_header, incoming);
        if (incoming.empty()) {
            if (sub_arg.empty()) {
                return {false, false, make_error_json("upsert_subprogram 的 source 必须包含 .子程序 声明行（或指定 subprogram）。")};
            }
            SubprogramBlock wrapped;
            wrapped.name = sub_arg;
            wrapped.text = ".子程序 " + sub_arg + "\n" + src_arg;
            if (!wrapped.text.ends_with("\n")) wrapped.text.push_back('\n');
            incoming.push_back(std::move(wrapped));
        }
        for (auto& nb : incoming) {
            auto it = std::find_if(blocks.begin(), blocks.end(),
                                   [&](const SubprogramBlock& b) { return b.name == nb.name; });
            if (it != blocks.end()) {
                it->text = std::move(nb.text);
            } else {
                blocks.push_back(std::move(nb));
            }
        }
        final_source = header;
        for (const auto& b : blocks) {
            final_source += "\n";
            final_source += b.text;
        }
    } else if (mode == "delete_subprogram") {
        if (sub_arg.empty()) {
            return {false, false, make_error_json("mode=delete_subprogram 时必须提供 subprogram 名称。")};
        }
        const std::string existing = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
        std::string header;
        std::vector<SubprogramBlock> blocks;
        split_assembly_blocks(existing, header, blocks);
        const auto prev_n = blocks.size();
        std::erase_if(blocks, [&](const SubprogramBlock& b) { return b.name == sub_arg; });
        if (blocks.size() == prev_n) {
            return {false, false, make_error_json("未找到要删除的子程序“" + sub_arg + "”。")};
        }
        final_source = header;
        for (const auto& b : blocks) {
            final_source += "\n";
            final_source += b.text;
        }
    } else {
        return {false, false, make_error_json("不支持的 mode：" + mode + "（仅支持 replace_all / upsert_subprogram / delete_subprogram）。")};
    }

    const eobjparse::Project backup = doc.raw;
    CodeCommitResult cr;
    const bool ok = commit_assembly_source(doc.raw, asm_idx, final_source, sdk, cr);
    if (!ok) {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "rolledBack", true);
        add_str(m.get(), root, "error", "程序集编译校验失败，已自动回滚，请根据 diagnostics 修正后重试。");
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
    yyjson_mut_obj_add_uint(m.get(), root, "handlersCompiled", cr.handlers_compiled);
    yyjson_mut_obj_add_uint(m.get(), root, "statementsCompiled", cr.statements_compiled);
    yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
    append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_edit_declarations(IdeProjectDoc& doc,
                                             const SdkMetadataIndex& sdk,
                                             const AiHostHooks& hooks,
                                             yyjson_val* args) {
    const std::string kind = lower_ascii(trim_copy(get_arg_str(args, "kind")));
    const std::string mode = lower_ascii(trim_copy(get_arg_str(args, "mode", "replace_all")));
    const std::string src_arg = get_arg_str(args, "source");

    if (kind != "globals" && kind != "datatypes" && kind != "dll" && kind != "constants") {
        return {false, false, make_error_json("无效声明类型 kind（支持 globals / datatypes / dll / constants）。")};
    }
    if (mode != "replace_all" && mode != "append") {
        return {false, false, make_error_json("无效 mode（支持 replace_all / append）。")};
    }

    std::string final_source = src_arg;
    if (mode == "append") {
        std::string existing;
        if (kind == "globals")        existing = ec::core::format_globals_source(doc.raw, &sdk);
        else if (kind == "datatypes") existing = ec::core::format_datatypes_source(doc.raw, &sdk);
        else if (kind == "dll")       existing = ec::core::format_dll_commands_source(doc.raw, &sdk);
        else                          existing = ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant);
        if (!existing.empty() && existing.back() != '\n') existing.push_back('\n');
        final_source = existing + strip_version_header(src_arg);
    }

    const eobjparse::Project backup = doc.raw;
    CodeCommitResult cr;
    bool ok = false;
    if (kind == "globals") {
        ok = commit_globals_source(doc.raw, final_source, sdk, cr);
    } else if (kind == "datatypes") {
        ok = commit_datatypes_source(doc.raw, final_source, sdk, cr);
    } else if (kind == "dll") {
        ok = commit_dll_commands_source(doc.raw, final_source, sdk, cr);
    } else {
        ok = commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, final_source, cr, &sdk);
    }

    if (!ok) {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "rolledBack", true);
        add_str(m.get(), root, "error", "声明表编译校验失败，已自动回滚。");
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "kind", kind);
    yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
    append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_bind_event(IdeProjectDoc& doc,
                                      const SdkMetadataIndex& sdk,
                                      const AiHostHooks& hooks,
                                      yyjson_val* args) {
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    const std::string component = trim_copy(get_arg_str(args, "component"));
    const std::string event_req = trim_copy(get_arg_str(args, "event"));
    if (event_req.empty()) {
        return {false, false, make_error_json("请提供要绑定的事件名称（event，例如“被单击”或“创建完毕”）。")};
    }

    const eobjparse::Project backup = doc.raw;
    const auto uinfo = eobjparse::universal::describe(doc.raw.resource.forms[form_idx]);
    const bool is_uni = uinfo.id != 0;
    if (is_uni) {
        (void)sync_universal_form(doc.raw, form_idx, sdk);
    }

    size_t asm_idx = std::string::npos;
    if (!ensure_form_assembly(doc.raw, form_idx, asm_idx) || asm_idx >= doc.raw.program.assemblies.size()) {
        doc.raw = backup;
        return {false, false, make_error_json("无法为目标窗体定位或创建配套窗口程序集。")};
    }

    const auto& form = doc.raw.resource.forms[form_idx];
    const std::string asm_source = ec::core::format_assembly_source(doc.raw, asm_idx, &sdk);
    const bool target_is_form = component.empty() || component == form.name;

    std::string unit_name = target_is_form ? form.name : component;
    UnitEventOption chosen;
    bool found_event = false;

    if (is_uni && target_is_form) {
        for (const auto& fe : eobjparse::universal::form_events(uinfo.page)) {
            if (fe.name == event_req || fe.key == event_req) {
                chosen.name = std::string(fe.name);
                chosen.return_type = fe.veto ? edk::abi::Raw(edk::abi::SystemDataType::Bool) : 0u;
                found_event = true;
                break;
            }
        }
        if (!found_event) {
            std::string avail;
            for (const auto& fe : eobjparse::universal::form_events(uinfo.page)) {
                if (!avail.empty()) avail += "、";
                avail += fe.name;
            }
            doc.raw = backup;
            return {false, false, make_error_json("该全平台" + std::string(uinfo.page ? "页面" : "窗口") +
                                                  "不支持事件“" + event_req + "”（可选：" + avail + "）。")};
        }
    } else if (is_uni) {
        const auto ctrls = universal_controls(doc.raw, &sdk);
        uint32_t data_type = 0;
        bool ctrl_found = false;
        for (const auto& c : ctrls) {
            if (c.window == form.name && (c.name == component || c.key == component)) {
                unit_name = c.name;
                data_type = c.type;
                ctrl_found = true;
                break;
            }
        }
        if (!ctrl_found) {
            // 回退检查 form.units
            for (size_t ui = 1; ui < form.units.size(); ++ui) {
                if (form.units[ui].name == component) {
                    unit_name = form.units[ui].name;
                    data_type = form.units[ui].dataType;
                    ctrl_found = true;
                    break;
                }
            }
        }
        if (!ctrl_found) {
            doc.raw = backup;
            return {false, false, make_error_json("在“" + form.name + "”中未找到名为“" + component + "”的组件。")};
        }
        const auto opts = collect_unit_events(sdk, data_type, unit_name, asm_source);
        const auto* tm = sdk.find_type_by_id(data_type);
        for (const auto& o : opts) {
            if (o.is_separator) continue;
            if (o.name == event_req) {
                chosen = o;
                found_event = true;
                break;
            }
        }
        if (!found_event && tm) {
            // 也支持按 AlGUI 英文事件 key 匹配（例如 "click" -> "被单击"）
            for (size_t ei = 0; ei < tm->events.size(); ++ei) {
                if (!tm->events[ei].key.empty() && tm->events[ei].key == event_req) {
                    for (const auto& o : opts) {
                        if (!o.is_separator && o.name == tm->events[ei].name) {
                            chosen = o;
                            found_event = true;
                            break;
                        }
                    }
                    break;
                }
            }
        }
        if (!found_event) {
            if (tm && !opts.empty()) {
                std::string avail;
                for (const auto& o : opts) {
                    if (o.is_separator) continue;
                    if (!avail.empty()) avail += "、";
                    avail += o.name;
                }
                doc.raw = backup;
                return {false, false, make_error_json("组件“" + unit_name + "”不支持事件“" + event_req +
                                                      "”（可选：" + avail + "）。")};
            }
            // 无完整元数据时的兜底（无参事件）
            chosen.name = event_req;
            found_event = true;
        }
    } else {
        // Win32 传统窗体
        const eobjparse::sections::FormUnit* unit = nullptr;
        if (target_is_form && !form.units.empty()) {
            unit = &form.units.front();
            unit_name = form.name;
        } else {
            for (const auto& u : form.units) {
                if (u.name == component) {
                    unit = &u;
                    unit_name = u.name;
                    break;
                }
            }
        }
        if (!unit) {
            doc.raw = backup;
            return {false, false, make_error_json("在窗体“" + form.name + "”中未找到组件“" + component + "”。")};
        }
        const auto opts = collect_unit_events(sdk, unit->dataType, unit_name, asm_source);
        for (const auto& o : opts) {
            if (!o.is_separator && o.name == event_req) {
                chosen = o;
                found_event = true;
                break;
            }
        }
        if (!found_event) {
            std::string avail;
            for (const auto& o : opts) {
                if (o.is_separator) continue;
                if (!avail.empty()) avail += "、";
                avail += o.name;
            }
            doc.raw = backup;
            return {false, false, make_error_json("Win32 组件“" + unit_name + "”未匹配事件“" + event_req +
                                                  "”（可选：" + avail + "）。")};
        }
    }

    const std::string handler_name = event_handler_name(unit_name, chosen.name);
    if (source_has_subprogram(asm_source, handler_name)) {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_bool(m.get(), root, "alreadyExists", true);
        add_str(m.get(), root, "handlerName", handler_name);
        yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
        add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
        return {true, false, dump_mut_doc(m.get())};
    }

    const std::string stub = build_event_handler_sub_source(unit_name, chosen, sdk);
    std::string updated_source = asm_source;
    if (!updated_source.empty() && updated_source.back() != '\n') updated_source.push_back('\n');
    updated_source += stub;

    CodeCommitResult cr;
    if (!commit_assembly_source(doc.raw, asm_idx, updated_source, sdk, cr)) {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        add_str(m.get(), root, "error", "生成事件子程序后提交编译失败。");
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    }

    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_bool(m.get(), root, "created", true);
    add_str(m.get(), root, "handlerName", handler_name);
    yyjson_mut_obj_add_uint(m.get(), root, "assemblyIndex", asm_idx);
    add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
    add_str(m.get(), root, "generatedStub", trim_copy(stub));
    return {true, true, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_ensure_support_library(IdeProjectDoc& doc,
                                                  const SdkMetadataIndex& sdk,
                                                  const AiWorkspaceKnowledge& kb,
                                                  const AiHostHooks& hooks,
                                                  yyjson_val* args) {
    std::string stem = trim_copy(get_arg_str(args, "library"));
    if (stem.empty()) stem = trim_copy(get_arg_str(args, "stem"));
    std::string action = lower_ascii(trim_copy(get_arg_str(args, "action")));
    if (action.empty()) action = stem.empty() ? "list" : "enable";

    auto attach_lib_skill = [&](yyjson_mut_doc* m, yyjson_mut_val* root, std::string_view lib_stem) {
        if (const AiSkillEntry* sk = find_skill_for_library(kb, lib_stem)) {
            yyjson_mut_obj_add_bool(m, root, "hasSkill", true);
            add_str(m, root, "skillName", sk->name);
            if (!sk->description.empty()) add_str(m, root, "skillDescription", sk->description);
            add_str(m, root, "hint",
                    "该支持库自带避坑技能，请调用 read_skill(\"" + sk->name + "\") 查看生命周期、模板与常见陷阱。");
        }
    };

    if (action == "list") {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);

        yyjson_mut_val* enabled = yyjson_mut_obj_add_arr(m.get(), root, "enabled");
        for (size_t i = 0; i < doc.raw.program.libraries.size(); ++i) {
            const auto& l = doc.raw.program.libraries[i];
            yyjson_mut_val* lo = yyjson_mut_arr_add_obj(m.get(), enabled);
            yyjson_mut_obj_add_uint(m.get(), lo, "slot", i);
            add_str(m.get(), lo, "file", l.file);
            add_str(m.get(), lo, "name", l.name);
            if (const AiSkillEntry* sk = find_skill_for_library(kb, l.file)) {
                add_str(m.get(), lo, "skillName", sk->name);
            }
        }
        yyjson_mut_val* avail = yyjson_mut_obj_add_arr(m.get(), root, "available");
        if (hooks.list_available_libraries) {
            for (const auto& s : hooks.list_available_libraries()) {
                yyjson_mut_arr_add_strncpy(m.get(), avail, s.data(), s.size());
            }
        }
        yyjson_mut_val* with_skills = yyjson_mut_obj_add_arr(m.get(), root, "librariesWithSkills");
        for (const auto& s : kb.skills) {
            if (!s.library_stem.empty()) {
                yyjson_mut_arr_add_strncpy(m.get(), with_skills, s.library_stem.data(), s.library_stem.size());
            }
        }
        return {true, false, dump_mut_doc(m.get())};
    }

    if (action == "enable") {
        if (stem.empty()) return {false, false, make_error_json("请提供要启用的支持库短名（library）。")};
        const std::string norm = normalize_core_aware_lib_stem(stem);
        for (size_t i = 0; i < doc.raw.program.libraries.size(); ++i) {
            if (normalize_core_aware_lib_stem(doc.raw.program.libraries[i].file) == norm ||
                sdk.matches_library(static_cast<uint16_t>(i), norm)) {
                MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
                yyjson_mut_val* root = yyjson_mut_obj(m.get());
                yyjson_mut_doc_set_root(m.get(), root);
                yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
                yyjson_mut_obj_add_bool(m.get(), root, "alreadyEnabled", true);
                add_str(m.get(), root, "library", norm);
                attach_lib_skill(m.get(), root, norm);
                return {true, false, dump_mut_doc(m.get())};
            }
        }
        if (!hooks.enable_library) {
            return {false, false, make_error_json("当前宿主未挂载动态启用支持库回调，无法自动启用“" + norm + "”。")};
        }
        std::string err;
        if (!hooks.enable_library(norm, err)) {
            return {false, false, make_error_json(err.empty() ? ("启用支持库失败：" + norm) : err)};
        }
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_bool(m.get(), root, "enabled", true);
        add_str(m.get(), root, "library", norm);
        attach_lib_skill(m.get(), root, norm);
        return {true, true, dump_mut_doc(m.get())};
    }

    return {false, false, make_error_json("不支持的 action：" + action + "（仅支持 list / enable）。")};
}

AiToolExecutionResult tool_check_project(IdeProjectDoc& doc,
                                         const SdkMetadataIndex& sdk,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args) {
    const bool run_ext = get_arg_bool(args, "run_external").value_or(true);

    struct CheckIssue {
        bool        is_error = true;
        std::string file;
        int32_t     line = 0;
        std::string code;
        std::string sub;
        std::string message;
    };
    std::vector<CheckIssue> issues;
    std::optional<IdeProjectDoc> doc_copy;

    // 阶段 1：仅在宿主 UI 线程内完成快速内存校验与只读快照拷贝，不阻塞 UI 线程与停止按钮。
    run_in_host(hooks, [&] {
        eobjparse::Project scratch = doc.raw;
        const auto visible = compute_program_tree_assembly_visibility(scratch);

        auto push_issue = [&](bool is_error, std::string_view file, int32_t line,
                              std::string_view code, std::string_view sub, std::string_view msg) {
            issues.push_back({is_error, std::string(file), line, std::string(code),
                              std::string(sub), std::string(msg)});
        };

        if (const std::string fterr = eobjparse::universal::form_target_error(scratch.resource, scratch.systemInfo.target);
            !fterr.empty()) {
            push_issue(true, "project", 0, "UI001", "", fterr);
        }

        for (size_t fi = 0; fi < scratch.resource.forms.size(); ++fi) {
            const auto& f = scratch.resource.forms[fi];
            if (!eobjparse::universal::is_form(f)) continue;
            const auto* lc = eobjparse::universal::layout(scratch.resource, f);
            if (!lc) {
                push_issue(true, f.name, 0, "UI002", "", "全平台页面/窗口缺少布局资源。");
                continue;
            }
            std::string verr;
            if (!validate_universal_layout_json(lc->decodedValue.text, scratch, f.name, verr)) {
                push_issue(true, f.name, 0, "UI003", "", verr);
            }
        }

        for (size_t ai = 0; ai < scratch.program.assemblies.size(); ++ai) {
            if (ai < visible.size() && !visible[ai]) continue;
            const std::string asm_name = scratch.program.assemblies[ai].name;
            const std::string src = ec::core::format_assembly_source(scratch, ai, &sdk);
            CodeCommitResult cr;
            (void)commit_assembly_source(scratch, ai, src, sdk, cr);
            for (const auto& d : cr.diagnostics) {
                push_issue(d.kind == 0, asm_name, d.line, d.code, d.sub_name, d.message);
            }
        }

        if (run_ext && hooks.run_external_check) {
            doc_copy = doc;
        }
    });

    // 阶段 2：在 run_in_host 外部（工作线程）调用外部 easycl check，避免冻结 UI 线程。
    std::string ext_summary;
    if (run_ext && hooks.run_external_check && doc_copy.has_value()) {
        std::vector<BuildDiagnostic> ext_diags;
        hooks.run_external_check(*doc_copy, ext_diags, ext_summary);
        for (const auto& d : ext_diags) {
            if (d.kind == 0) {
                issues.push_back({true, d.file, d.line, d.code, {}, d.message});
            } else if (d.kind == 1) {
                issues.push_back({false, d.file, d.line, d.code, {}, d.message});
            }
        }
    }

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_val* err_arr = yyjson_mut_obj_add_arr(m.get(), root, "errors");
    yyjson_mut_val* warn_arr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
    size_t error_count = 0;
    size_t warning_count = 0;
    for (const auto& it : issues) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), it.is_error ? err_arr : warn_arr);
        add_str(m.get(), o, "file", it.file);
        yyjson_mut_obj_add_int(m.get(), o, "line", it.line);
        add_str(m.get(), o, "code", it.code);
        if (!it.sub.empty()) add_str(m.get(), o, "subprogram", it.sub);
        add_str(m.get(), o, "message", it.message);
        if (it.is_error) ++error_count;
        else ++warning_count;
    }

    yyjson_mut_obj_add_bool(m.get(), root, "ok", error_count == 0);
    yyjson_mut_obj_add_uint(m.get(), root, "errorCount", error_count);
    yyjson_mut_obj_add_uint(m.get(), root, "warningCount", warning_count);
    if (!ext_summary.empty()) add_str(m.get(), root, "externalSummary", ext_summary);
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_capture_designer_preview(IdeProjectDoc& doc,
                                                    const AiHostHooks& hooks,
                                                    yyjson_val* args) {
    size_t form_idx = 0;
    std::string err;
    if (!resolve_form_index(doc.raw, args, form_idx, true, err)) return {false, false, make_error_json(err)};

    if (!hooks.capture_designer_preview) {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "available", false);
        add_str(m.get(), root, "message", "当前未开启可视化设计器宿主，无法截取预览图（可继续用 read_form_ui 与 check_project 验证）。");
        return {false, false, dump_mut_doc(m.get())};
    }

    std::string png_path, cap_err;
    int w = 0, h = 0;
    if (!hooks.capture_designer_preview(form_idx, png_path, w, h, cap_err)) {
        return {false, false, make_error_json(cap_err.empty() ? "截取设计器预览图失败。" : cap_err)};
    }
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "formIndex", form_idx);
    add_str(m.get(), root, "formName", doc.raw.resource.forms[form_idx].name);
    add_str(m.get(), root, "pngPath", png_path);
    yyjson_mut_obj_add_int(m.get(), root, "width", w);
    yyjson_mut_obj_add_int(m.get(), root, "height", h);
    return {true, false, dump_mut_doc(m.get())};
}

fs::path resolve_ai_project_dir(const std::string& project_path_utf8) {
    if (project_path_utf8.empty()) return {};
    const fs::path pp = utf8_to_fs_path(project_path_utf8);
    std::error_code ec;
    if (fs::is_directory(pp, ec)) return pp;
    if (fs::is_regular_file(pp, ec)) return pp.has_parent_path() ? pp.parent_path() : fs::path{};
    if (pp.has_extension() && pp.has_parent_path()) return pp.parent_path();
    return pp;
}

std::string normalize_rel_project_path(std::string_view raw) {
    std::string p = trim_copy(raw);
    for (char& ch : p) {
        if (ch == '\\') ch = '/';
    }
    while (p.starts_with("./")) p.erase(0, 2);
    return p;
}

std::string extract_declared_assembly_name(std::string_view src) {
    size_t pos = 0;
    while (pos < src.size()) {
        size_t nl = src.find('\n', pos);
        if (nl == std::string_view::npos) nl = src.size();
        std::string line = trim_copy(src.substr(pos, nl - pos));
        pos = (nl < src.size()) ? (nl + 1) : nl;
        constexpr std::string_view kHdr = ".程序集";
        if (line.starts_with(kHdr)) {
            std::string rest = trim_copy(std::string_view(line).substr(kHdr.size()));
            if (rest.empty() || rest.starts_with("变量")) continue;
            const size_t comma = rest.find(',');
            if (comma != std::string::npos) rest.resize(comma);
            return trim_copy(rest);
        }
    }
    return {};
}

bool is_safe_ai_text_asset_rel_path(std::string_view rel) {
    if (rel.empty() || !easy_lang::is_safe_project_rel_path(rel)) return false;
    const std::string low = lower_ascii(rel);
    if (low.starts_with(".easy/") || low == ".easy" || low.starts_with(".git/") || low == ".git") {
        return false;
    }
    static constexpr std::string_view kAllowedExts[] = {
        ".txt", ".json", ".jsonc", ".md", ".css", ".xml", ".csv", ".ini",
        ".yaml", ".yml", ".svg", ".html", ".htm", ".js", ".ts", ".toml",
        ".conf", ".cfg", ".sql",
    };
    for (std::string_view ext : kAllowedExts) {
        if (low.ends_with(ext)) return true;
    }
    return false;
}

std::string strip_dollar_prefix(std::string_view s) {
    std::string out = trim_copy(s);
    if (!out.empty() && out.front() == '$') out.erase(0, 1);
    return out;
}

std::string module_leaf_name(std::string_view p) {
    std::string s = strip_dollar_prefix(p);
    for (char& c : s) if (c == '\\') c = '/';
    const size_t sl = s.rfind('/');
    return (sl == std::string::npos) ? s : s.substr(sl + 1);
}

std::vector<AiLocalModuleInfo> collect_local_modules_for_ai(const IdeProjectDoc& doc, const AiHostHooks& hooks) {
    if (hooks.list_local_modules) {
        return hooks.list_local_modules();
    }
    std::vector<AiLocalModuleInfo> out;
    const auto dirs = collect_module_search_dirs({});
    const auto entries = scan_local_ec_modules(dirs, doc.module_passwords, /*index_symbols=*/false);
    std::unordered_set<std::string> ref_stems;
    std::unordered_set<std::string> ref_leaves;
    for (const auto& mr : doc.raw.moduleRecords.modules) {
        if (!mr.name.empty()) ref_stems.insert(lower_ascii(normalize_module_stem_for_match(mr.name)));
        const std::string lf = lower_ascii(module_leaf_name(mr.path));
        if (!lf.empty()) {
            ref_leaves.insert(lf);
            ref_stems.insert(lower_ascii(normalize_module_stem_for_match(lf)));
        }
    }
    out.reserve(entries.size());
    for (const auto& e : entries) {
        AiLocalModuleInfo item;
        item.name = e.display_name;
        item.file_name = e.file_name;
        item.path = e.path;
        item.version = e.version;
        item.encrypted = e.encrypted;
        item.is_legacy = e.is_legacy;
        const std::string lf = lower_ascii(e.file_name);
        const std::string st = lower_ascii(normalize_module_stem_for_match(e.display_name.empty() ? e.file_name : e.display_name));
        item.referenced = (ref_leaves.count(lf) != 0u) || (!st.empty() && ref_stems.count(st) != 0u);
        out.push_back(std::move(item));
    }
    return out;
}

size_t find_referenced_module_index_for_ai(const eobjparse::Project& raw, std::string_view spec) {
    const std::string cleaned = strip_dollar_prefix(spec);
    if (cleaned.empty()) return std::string::npos;
    const std::string want_low = lower_ascii(cleaned);
    const std::string want_leaf = lower_ascii(module_leaf_name(cleaned));
    const std::string want_stem = lower_ascii(normalize_module_stem_for_match(cleaned));
    const auto& mods = raw.moduleRecords.modules;
    for (size_t i = 0; i < mods.size(); ++i) {
        const std::string p_low = lower_ascii(strip_dollar_prefix(mods[i].path));
        const std::string n_low = lower_ascii(mods[i].name);
        const std::string l_low = lower_ascii(module_leaf_name(mods[i].path));
        if (p_low == want_low || n_low == want_low || (!want_leaf.empty() && l_low == want_leaf)) {
            return i;
        }
    }
    if (!want_stem.empty()) {
        for (size_t i = 0; i < mods.size(); ++i) {
            const std::string ns = lower_ascii(normalize_module_stem_for_match(mods[i].name));
            const std::string ps = lower_ascii(normalize_module_stem_for_match(module_leaf_name(mods[i].path)));
            if ((!ns.empty() && ns == want_stem) || (!ps.empty() && ps == want_stem)) {
                return i;
            }
        }
    }
    return std::string::npos;
}

bool resolve_local_module_path_for_ai(const IdeProjectDoc& doc, const AiHostHooks& hooks,
                                      std::string_view spec, std::string& out_path, std::string& out_name) {
    const std::string cleaned = strip_dollar_prefix(spec);
    if (cleaned.empty()) return false;
    std::error_code ec;
    const fs::path direct = utf8_to_fs_path(cleaned);
    if (fs::is_regular_file(direct, ec) && !ec) {
        out_path = fs_path_to_utf8(fs::weakly_canonical(direct, ec));
        if (ec || out_path.empty()) out_path = fs_path_to_utf8(direct);
        out_name = fs_path_to_utf8(direct.stem());
        return true;
    }
    const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
    if (!pdir.empty()) {
        const fs::path rel_cand = pdir / direct;
        if (fs::is_regular_file(rel_cand, ec) && !ec) {
            out_path = fs_path_to_utf8(fs::weakly_canonical(rel_cand, ec));
            if (ec || out_path.empty()) out_path = fs_path_to_utf8(rel_cand);
            out_name = fs_path_to_utf8(rel_cand.stem());
            return true;
        }
    }
    const auto locals = collect_local_modules_for_ai(doc, hooks);
    const std::string want_low = lower_ascii(cleaned);
    const std::string want_leaf = lower_ascii(module_leaf_name(cleaned));
    const std::string want_stem = lower_ascii(normalize_module_stem_for_match(cleaned));

    const AiLocalModuleInfo* best = nullptr;
    int best_rank = -1;
    std::vector<uint32_t> best_ver;
    for (const auto& m : locals) {
        int rank = -1;
        const std::string p_low = lower_ascii(m.path);
        const std::string f_low = lower_ascii(m.file_name);
        const std::string n_low = lower_ascii(m.name);
        const std::string s_low = lower_ascii(normalize_module_stem_for_match(m.name.empty() ? m.file_name : m.name));
        const std::string sf_low = lower_ascii(normalize_module_stem_for_match(m.file_name));
        if (p_low == want_low || f_low == want_leaf || f_low == want_low) {
            rank = 4;
        } else if (!n_low.empty() && n_low == want_low) {
            rank = 3;
        } else if (!want_stem.empty() && (s_low == want_stem || sf_low == want_stem)) {
            rank = 2;
        } else if (contains_ci(m.name, cleaned) || contains_ci(m.file_name, cleaned)) {
            rank = 1;
        }
        if (rank < 0) continue;
        const auto ver = extract_module_version_tuple(m.file_name.empty() ? m.path : m.file_name);
        if (!best || rank > best_rank || (rank == best_rank && ver > best_ver)) {
            best = &m;
            best_rank = rank;
            best_ver = ver;
        }
    }
    if (!best) return false;
    out_path = best->path;
    out_name = !best->name.empty() ? best->name : best->file_name;
    return true;
}

bool add_module_for_ai(IdeProjectDoc& doc, const AiHostHooks& hooks,
                       const std::string& spec, const std::string& password,
                       std::string& out_name, std::string& out_path,
                       bool& out_already_ref, std::string& out_err) {
    out_already_ref = false;
    if (const size_t existing = find_referenced_module_index_for_ai(doc.raw, spec); existing != std::string::npos) {
        out_already_ref = true;
        out_name = doc.raw.moduleRecords.modules[existing].name;
        out_path = doc.raw.moduleRecords.modules[existing].path;
        return true;
    }
    if (hooks.add_module) {
        if (!hooks.add_module(spec, password, out_name, out_path, out_err)) {
            return false;
        }
        return true;
    }
    std::string resolved_path, resolved_name;
    if (!resolve_local_module_path_for_ai(doc, hooks, spec, resolved_path, resolved_name)) {
        out_err = "未在本地模块目录找到匹配的 .ec 模块：" + spec + "（请先调用 manage_module(action=\"list_local\") 查看可用模块）。";
        return false;
    }
    if (const size_t existing = find_referenced_module_index_for_ai(doc.raw, resolved_path); existing != std::string::npos) {
        out_already_ref = true;
        out_name = doc.raw.moduleRecords.modules[existing].name;
        out_path = doc.raw.moduleRecords.modules[existing].path;
        return true;
    }
    const std::string pw = !password.empty() ? password : lookup_module_password(doc, resolved_path, resolved_name);
    if (!add_module_reference(doc.raw, resolved_path, pw, out_err)) {
        return false;
    }
    if (!pw.empty()) remember_module_password(doc, resolved_path, pw);
    doc.dirty = true;
    if (!doc.raw.moduleRecords.modules.empty()) {
        out_name = doc.raw.moduleRecords.modules.back().name;
        out_path = doc.raw.moduleRecords.modules.back().path;
    } else {
        out_name = resolved_name;
        out_path = resolved_path;
    }
    if (hooks.on_project_mutated) hooks.on_project_mutated();
    return true;
}

bool remove_module_for_ai(IdeProjectDoc& doc, const AiHostHooks& hooks,
                          const std::string& spec, std::string& out_name, std::string& out_err) {
    if (hooks.remove_module) {
        return hooks.remove_module(spec, out_name, out_err);
    }
    const size_t idx = find_referenced_module_index_for_ai(doc.raw, spec);
    if (idx == std::string::npos) {
        out_err = "当前工程未引用匹配的易模块：" + spec;
        return false;
    }
    out_name = !doc.raw.moduleRecords.modules[idx].name.empty()
        ? doc.raw.moduleRecords.modules[idx].name
        : doc.raw.moduleRecords.modules[idx].path;
    const std::string removed_path = doc.raw.moduleRecords.modules[idx].path;
    if (!remove_module_reference(doc.raw, idx, out_err)) {
        return false;
    }
    remember_module_password(doc, removed_path, "");
    doc.dirty = true;
    if (hooks.on_project_mutated) hooks.on_project_mutated();
    return true;
}

AiToolExecutionResult tool_manage_module(IdeProjectDoc& doc,
                                         const AiHostHooks& hooks,
                                         yyjson_val* args) {
    const std::string action = lower_ascii(get_arg_str(args, "action", "list_referenced"));
    const std::string mod_spec = trim_copy(get_arg_str(args, "module"));
    const std::string query = trim_copy(get_arg_str(args, "query"));
    const std::string password = get_arg_str(args, "password");

    if (action == "list_local") {
        const auto locals = collect_local_modules_for_ai(doc, hooks);
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "modules");
        size_t count = 0;
        for (const auto& item : locals) {
            if (!query.empty() && !contains_ci(item.name, query) && !contains_ci(item.file_name, query)) {
                continue;
            }
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
            add_str(m.get(), o, "name", item.name);
            add_str(m.get(), o, "fileName", item.file_name);
            add_str(m.get(), o, "path", item.path);
            if (!item.version.empty()) add_str(m.get(), o, "version", item.version);
            yyjson_mut_obj_add_bool(m.get(), o, "encrypted", item.encrypted);
            yyjson_mut_obj_add_bool(m.get(), o, "referenced", item.referenced);
            yyjson_mut_obj_add_bool(m.get(), o, "isLegacy", item.is_legacy);
            ++count;
        }
        yyjson_mut_obj_add_uint(m.get(), root, "count", count);
        return {true, false, dump_mut_doc(m.get())};
    }

    if (action == "list_referenced") {
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "modules");
        const auto& mods = doc.raw.moduleRecords.modules;
        for (size_t i = 0; i < mods.size(); ++i) {
            yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
            yyjson_mut_obj_add_uint(m.get(), o, "index", i);
            add_str(m.get(), o, "name", mods[i].name);
            add_str(m.get(), o, "path", mods[i].path);
            yyjson_mut_obj_add_bool(m.get(), o, "reexport", (mods[i].flags & 1u) != 0u);
            const std::string resolved = resolve_module_reference_path(mods[i].path, doc.path_utf8, {});
            if (!resolved.empty()) add_str(m.get(), o, "resolvedPath", resolved);
            yyjson_mut_obj_add_bool(m.get(), o, "existsOnDisk", !resolved.empty());
        }
        yyjson_mut_obj_add_uint(m.get(), root, "count", mods.size());
        return {true, false, dump_mut_doc(m.get())};
    }

    if (action == "add") {
        if (mod_spec.empty()) return {false, false, make_error_json("action=add 时必须提供 module（模块名、文件名或 .ec 路径）。")};
        std::string out_name, out_path, err;
        bool already_ref = false;
        if (!add_module_for_ai(doc, hooks, mod_spec, password, out_name, out_path, already_ref, err)) {
            return {false, false, make_error_json(err.empty() ? "添加易模块引用失败。" : err)};
        }
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        yyjson_mut_obj_add_bool(m.get(), root, "alreadyReferenced", already_ref);
        add_str(m.get(), root, "name", out_name);
        add_str(m.get(), root, "path", out_path);
        return {true, !already_ref, dump_mut_doc(m.get())};
    }

    if (action == "remove") {
        if (mod_spec.empty()) return {false, false, make_error_json("action=remove 时必须提供 module（模块名或路径）。")};
        std::string out_name, err;
        if (!remove_module_for_ai(doc, hooks, mod_spec, out_name, err)) {
            return {false, false, make_error_json(err.empty() ? "移除易模块引用失败。" : err)};
        }
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "removed", out_name);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (action == "reload") {
        if (mod_spec.empty()) {
            return {false, false, make_error_json("action=reload 时必须提供 module（模块名或路径）。")};
        }
        std::string out_name, err;
        bool changed = false;
        if (hooks.reload_module) {
            if (!hooks.reload_module(mod_spec, password, out_name, changed, err)) {
                return {false, false, make_error_json(err.empty() ? "重载易模块失败。" : err)};
            }
        } else {
            const size_t idx = find_referenced_module_index_for_ai(doc.raw, mod_spec);
            if (idx == std::string::npos) {
                return {false, false, make_error_json("当前工程未引用匹配的易模块：" + mod_spec)};
            }
            ModuleRefreshResult rres;
            if (!refresh_module_reference(doc, idx, password, rres, err, {})) {
                return {false, false, make_error_json(err.empty() ? "重载易模块失败。" : err)};
            }
            out_name = !rres.summary.name.empty() ? rres.summary.name : doc.raw.moduleRecords.modules[idx].name;
            changed = rres.changed;
            if (hooks.on_project_mutated) hooks.on_project_mutated();
        }
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "name", out_name);
        yyjson_mut_obj_add_bool(m.get(), root, "changed", changed);
        return {true, changed, dump_mut_doc(m.get())};
    }

    return {false, false, make_error_json("不支持的 action：" + action + "（仅支持 list_local / list_referenced / add / remove / reload）。")};
}

std::string synthesize_live_eproj_json(const IdeProjectDoc& doc) {
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_str(m.get(), root, "standard", "e26");
    add_str(m.get(), root, "name",
            doc.raw.userInfo.programName.empty() ? std::string("未命名工程") : doc.raw.userInfo.programName);
    add_str(m.get(), root, "target", compile_target_name(doc.raw.systemInfo.target));
    if (!doc.raw.userInfo.author.empty()) add_str(m.get(), root, "author", doc.raw.userInfo.author);
    if (!doc.raw.userInfo.programDescription.empty()) add_str(m.get(), root, "description", doc.raw.userInfo.programDescription);

    yyjson_mut_val* ver = yyjson_mut_obj_add_obj(m.get(), root, "version");
    yyjson_mut_obj_add_uint(m.get(), ver, "major", doc.raw.userInfo.major);
    yyjson_mut_obj_add_uint(m.get(), ver, "minor", doc.raw.userInfo.minor);
    yyjson_mut_obj_add_uint(m.get(), ver, "build", doc.raw.userInfo.build);
    yyjson_mut_obj_add_uint(m.get(), ver, "revision", doc.raw.userInfo.revision);

    yyjson_mut_val* libs = yyjson_mut_obj_add_arr(m.get(), root, "libraries");
    std::unordered_set<std::string> seen_libs;
    for (const auto& lib : doc.raw.program.libraries) {
        std::string stem = lib.file;
        if (const size_t dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
        const std::string low = lower_ascii(stem);
        if (!low.empty() && seen_libs.insert(low).second) {
            yyjson_mut_arr_add_strcpy(m.get(), libs, stem.c_str());
        }
    }

    yyjson_mut_val* mods = yyjson_mut_obj_add_arr(m.get(), root, "modules");
    for (const auto& mr : doc.raw.moduleRecords.modules) {
        yyjson_mut_val* mo = yyjson_mut_arr_add_obj(m.get(), mods);
        add_str(m.get(), mo, "name", mr.name);
        add_str(m.get(), mo, "path", mr.path);
        yyjson_mut_obj_add_bool(m.get(), mo, "reExport", (mr.flags & 1u) != 0u);
    }

    char* raw_str = yyjson_mut_write(m.get(), YYJSON_WRITE_PRETTY, nullptr);
    if (!raw_str) return "{}";
    std::string out(raw_str);
    std::free(raw_str);
    return out;
}

bool format_universal_form_to_ui_dsl(const eobjparse::Project& proj, size_t form_idx,
                                     std::string& out_dsl, std::string& out_err) {
    if (form_idx >= proj.resource.forms.size()) return false;
    const auto& form = proj.resource.forms[form_idx];
    const auto* lc = eobjparse::universal::layout(proj.resource, form);
    const auto* sc = eobjparse::universal::style(proj.resource, form);

    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);

    int64_t ver = 1;
    yyjson_mut_val* win_val = nullptr;
    if (lc && !lc->decodedValue.text.empty()) {
        constexpr yyjson_read_flag kJsonc = YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
        DocPtr ld(yyjson_read_opts(const_cast<char*>(lc->decodedValue.text.data()),
                                   lc->decodedValue.text.size(), kJsonc, nullptr, nullptr),
                  &yyjson_doc_free);
        if (ld && yyjson_is_obj(yyjson_doc_get_root(ld.get()))) {
            yyjson_val* lr = yyjson_doc_get_root(ld.get());
            if (yyjson_val* lv = yyjson_obj_get(lr, "version"); yyjson_is_int(lv)) ver = yyjson_get_sint(lv);
            if (yyjson_val* lw = yyjson_obj_get(lr, "window"); yyjson_is_obj(lw)) {
                win_val = yyjson_val_mut_copy(mdoc.get(), lw);
            }
        }
    }
    if (!win_val) {
        win_val = yyjson_mut_obj(mdoc.get());
        add_str(mdoc.get(), win_val, "title", form.name);
        yyjson_mut_obj_add_int(mdoc.get(), win_val, "width", form.units.empty() ? 400 : form.units.front().width);
        yyjson_mut_obj_add_int(mdoc.get(), win_val, "height", form.units.empty() ? 280 : form.units.front().height);
        yyjson_mut_obj_add_arr(mdoc.get(), win_val, "children");
    }
    yyjson_mut_obj_add_int(mdoc.get(), root, "version", ver);
    yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "algui");
    yyjson_mut_obj_add_str(mdoc.get(), root, "kind",
                           eobjparse::universal::is_page(form) ? "algui_page" : "algui_window");
    add_str(mdoc.get(), root, "name", form.name);
    if (sc && !sc->decodedValue.text.empty()) {
        add_str(mdoc.get(), root, "styleCss", sc->decodedValue.text);
    }
    yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_val);

    const std::string combined = dump_mut_doc(mdoc.get());
    easy_lang::UiConvertOptions uopts;
    uopts.pretty = true;
    uopts.default_backend = "algui";
    const auto conv = easy_lang::json_to_eui(combined, uopts);
    if (!conv.ok) {
        out_err = conv.error;
        return false;
    }
    out_dsl = conv.output;
    return true;
}

AiToolExecutionResult tool_list_project_files(const IdeProjectDoc& doc) {
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_val* files = yyjson_mut_obj_add_arr(m.get(), root, "files");

    std::unordered_set<std::string> seen;
    auto push_file = [&](const std::string& path, const char* kind, const std::string& label = {}) {
        if (!seen.insert(path).second) return;
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), files);
        add_str(m.get(), o, "path", path);
        add_str(m.get(), o, "kind", kind);
        if (!label.empty()) add_str(m.get(), o, "name", label);
    };

    // 1) 始终列出工程清单 *.eproj（已保存工程取真实文件名，未保存工程提供逻辑清单名）
    const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
    std::string manifest_name;
    if (!doc.path_utf8.empty()) {
        const fs::path pp = utf8_to_fs_path(doc.path_utf8);
        if (lower_ascii(fs_path_to_utf8(pp.extension())) == ".eproj") {
            manifest_name = fs_path_to_utf8(pp.filename());
        }
    }
    if (manifest_name.empty() && !pdir.empty()) {
        std::error_code ec0;
        const fs::path resolved_manifest = resolve_ez_manifest_path(pdir);
        if (!resolved_manifest.empty() && fs::is_regular_file(resolved_manifest, ec0)) {
            manifest_name = fs_path_to_utf8(resolved_manifest.filename());
        }
    }
    if (manifest_name.empty()) {
        const std::string base = is_safe_leaf_utf8(doc.raw.userInfo.programName)
            ? doc.raw.userInfo.programName : std::string("project");
        manifest_name = base + ".eproj";
    }
    push_file(manifest_name, "project_manifest", doc.raw.userInfo.programName);

    for (const auto& f : doc.raw.resource.forms) {
        push_file("src/" + f.name + ".ui.ez",
                  eobjparse::universal::is_form(f) ? "algui_ui" : "win32_ui", f.name);
        push_file("src/" + f.name + ".win.ez", "window_assembly", f.name);
    }
    const auto vis = compute_program_tree_assembly_visibility(doc.raw);
    for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i) {
        if (i < vis.size() && vis[i] == 0u) continue;
        const auto& a = doc.raw.program.assemblies[i];
        if (a.IsWindow() || a.owner != 0u) {
            std::string stem = a.name;
            for (const auto& f : doc.raw.resource.forms) {
                if (f.id == a.owner) { stem = f.name; break; }
            }
            push_file("src/" + stem + ".win.ez", "window_assembly", a.name);
        } else if (a.IsClass()) {
            push_file("src/" + a.name + ".cls.ez", "class_module", a.name);
        } else {
            push_file("src/" + a.name + ".ez", "assembly", a.name);
        }
    }
    push_file("src/globals.global.ez", "globals");
    push_file("src/types.type.ez", "datatypes");
    push_file("src/extern.extern.ez", "dll");
    push_file("src/consts.const.ez", "constants");

    // 若工程已保存到磁盘，补充列出根目录及 assets/ 下的可见文本文件
    std::error_code ec;
    if (!pdir.empty() && fs::is_directory(pdir, ec) && !ec) {
        size_t extra = 0;
        for (fs::directory_iterator it(pdir, ec), end; !ec && it != end && extra < 24; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string fname = fs_path_to_utf8(it->path().filename());
            const std::string low = lower_ascii(fname);
            if (low.ends_with(".eproj") || is_safe_ai_text_asset_rel_path(fname)) {
                push_file(fname, low.ends_with(".eproj") ? "project_manifest" : "disk_text");
                ++extra;
            }
        }
        const fs::path assets_dir = pdir / "assets";
        if (fs::is_directory(assets_dir, ec) && !ec) {
            size_t asset_cnt = 0;
            for (fs::recursive_directory_iterator it(assets_dir, ec), end; !ec && it != end && asset_cnt < 32; it.increment(ec)) {
                if (!it->is_regular_file(ec)) continue;
                const fs::path relp = fs::relative(it->path(), pdir, ec);
                if (ec) continue;
                const std::string rel_u8 = normalize_rel_project_path(fs_path_to_utf8(relp));
                if (is_safe_ai_text_asset_rel_path(rel_u8)) {
                    push_file(rel_u8, "asset_text");
                    ++asset_cnt;
                }
            }
        }
    }
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_read_project_file(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                             const AiHostHooks& hooks, yyjson_val* args) {
    const std::string rel = normalize_rel_project_path(get_arg_str(args, "path"));
    if (rel.empty() || !easy_lang::is_safe_project_rel_path(rel)) {
        return {false, false, make_error_json("无效或越界的工程相对路径。")};
    }
    const size_t slash = rel.rfind('/');
    const std::string leaf = (slash == std::string::npos) ? rel : rel.substr(slash + 1);
    const std::string low = lower_ascii(leaf);

    std::string content;
    if (low.ends_with(".global.ez")) {
        content = ec::core::format_globals_source(doc.raw, &sdk);
    } else if (low.ends_with(".type.ez")) {
        content = ec::core::format_datatypes_source(doc.raw, &sdk);
    } else if (low.ends_with(".extern.ez")) {
        content = ec::core::format_dll_commands_source(doc.raw, &sdk);
    } else if (low.ends_with(".const.ez")) {
        content = ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant);
    } else if (low.ends_with(".ui.ez")) {
        const std::string stem = leaf.substr(0, leaf.size() - 6);
        size_t fi = std::string::npos;
        for (size_t i = 0; i < doc.raw.resource.forms.size(); ++i) {
            if (doc.raw.resource.forms[i].name == stem) { fi = i; break; }
        }
        if (fi == std::string::npos) return {false, false, make_error_json("未找到窗体：" + stem)};
        std::string derr;
        if (eobjparse::universal::is_form(doc.raw.resource.forms[fi])) {
            if (!format_universal_form_to_ui_dsl(doc.raw, fi, content, derr)) {
                return {false, false, make_error_json("导出全平台 .ui.ez 失败：" + derr)};
            }
        } else {
            std::vector<Win32UnitPropList> live_props;
            const bool has_live = hooks.read_win32_properties && hooks.read_win32_properties(fi, live_props);
            if (!format_win32_form_to_ui_dsl(doc.raw.resource.forms[fi], sdk, content, derr,
                                             has_live ? &live_props : nullptr)) {
                return {false, false, make_error_json("导出 Win32 .ui.ez 失败：" + derr)};
            }
        }
    } else if (low.ends_with(".win.ez") || low.ends_with(".cls.ez") || low.ends_with(".ez")) {
        const size_t ext_len = (low.ends_with(".win.ez") || low.ends_with(".cls.ez")) ? 7u : 3u;
        const std::string stem = leaf.substr(0, leaf.size() - ext_len);
        size_t ai = std::string::npos;
        const auto vis = compute_program_tree_assembly_visibility(doc.raw);
        for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i) {
            if (i < vis.size() && vis[i] == 0u) continue;
            if (doc.raw.program.assemblies[i].name == stem) { ai = i; break; }
        }
        if (ai == std::string::npos) {
            const size_t fi = find_form_matching_asm_name(doc.raw, stem);
            if (fi != std::string::npos) {
                ai = assembly_index_for_form(doc.raw, doc.raw.resource.forms[fi]);
                if (ai == std::string::npos) {
                    const auto& fn = doc.raw.resource.forms[fi].name;
                    const std::string canonical =
                        (eobjparse::universal::is_page(doc.raw.resource.forms[fi]) ? "页面程序集" : "窗口程序集") +
                        std::string((!fn.empty() && fn[0] == '_') ? "" : "_") + fn;
                    content = ".版本 2\n\n.程序集 " + canonical + "\n";
                }
            }
        }
        if (content.empty()) {
            if (ai == std::string::npos) return {false, false, make_error_json("未找到代码文件：" + rel)};
            content = ec::core::format_assembly_source(doc.raw, ai, &sdk);
        }
    } else if (low.ends_with(".eproj")) {
        const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
        if (pdir.empty() || !read_file_utf8_capped(pdir / utf8_to_fs_path(rel), 256u * 1024u, content)) {
            content = synthesize_live_eproj_json(doc);
        }
    } else {
        const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
        if (pdir.empty() || !read_file_utf8_capped(pdir / utf8_to_fs_path(rel), 256u * 1024u, content)) {
            return {false, false, make_error_json("无法读取工程文件：" + rel)};
        }
    }

    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "path", rel);
    add_str(m.get(), root, "content", number_source_lines(content, 1));
    return {true, false, dump_mut_doc(m.get())};
}

AiToolExecutionResult tool_write_project_file(IdeProjectDoc& doc, const SdkMetadataIndex& sdk,
                                              const AiHostHooks& hooks, yyjson_val* args) {
    const std::string rel = normalize_rel_project_path(get_arg_str(args, "path"));
    const std::string content = get_arg_str(args, "content");
    if (rel.empty() || !easy_lang::is_safe_project_rel_path(rel)) {
        return {false, false, make_error_json("无效或越界的工程相对路径。")};
    }
    const size_t slash = rel.rfind('/');
    const std::string leaf = (slash == std::string::npos) ? rel : rel.substr(slash + 1);
    const std::string low = lower_ascii(leaf);

    const eobjparse::Project backup = doc.raw;
    auto make_commit_fail = [&](const char* msg, const CodeCommitResult& cr) -> AiToolExecutionResult {
        doc.raw = backup;
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", false);
        yyjson_mut_obj_add_bool(m.get(), root, "rolledBack", true);
        add_str(m.get(), root, "path", rel);
        add_str(m.get(), root, "error", msg);
        yyjson_mut_val* darr = yyjson_mut_obj_add_arr(m.get(), root, "diagnostics");
        append_commit_diagnostics_json(m.get(), darr, cr.diagnostics);
        return {false, false, dump_mut_doc(m.get())};
    };

    if (low.ends_with(".global.ez") || low.ends_with(".type.ez") ||
        low.ends_with(".extern.ez") || low.ends_with(".const.ez")) {
        CodeCommitResult cr;
        bool ok = false;
        if (low.ends_with(".global.ez"))      ok = commit_globals_source(doc.raw, content, sdk, cr);
        else if (low.ends_with(".type.ez"))   ok = commit_datatypes_source(doc.raw, content, sdk, cr);
        else if (low.ends_with(".extern.ez")) ok = commit_dll_commands_source(doc.raw, content, sdk, cr);
        else                                  ok = commit_constants_source(doc.raw, edk::ids::ResourceKind::Constant, content, cr, &sdk);
        if (!ok) return make_commit_fail("声明文件编译校验失败，已自动回滚。", cr);
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
        append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (low.ends_with(".ui.ez")) {
        const std::string stem = leaf.substr(0, leaf.size() - 6);
        const bool is_uni = doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
        size_t fi = std::string::npos;
        for (size_t i = 0; i < doc.raw.resource.forms.size(); ++i) {
            if (doc.raw.resource.forms[i].name == stem) { fi = i; break; }
        }
        if (is_uni) {
            easy_lang::UiConvertOptions uopts;
            uopts.default_backend = "algui";
            const auto conv = easy_lang::eui_to_json(content, uopts);
            if (!conv.ok) return {false, false, make_error_json("解析全平台 .ui.ez 失败：" + conv.error)};
            DocPtr jd(yyjson_read(conv.output.data(), conv.output.size(), 0), &yyjson_doc_free);
            if (!jd || !yyjson_is_obj(yyjson_doc_get_root(jd.get()))) {
                return {false, false, make_error_json(".ui.ez 转换后的 JSON 无效。")};
            }
            yyjson_val* jr = yyjson_doc_get_root(jd.get());
            yyjson_val* jw = yyjson_obj_get(jr, "window");
            if (!yyjson_is_obj(jw)) return {false, false, make_error_json(".ui.ez 缺少窗口/页面根节点。")};
            const bool is_page = get_arg_str(jr, "kind") == "algui_page";
            if (fi == std::string::npos) {
                std::string cname;
                size_t asm_i = std::string::npos;
                if (!insert_new_form(doc.raw, cname, fi, asm_i, is_page)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("自动创建窗体/页面失败。")};
                }
                std::string rerr;
                if (cname != stem && !rename_form(doc.raw, fi, stem, rerr)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("重命名新建页面失败：" + rerr)};
                }
            }
            MutDocPtr lm(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            yyjson_mut_val* lr = yyjson_mut_obj(lm.get());
            yyjson_mut_doc_set_root(lm.get(), lr);
            yyjson_mut_obj_add_int(lm.get(), lr, "version", get_arg_int(jr, "version").value_or(1));
            yyjson_mut_obj_add_val(lm.get(), lr, "window", yyjson_val_mut_copy(lm.get(), jw));
            const std::string layout_json = dump_mut_doc(lm.get());
            const bool has_css = has_arg(jr, "styleCss");
            const std::string style_css = get_arg_str(jr, "styleCss");
            std::string verr;
            if (!validate_universal_layout_json(layout_json, doc.raw, doc.raw.resource.forms[fi].name, verr)) {
                doc.raw = backup;
                return {false, false, make_error_json(verr)};
            }
            std::string cerr;
            if (!apply_universal_ui_internal(doc, fi, sdk, hooks, layout_json,
                                             has_css ? &style_css : nullptr, "AI 写入 .ui.ez", cerr)) {
                doc.raw = backup;
                return {false, false, make_error_json(cerr)};
            }
        } else {
            if (fi == std::string::npos) {
                std::string cname;
                size_t asm_i = std::string::npos;
                if (!insert_new_form(doc.raw, cname, fi, asm_i, false)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("自动创建 Win32 窗体失败。")};
                }
                std::string rerr;
                if (cname != stem && !rename_form(doc.raw, fi, stem, rerr)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("重命名新建 Win32 窗体失败：" + rerr)};
                }
            }
            std::string derr;
            std::vector<std::pair<std::string, Win32UnitPropList>> dsl_props;
            if (!apply_win32_form_ui_dsl(doc, fi, content, sdk, derr, &dsl_props)) {
                doc.raw = backup;
                return {false, false, make_error_json("应用 Win32 .ui.ez 失败：" + derr)};
            }
            if (!dsl_props.empty() && hooks.apply_win32_properties) {
                std::string perr;
                (void)hooks.apply_win32_properties(fi, dsl_props, perr);
            }
        }
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_obj_add_uint(m.get(), root, "formIndex", fi);
        add_str(m.get(), root, "formName", doc.raw.resource.forms[fi].name);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (low.ends_with(".win.ez") || low.ends_with(".cls.ez") || low.ends_with(".ez")) {
        const bool is_win = low.ends_with(".win.ez");
        const bool is_cls = low.ends_with(".cls.ez");
        const size_t ext_len = (is_win || is_cls) ? 7u : 3u;
        const std::string stem = leaf.substr(0, leaf.size() - ext_len);
        const std::string decl_name = extract_declared_assembly_name(content);
        const std::string target_name = !decl_name.empty() ? decl_name : stem;

        size_t asm_idx = std::string::npos;
        const auto vis = compute_program_tree_assembly_visibility(doc.raw);
        for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i) {
            if (i < vis.size() && vis[i] == 0u) continue;
            if (doc.raw.program.assemblies[i].name == target_name ||
                doc.raw.program.assemblies[i].name == stem) {
                asm_idx = i;
                break;
            }
        }
        if (asm_idx == std::string::npos) {
            size_t fi = find_form_matching_asm_name(doc.raw, target_name);
            if (fi == std::string::npos) fi = find_form_matching_asm_name(doc.raw, stem);
            if (fi != std::string::npos) {
                if (!ensure_form_assembly(doc.raw, fi, asm_idx)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("绑定窗口程序集失败。")};
                }
            } else {
                asm_idx = insert_new_assembly(doc.raw, is_cls, target_name);
                if (asm_idx >= doc.raw.program.assemblies.size()) {
                    doc.raw = backup;
                    return {false, false, make_error_json("自动创建程序集/类模块失败。")};
                }
                if (!target_name.empty() && doc.raw.program.assemblies[asm_idx].name != target_name) {
                    std::string rerr;
                    if (!rename_assembly(doc.raw, asm_idx, target_name, rerr)) {
                        doc.raw = backup;
                        return {false, false, make_error_json("重命名程序集失败：" + rerr)};
                    }
                }
            }
        }

        CodeCommitResult cr;
        if (!commit_assembly_source(doc.raw, asm_idx, content, sdk, cr)) {
            return make_commit_fail("程序集编译校验失败，已自动回滚。", cr);
        }
        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        add_str(m.get(), root, "assemblyName", doc.raw.program.assemblies[asm_idx].name);
        yyjson_mut_obj_add_uint(m.get(), root, "handlersCompiled", cr.handlers_compiled);
        yyjson_mut_obj_add_uint(m.get(), root, "statementsCompiled", cr.statements_compiled);
        yyjson_mut_val* warr = yyjson_mut_obj_add_arr(m.get(), root, "warnings");
        append_commit_diagnostics_json(m.get(), warr, cr.diagnostics, 1);
        return {true, true, dump_mut_doc(m.get())};
    }

    if (low.ends_with(".eproj")) {
        constexpr yyjson_read_flag kJsonc = YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;
        yyjson_read_err rerr{};
        DocPtr jd(yyjson_read_opts(const_cast<char*>(content.data()), content.size(), kJsonc, nullptr, &rerr),
                  &yyjson_doc_free);
        if (!jd || !yyjson_is_obj(yyjson_doc_get_root(jd.get()))) {
            return {false, false, make_error_json(std::string(".eproj JSONC 语法错误：") +
                                                  (rerr.msg ? rerr.msg : "根节点必须是对象"))};
        }
        yyjson_val* jr = yyjson_doc_get_root(jd.get());
        if (has_arg(jr, "name")) {
            const std::string nm = trim_copy(get_arg_str(jr, "name"));
            if (!nm.empty()) doc.raw.userInfo.programName = nm;
        }
        if (has_arg(jr, "author")) doc.raw.userInfo.author = get_arg_str(jr, "author");
        if (has_arg(jr, "description")) doc.raw.userInfo.programDescription = get_arg_str(jr, "description");
        if (yyjson_val* ver = yyjson_obj_get(jr, "version"); yyjson_is_obj(ver)) {
            if (auto v = get_arg_int(ver, "major")) doc.raw.userInfo.major = static_cast<uint32_t>(std::max<int64_t>(0, *v));
            if (auto v = get_arg_int(ver, "minor")) doc.raw.userInfo.minor = static_cast<uint32_t>(std::max<int64_t>(0, *v));
            if (auto v = get_arg_int(ver, "build")) doc.raw.userInfo.build = static_cast<uint32_t>(std::max<int64_t>(0, *v));
            if (auto v = get_arg_int(ver, "revision")) doc.raw.userInfo.revision = static_cast<uint32_t>(std::max<int64_t>(0, *v));
        }

        std::vector<std::string> enabled_libs;
        if (yyjson_val* libs = yyjson_obj_get(jr, "libraries"); yyjson_is_arr(libs)) {
            size_t idx, max;
            yyjson_val* item;
            yyjson_arr_foreach(libs, idx, max, item) {
                std::string stem;
                if (yyjson_is_str(item)) stem = trim_copy(yyjson_get_str(item));
                else if (yyjson_is_obj(item)) stem = trim_copy(get_arg_str(item, "name"));
                if (stem.empty()) continue;
                const std::string want = lower_ascii(stem);
                bool loaded = false;
                for (const auto& lib : doc.raw.program.libraries) {
                    std::string cur = lib.file;
                    if (const size_t dot = cur.rfind('.'); dot != std::string::npos) cur.resize(dot);
                    if (lower_ascii(cur) == want) { loaded = true; break; }
                }
                if (!loaded && hooks.enable_library) {
                    std::string lerr;
                    if (!hooks.enable_library(stem, lerr)) {
                        doc.raw = backup;
                        return {false, false, make_error_json("启用 .eproj 支持库失败(" + stem + ")：" + lerr)};
                    }
                    enabled_libs.push_back(stem);
                }
            }
        }

        std::vector<std::string> added_mods;
        std::vector<std::string> removed_mods;
        if (yyjson_val* mods = yyjson_obj_get(jr, "modules"); yyjson_is_arr(mods)) {
            std::vector<std::string> desired_specs;
            size_t idx, max;
            yyjson_val* item;
            yyjson_arr_foreach(mods, idx, max, item) {
                std::string spec;
                if (yyjson_is_str(item)) {
                    spec = trim_copy(yyjson_get_str(item));
                } else if (yyjson_is_obj(item)) {
                    spec = trim_copy(get_arg_str(item, "path"));
                    if (spec.empty()) spec = trim_copy(get_arg_str(item, "name"));
                }
                if (!spec.empty()) desired_specs.push_back(spec);
            }
            // 移除未在清单中保留的已有模块
            for (size_t i = doc.raw.moduleRecords.modules.size(); i-- > 0;) {
                const auto& cur = doc.raw.moduleRecords.modules[i];
                bool keep = false;
                for (const auto& spec : desired_specs) {
                    if (find_referenced_module_index_for_ai(doc.raw, spec) == i) {
                        keep = true;
                        break;
                    }
                }
                if (!keep) {
                    const std::string spec_rm = !cur.path.empty() ? cur.path : cur.name;
                    std::string rname, rm_err;
                    if (!remove_module_for_ai(doc, hooks, spec_rm, rname, rm_err)) {
                        doc.raw = backup;
                        return {false, false, make_error_json("同步移除 .eproj 模块失败：" + rm_err)};
                    }
                    removed_mods.push_back(rname);
                }
            }
            // 添加新声明的模块
            for (const auto& spec : desired_specs) {
                if (find_referenced_module_index_for_ai(doc.raw, spec) != std::string::npos) continue;
                std::string aname, apath, aerr;
                bool already = false;
                if (!add_module_for_ai(doc, hooks, spec, {}, aname, apath, already, aerr)) {
                    doc.raw = backup;
                    return {false, false, make_error_json("同步添加 .eproj 模块失败(" + spec + ")：" + aerr)};
                }
                if (!already) added_mods.push_back(aname);
            }
        }

        doc.dirty = true;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_val* el = yyjson_mut_obj_add_arr(m.get(), root, "enabledLibraries");
        for (const auto& s : enabled_libs) yyjson_mut_arr_add_strcpy(m.get(), el, s.c_str());
        yyjson_mut_val* am = yyjson_mut_obj_add_arr(m.get(), root, "addedModules");
        for (const auto& s : added_mods) yyjson_mut_arr_add_strcpy(m.get(), am, s.c_str());
        yyjson_mut_val* rm = yyjson_mut_obj_add_arr(m.get(), root, "removedModules");
        for (const auto& s : removed_mods) yyjson_mut_arr_add_strcpy(m.get(), rm, s.c_str());
        return {true, true, dump_mut_doc(m.get())};
    }

    if (is_safe_ai_text_asset_rel_path(rel)) {
        const fs::path pdir = resolve_ai_project_dir(doc.path_utf8);
        if (pdir.empty()) {
            return {false, false, make_error_json("当前工程尚未保存到磁盘目录，无法写入外部文本资源文件：" + rel + "（请先保存工程或改用 .const.ez 常量表）。")};
        }
        if (content.size() > 2u * 1024u * 1024u) {
            return {false, false, make_error_json("文本文件内容超过 2MB 上限。")};
        }
        const fs::path target = (pdir / utf8_to_fs_path(rel)).lexically_normal();
        std::error_code ec;
        if (target.has_parent_path()) {
            fs::create_directories(target.parent_path(), ec);
            if (ec) return {false, false, make_error_json("创建目标目录失败：" + ec.message())};
        }
        std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
        if (!ofs) return {false, false, make_error_json("无法写入工程文本文件：" + rel)};
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs.good()) return {false, false, make_error_json("写入工程文本文件失败：" + rel)};
        MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        yyjson_mut_val* root = yyjson_mut_obj(m.get());
        yyjson_mut_doc_set_root(m.get(), root);
        yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
        add_str(m.get(), root, "path", rel);
        yyjson_mut_obj_add_uint(m.get(), root, "bytesWritten", content.size());
        return {true, false, dump_mut_doc(m.get())};
    }

    return {false, false, make_error_json("write_project_file 仅支持写入 .ez / .win.ez / .cls.ez / .ui.ez / .global.ez / .type.ez / .extern.ez / .const.ez / .eproj 及工程内 UTF-8 文本文件（.json/.txt/.md/.css 等）。")};
}

} // namespace

// 知识规范与技能加载器

AiWorkspaceKnowledge load_ai_workspace_knowledge(const std::string& install_root_utf8,
                                                 const std::string& config_dir_utf8,
                                                 const std::string& project_dir_utf8) {
    AiWorkspaceKnowledge out;
    std::map<std::string, AiSkillEntry> skills_by_name;

    auto find_builtin_ai_dir = [&]() -> fs::path {
        std::vector<fs::path> roots;
        if (!install_root_utf8.empty()) {
            roots.push_back(utf8_to_fs_path(install_root_utf8));
        } else if (const std::string exe_dir = get_exe_dir_utf8(); !exe_dir.empty()) {
            fs::path cur = utf8_to_fs_path(exe_dir);
            for (int i = 0; i < 5 && !cur.empty(); ++i) {
                roots.push_back(cur);
                if (!cur.has_parent_path() || cur == cur.parent_path()) break;
                cur = cur.parent_path();
            }
        }
        std::error_code ec;
        for (const auto& r : roots) {
            for (const char* sub : {"ai", "tools/ai"}) {
                const fs::path cand = r / sub;
                if (fs::is_regular_file(cand / "AGENTS.md", ec) || fs::is_directory(cand / "skills", ec)) {
                    return cand;
                }
            }
        }
        return {};
    };

    const fs::path builtin_dir = find_builtin_ai_dir();
    std::vector<fs::path> lib_skill_dirs;
    {
        std::error_code ec;
        if (!install_root_utf8.empty()) {
            const fs::path cand = utf8_to_fs_path(install_root_utf8) / "libs";
            if (fs::is_directory(cand, ec)) lib_skill_dirs.push_back(cand);
        } else if (const std::string exe_dir = get_exe_dir_utf8(); !exe_dir.empty()) {
            fs::path cur = utf8_to_fs_path(exe_dir);
            for (int i = 0; i < 5 && !cur.empty(); ++i) {
                if (fs::is_directory(cur / "libs", ec)) {
                    lib_skill_dirs.push_back(cur / "libs");
                    break;
                }
                const bool has_bin_libs = fs::is_directory(cur / "bin" / "libs", ec);
                const bool has_thirdrt = fs::is_directory(cur / "thirdrt", ec);
                if (has_bin_libs || has_thirdrt) {
                    if (has_bin_libs) lib_skill_dirs.push_back(cur / "bin" / "libs");
                    if (has_thirdrt) lib_skill_dirs.push_back(cur / "thirdrt");
                    break;
                }
                if (!cur.has_parent_path() || cur == cur.parent_path()) break;
                cur = cur.parent_path();
            }
        }
    }
    fs::path user_dir;
    if (!config_dir_utf8.empty()) {
        user_dir = utf8_to_fs_path(config_dir_utf8);
    } else {
        const fs::path sp = utf8_to_fs_path(resolve_ide_settings_path());
        if (sp.has_parent_path()) user_dir = sp.parent_path();
    }
    const fs::path proj_dir = resolve_ai_project_dir(project_dir_utf8);

    // 1. 先加载各支持库随带技能 libs/<库名>/SKILL.md（可被 builtin/user/project 覆写）
    for (const auto& ld : lib_skill_dirs) {
        scan_library_skills_dir(ld, skills_by_name);
    }

    struct Layer {
        const char* label;
        const char* header;
        fs::path    dir;
    };
    const Layer layers[3] = {
        {"builtin", "## Built-in Workspace Rules (AGENTS.md)", builtin_dir},
        {"user",    "## User Rules (AGENTS.md)",               user_dir},
        {"project", "## Project Rules (AGENTS.md)",            proj_dir},
    };

    for (const auto& layer : layers) {
        if (layer.dir.empty()) continue;
        const fs::path agents_path = layer.dir / "AGENTS.md";
        std::string text;
        if (read_file_utf8_capped(agents_path, 128u * 1024u, text) && !trim_copy(text).empty()) {
            if (!out.merged_agents_md.empty()) out.merged_agents_md += "\n\n";
            out.merged_agents_md += layer.header;
            out.merged_agents_md += "\n\n";
            out.merged_agents_md += text;
            out.agents_sources.push_back(fs_path_to_utf8(agents_path.lexically_normal()));
        }
        scan_skills_dir(layer.dir / "skills", layer.label, skills_by_name);
    }

    out.skills.reserve(skills_by_name.size());
    for (auto& [_, entry] : skills_by_name) {
        out.skills.push_back(std::move(entry));
    }
    return out;
}

bool read_ai_skill_content(const AiWorkspaceKnowledge& knowledge,
                           std::string_view skill_name,
                           std::string& out_content,
                           std::string& out_error) {
    const std::string name = trim_copy(skill_name);
    if (!is_safe_leaf_utf8(name)) {
        out_error = "技能名称包含非法路径字符。";
        return false;
    }
    const AiSkillEntry* matched = nullptr;
    for (const auto& s : knowledge.skills) {
        if (s.name == name) { matched = &s; break; }
    }
    if (!matched) {
        const std::string low = lower_ascii(name);
        for (const auto& s : knowledge.skills) {
            if (lower_ascii(s.name) == low ||
                (!s.library_stem.empty() &&
                 (lower_ascii(s.library_stem) == low || lower_ascii("lib-" + s.library_stem) == low))) {
                matched = &s;
                break;
            }
        }
    }
    if (matched) {
        if (read_file_utf8_capped(utf8_to_fs_path(matched->path_utf8), 256u * 1024u, out_content)) {
            return true;
        }
        out_error = "无法读取技能文件：" + matched->path_utf8;
        return false;
    }
    out_error = "未找到名为“" + name + "”的技能（请先调用 list_skills 查看可用列表）。";
    return false;
}

// 16 项内置工具定义与分发

std::vector<AiToolDefinition> builtin_ai_tool_definitions() {
    return {
        {
            "get_project_overview",
            "获取当前易语言工程完整概览：工程类型(UniversalApp/WinForm等)、窗口/页面列表、程序集与子程序列表、声明计数、已加载支持库及.ec模块。",
            R"({"type":"object","properties":{}})"
        },
        {
            "read_assembly",
            "读取指定程序集的带行号易语言UTF-8源码；可传 subprogram 仅读取单个子程序。",
            R"({"type":"object","properties":{"assembly":{"description":"程序集名称或索引"},"subprogram":{"type":"string","description":"可选，仅读取指定子程序名"}},"required":["assembly"]})"
        },
        {
            "read_form_ui",
            "读取指定窗口/页面的界面定义：全平台返回完整 layout_json 与 style_css，传统 Win32 返回完整控件树。",
            R"({"type":"object","properties":{"form":{"description":"窗口或页面名称或索引（默认 0）"}}})"
        },
        {
            "search_sdk",
            "全量检索已加载支持库命令、控件/对象成员方法、数据类型、属性/事件、常量，以及工程引用的 .ec 易模块公开符号（支持空格多词组合，如“通用对话框 打开”）。",
            R"({"type":"object","properties":{"query":{"type":"string","description":"关键词（中文名、英文名、空格多词或说明片段）"},"kind":{"type":"string","enum":["all","command","method","type","control","property","event","constant","module"]},"library":{"type":"string","description":"可选，按支持库或模块名过滤"},"limit":{"type":"integer","minimum":1,"maximum":60}}})"
        },
        {
            "list_skills",
            "列出可用内置/用户/工程级技能与支持库随带避坑技能（lib-<库名>），可按 only_enabled 或 library 过滤。",
            R"({"type":"object","properties":{"only_enabled":{"type":"boolean","description":"可选，为 true 时仅返回通用技能及当前工程已启用支持库的技能"},"library":{"type":"string","description":"可选，按支持库短名过滤（如 esql / internet / es3）"}}})"
        },
        {
            "read_skill",
            "按技能名称或支持库短名按需读取完整 SKILL.md 规范文档（如 lib-esql 或 esql）。",
            R"({"type":"object","properties":{"name":{"type":"string","description":"技能名称（如 algui-ui-design / lib-esql）或支持库短名"}},"required":["name"]})"
        },
        {
            "create_page_or_form",
            "新建全平台页面(is_page=true)、全平台窗口(is_page=false)或传统 Win32 窗口，可选直接提供初始 layout_json/style_css 或 Win32 ui_dsl(.ui.ez) 并设为主界面初始页。",
            R"({"type":"object","properties":{"name":{"type":"string"},"is_page":{"type":"boolean"},"width":{"type":"integer"},"height":{"type":"integer"},"layout_json":{"type":"string"},"style_css":{"type":"string"},"ui_dsl":{"type":"string","description":"可选：传统 Win32 窗体完整 .ui.ez 文本源码"},"set_initial_page":{"type":"boolean"}}})"
        },
        {
            "create_assembly",
            "新建普通程序集或类模块。",
            R"({"type":"object","properties":{"name":{"type":"string"},"is_class":{"type":"boolean"}}})"
        },
        {
            "update_universal_ui",
            "写入全平台页面/窗口的 layout_json 和/或 style_css（自动校验 JSON 结构、同步组件节点并刷新设计器）。",
            R"({"type":"object","properties":{"form":{"description":"窗口或页面名称或索引（默认 0）"},"layout_json":{"type":"string"},"style_css":{"type":"string"},"description":{"type":"string"}}})"
        },
        {
            "edit_win32_units",
            "编辑 Win32 窗体控件：支持 operations 增删改（可直接传 caption/标题/内容/properties 设置按钮标题、编辑框内容、颜色等任意控件属性），也可直接传整段 ui_dsl (.ui.ez) 覆盖布局。",
            R"({"type":"object","properties":{"form":{"description":"窗体名称或索引（默认 0）"},"ui_dsl":{"type":"string","description":"可选：完整 .ui.ez 界面源码"},"operations":{"type":"array","items":{"type":"object","properties":{"action":{"type":"string","enum":["add","update","delete"]},"name":{"type":"string"},"new_name":{"type":"string"},"type":{"type":"string"},"parent":{"type":"string"},"left":{"type":"integer"},"top":{"type":"integer"},"width":{"type":"integer"},"height":{"type":"integer"},"visible":{"type":"boolean"},"disabled":{"type":"boolean"},"locked":{"type":"boolean"},"tag":{"type":"string"},"caption":{"type":"string","description":"控件标题（如按钮文字、窗口标题）"},"text":{"type":"string","description":"控件内容（如编辑框文本）"},"properties":{"type":"object","description":"任意 Win32 控件中文属性键值对，如 {\"标题\":\"确定\",\"边框\":1}"}},"required":["action"]}}}})"
        },
        {
            "edit_assembly",
            "修改程序集源码并立即编译校验（失败自动回滚返回精确报错）：支持 replace_all / upsert_subprogram / delete_subprogram。",
            R"({"type":"object","properties":{"assembly":{"description":"程序集名称或索引"},"mode":{"type":"string","enum":["replace_all","upsert_subprogram","delete_subprogram"]},"source":{"type":"string","description":"易语言 UTF-8 源码或单个 .子程序 块"},"subprogram":{"type":"string","description":"delete_subprogram 必填，upsert_subprogram 可选"}},"required":["assembly"]})"
        },
        {
            "edit_declarations",
            "编辑全局变量(globals)、自定义数据类型(datatypes)、DLL命令(dll)或常量(constants)，支持 replace_all / append 并编译校验。",
            R"({"type":"object","properties":{"kind":{"type":"string","enum":["globals","datatypes","dll","constants"]},"mode":{"type":"string","enum":["replace_all","append"]},"source":{"type":"string"}},"required":["kind","source"]})"
        },
        {
            "bind_event",
            "为指定窗口/页面或其内部组件生成带准确参数与返回类型的事件处理子程序（如 _按钮1_被单击、_主界面_创建完毕）。",
            R"({"type":"object","properties":{"form":{"description":"窗口或页面名称或索引（默认 0）"},"component":{"type":"string","description":"组件名；留空或等于窗口名表示窗口/页面自身事件"},"event":{"type":"string","description":"事件名（如 被单击 / 创建完毕 / 内容被改变）"}},"required":["event"]})"
        },
        {
            "ensure_support_library",
            "列出可用支持库(action=list)或按短名启用支持库(action=enable，如 algui / spec / ejson)。注意：.ec 易模块请使用 manage_module 工具。",
            R"({"type":"object","properties":{"action":{"type":"string","enum":["list","enable"]},"library":{"type":"string","description":"支持库短名"}}})"
        },
        {
            "manage_module",
            "管理工程的 .ec 易模块引用：扫描本地 ecom/ 模块目录(list_local)、查看当前工程已引用模块(list_referenced)、直接添加模块引用(add，支持短名如“精易模块”/文件名/完整路径)、移除模块引用(remove)或从磁盘重载(reload)。",
            R"({"type":"object","properties":{"action":{"type":"string","enum":["list_local","list_referenced","add","remove","reload"]},"module":{"type":"string","description":"模块名、文件名或 .ec 路径（add/remove/reload 必填，如 精易模块 或 精易模块[v11.1.5].ec）"},"query":{"type":"string","description":"可选：list_local 时的关键词过滤"},"password":{"type":"string","description":"可选：加密 .ec 模块访问密码"}},"required":["action"]})"
        },
        {
            "check_project",
            "对工程所有可见程序集和全平台布局做非破坏性编译校验（并可选执行外部 easycl check），返回结构化错误与警告列表。",
            R"({"type":"object","properties":{"run_external":{"type":"boolean"}}})"
        },
        {
            "capture_designer_preview",
            "截取当前设计器画布预览图并返回 PNG 路径与尺寸（仅 UI 宿主挂载时可用）。",
            R"({"type":"object","properties":{"form":{"description":"窗口或页面名称或索引（默认 0）"}}})"
        },
        {
            "list_project_files",
            "列出当前工程的全部文本文件（<工程>.eproj 清单、src/*.ez / *.win.ez / *.cls.ez / *.ui.ez / globals.global.ez / types.type.ez / extern.extern.ez / consts.const.ez，以及根目录与 assets/ 下的文本文件）。",
            R"({"type":"object","properties":{}})"
        },
        {
            "read_project_file",
            "直接按工程相对路径读取任意文本源码或配置文件（支持 *.eproj / .ez / .win.ez / .cls.ez / .ui.ez / .global.ez / .type.ez / .extern.ez / .const.ez 及工程内 .json/.txt/.md/.css 等）。",
            R"({"type":"object","properties":{"path":{"type":"string","description":"如 project.eproj、src/extern.extern.ez 或 src/_启动窗口.ui.ez"}},"required":["path"]})"
        },
        {
            "write_project_file",
            "直接写入并编译校验工程文本文件（自动新建缺失程序集/类模块/窗体，编译失败自动回滚并实时同步设计器）：支持 .ez / .win.ez / .cls.ez / .ui.ez / .global.ez / .type.ez / .extern.ez / .const.ez、*.eproj（JSONC 清单：可修改名称/版本/支持库/模块引用）以及已保存工程内的 UTF-8 文本资源（assets/*.json/.txt/.md/.css 等）。",
            R"({"type":"object","properties":{"path":{"type":"string","description":"如 src/extern.extern.ez、src/设置窗口.ui.ez、project.eproj、assets/config.json"},"content":{"type":"string","description":"完整的 UTF-8 易语言源码、.ui.ez、.eproj JSONC 或文本内容"}},"required":["path","content"]})"
        },
    };
}

bool is_ai_write_tool(std::string_view name) noexcept {
    return name == "create_page_or_form" ||
           name == "create_assembly" ||
           name == "update_universal_ui" ||
           name == "edit_win32_units" ||
           name == "edit_assembly" ||
           name == "edit_declarations" ||
           name == "bind_event" ||
           name == "ensure_support_library" ||
           name == "manage_module" ||
           name == "write_project_file";
}

AiToolExecutionResult execute_ai_tool(std::string_view tool_name,
                                      std::string_view arguments_json,
                                      IdeProjectDoc& doc,
                                      const SdkMetadataIndex& sdk,
                                      const AiWorkspaceKnowledge& knowledge,
                                      const AiHostHooks& hooks) {
    std::string raw_args = trim_copy(arguments_json);
    if (raw_args.empty()) raw_args = "{}";
    DocPtr adoc(yyjson_read(raw_args.data(), raw_args.size(), 0), &yyjson_doc_free);
    if (!adoc || !yyjson_is_obj(yyjson_doc_get_root(adoc.get()))) {
        return {false, false, make_error_json("工具参数必须是合法的 JSON 对象。")};
    }
    yyjson_val* args = yyjson_doc_get_root(adoc.get());

    // check_project 内部自行拆分 UI 线程快照校验与工作线程外部 easycl check，不能整段包进 run_in_host。
    if (tool_name == "check_project") {
        return tool_check_project(doc, sdk, hooks, args);
    }

    AiToolExecutionResult result;
    auto dispatch = [&]() {
        if (tool_name == "get_project_overview") {
            result = tool_get_project_overview(doc, sdk);
        } else if (tool_name == "read_assembly") {
            result = tool_read_assembly(doc, sdk, args);
        } else if (tool_name == "read_form_ui") {
            result = tool_read_form_ui(doc, sdk, hooks, args);
        } else if (tool_name == "search_sdk") {
            result = tool_search_sdk(doc, sdk, knowledge, args);
        } else if (tool_name == "list_skills") {
            result = tool_list_skills(knowledge, doc, args);
        } else if (tool_name == "read_skill") {
            result = tool_read_skill(knowledge, args);
        } else if (tool_name == "create_page_or_form") {
            result = tool_create_page_or_form(doc, sdk, hooks, args);
        } else if (tool_name == "create_assembly") {
            result = tool_create_assembly(doc, hooks, args);
        } else if (tool_name == "update_universal_ui") {
            result = tool_update_universal_ui(doc, sdk, hooks, args);
        } else if (tool_name == "edit_win32_units") {
            result = tool_edit_win32_units(doc, sdk, hooks, args);
        } else if (tool_name == "edit_assembly") {
            result = tool_edit_assembly(doc, sdk, hooks, args);
        } else if (tool_name == "edit_declarations") {
            result = tool_edit_declarations(doc, sdk, hooks, args);
        } else if (tool_name == "bind_event") {
            result = tool_bind_event(doc, sdk, hooks, args);
        } else if (tool_name == "ensure_support_library") {
            result = tool_ensure_support_library(doc, sdk, knowledge, hooks, args);
        } else if (tool_name == "manage_module") {
            result = tool_manage_module(doc, hooks, args);
        } else if (tool_name == "capture_designer_preview") {
            result = tool_capture_designer_preview(doc, hooks, args);
        } else if (tool_name == "list_project_files") {
            result = tool_list_project_files(doc);
        } else if (tool_name == "read_project_file") {
            result = tool_read_project_file(doc, sdk, hooks, args);
        } else if (tool_name == "write_project_file") {
            result = tool_write_project_file(doc, sdk, hooks, args);
        } else {
            result = {false, false, make_error_json("未知工具：" + std::string(tool_name))};
        }
    };

    run_in_host(hooks, dispatch);
    return result;
}

// AiAgentSession（ReAct 多轮循环 + 整轮原子撤销快照 + Token 统计与安全上下文压缩）

namespace {

std::string utf8_truncate_single_line(std::string_view sv, size_t max_bytes) {
    std::string collapsed;
    collapsed.reserve(std::min(sv.size(), max_bytes + 8));
    bool prev_space = true;
    for (size_t i = 0; i < sv.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(sv[i]);
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!prev_space && !collapsed.empty()) {
                collapsed.push_back(' ');
                prev_space = true;
            }
        } else {
            collapsed.push_back(static_cast<char>(c));
            prev_space = false;
        }
        if (collapsed.size() >= max_bytes + 4) break;
    }
    while (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
    if (collapsed.size() <= max_bytes) return collapsed;
    size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(collapsed[cut]) & 0xC0u) == 0x80u) {
        --cut;
    }
    collapsed.resize(cut);
    while (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
    collapsed += "…";
    return collapsed;
}

int64_t builtin_tools_token_overhead() {
    static const int64_t kCached = []() {
        int64_t total = 32;
        for (const auto& t : builtin_ai_tool_definitions()) {
            total += 16;
            total += estimate_text_tokens(t.name);
            total += estimate_text_tokens(t.description);
            total += estimate_text_tokens(t.parameters_json);
        }
        return total;
    }();
    return kCached;
}

void accumulate_token_usage(AiTokenUsage& dst, const AiTokenUsage& step) noexcept {
    dst.prompt_tokens += std::max<int64_t>(0, step.prompt_tokens);
    dst.completion_tokens += std::max<int64_t>(0, step.completion_tokens);
    dst.cached_tokens += std::max<int64_t>(0, step.cached_tokens);
    const int64_t step_total = step.total_tokens > 0
        ? step.total_tokens
        : (std::max<int64_t>(0, step.prompt_tokens) + std::max<int64_t>(0, step.completion_tokens));
    dst.total_tokens += step_total;
    if (step.ttft_ms > 0.0) dst.ttft_ms = step.ttft_ms;
    if (step.elapsed_ms > 0.0) dst.elapsed_ms += step.elapsed_ms;
    if (step.tokens_per_sec > 0.0) {
        dst.tokens_per_sec = step.tokens_per_sec;
    } else if (dst.elapsed_ms > 0.0 && dst.completion_tokens > 0) {
        dst.tokens_per_sec = static_cast<double>(dst.completion_tokens) * 1000.0 / dst.elapsed_ms;
    }
}

std::string build_local_extractive_summary(const std::vector<AiChatMessage>& history, size_t end_idx) {
    std::string out;
    out += "以下为较早对话轮次的本地提炼摘要（共压缩 " + std::to_string(end_idx) + " 条消息）：\n";
    size_t kept_lines = 0;
    constexpr size_t kMaxLines = 18;
    for (size_t i = 0; i < end_idx && kept_lines < kMaxLines; ++i) {
        const auto& m = history[i];
        if (m.role == AiMessageRole::User) {
            std::string snippet = utf8_truncate_single_line(m.content, 160);
            if (!m.images.empty()) {
                snippet += " [附图×" + std::to_string(m.images.size()) + "]";
            }
            if (!snippet.empty()) {
                out += "- 用户：" + snippet + "\n";
                ++kept_lines;
            }
        } else if (m.role == AiMessageRole::Assistant) {
            if (!m.tool_calls.empty()) {
                std::string tools_line;
                for (size_t k = 0; k < m.tool_calls.size(); ++k) {
                    if (k > 0) tools_line += "、";
                    tools_line += m.tool_calls[k].name;
                }
                out += "- 助手调用工具：" + tools_line;
                if (!m.content.empty()) {
                    out += "（说明：" + utf8_truncate_single_line(m.content, 90) + "）";
                }
                out += "\n";
                ++kept_lines;
            } else if (!m.content.empty()) {
                out += "- 助手回复：" + utf8_truncate_single_line(m.content, 180) + "\n";
                ++kept_lines;
            }
        } else if (m.role == AiMessageRole::Tool) {
            // 仅提炼写工具或失败工具的结果，避免冗长只读 JSON 撑爆摘要
            const bool is_write = is_ai_write_tool(m.tool_name);
            const bool is_fail = (m.content.find("\"ok\":false") != std::string::npos ||
                                  m.content.find("\"ok\": false") != std::string::npos);
            if (is_write || is_fail) {
                out += "- 工具结果[" + m.tool_name + "]：" + utf8_truncate_single_line(m.content, 120) + "\n";
                ++kept_lines;
            }
        }
    }
    if (kept_lines == 0) {
        out += "- （较早轮次包含多步工具交互与中间思考）\n";
    }
    return out;
}

std::string build_transcript_for_compaction(const std::vector<AiChatMessage>& history,
                                            size_t end_idx,
                                            size_t max_bytes) {
    std::string transcript;
    for (size_t i = 0; i < end_idx; ++i) {
        const auto& m = history[i];
        std::string line;
        switch (m.role) {
            case AiMessageRole::System:
                line = "[System] " + utf8_truncate_single_line(m.content, 300) + "\n";
                break;
            case AiMessageRole::User:
                line = "[User] " + utf8_truncate_single_line(m.content, 600);
                if (!m.images.empty()) {
                    line += " [附带图片 " + std::to_string(m.images.size()) + " 张]";
                }
                line += "\n";
                break;
            case AiMessageRole::Assistant:
                line = "[Assistant] " + utf8_truncate_single_line(m.content, 600);
                if (!m.tool_calls.empty()) {
                    line += " [tool_calls: ";
                    for (size_t k = 0; k < m.tool_calls.size(); ++k) {
                        if (k > 0) line += ", ";
                        line += m.tool_calls[k].name + "(" + utf8_truncate_single_line(m.tool_calls[k].arguments_json, 140) + ")";
                    }
                    line += "]";
                }
                line += "\n";
                break;
            case AiMessageRole::Tool:
                line = "[Tool:" + m.tool_name + "] " + utf8_truncate_single_line(m.content, 360) + "\n";
                break;
        }
        if (transcript.size() + line.size() > max_bytes) {
            transcript += "...（更早消息已截断）\n";
            break;
        }
        transcript += line;
    }
    return transcript;
}

} // namespace

AiAgentSession::AiAgentSession()
    : completion_fn_([](const AiCompletionRequest& req, const AiStreamCallbacks& cbs, std::atomic<bool>* cancel) {
          return stream_ai_completion(req, cbs, cancel);
      }) {}

void AiAgentSession::reset() {
    history_.clear();
    last_turn_snapshot_.reset();
    last_turn_prev_dirty_ = false;
    last_turn_usage_ = {};
    cumulative_usage_ = {};
    last_provider_prompt_tokens_ = 0;
}

void AiAgentSession::set_completion_fn(AiCompletionFn fn) {
    if (fn) {
        completion_fn_ = std::move(fn);
        has_custom_completion_fn_ = true;
    } else {
        completion_fn_ = [](const AiCompletionRequest& req, const AiStreamCallbacks& cbs, std::atomic<bool>* cancel) {
            return stream_ai_completion(req, cbs, cancel);
        };
        has_custom_completion_fn_ = false;
    }
}

void AiAgentSession::set_workspace_knowledge(AiWorkspaceKnowledge knowledge) {
    knowledge_ = std::move(knowledge);
    has_explicit_knowledge_ = true;
}

namespace {

std::string_view utf8_prefix_codepoints(std::string_view sv, size_t max_cps) noexcept {
    size_t cps = 0;
    for (size_t i = 0; i < sv.size(); ++i) {
        if ((static_cast<unsigned char>(sv[i]) & 0xC0u) != 0x80u) {
            if (cps == max_cps) return sv.substr(0, i);
            ++cps;
        }
    }
    return sv;
}

std::string_view utf8_suffix_codepoints(std::string_view sv, size_t max_cps) noexcept {
    if (max_cps == 0 || sv.empty()) return {};
    size_t cps = 0;
    for (size_t i = sv.size(); i > 0; --i) {
        const size_t idx = i - 1;
        if ((static_cast<unsigned char>(sv[idx]) & 0xC0u) != 0x80u) {
            ++cps;
            if (cps == max_cps) return sv.substr(idx);
        }
    }
    return sv;
}

yyjson_mut_val* copy_json_canonical(yyjson_mut_doc* mdoc, yyjson_val* val) {
    if (!val) return yyjson_mut_null(mdoc);
    switch (yyjson_get_type(val)) {
        case YYJSON_TYPE_NULL: return yyjson_mut_null(mdoc);
        case YYJSON_TYPE_BOOL: return yyjson_mut_bool(mdoc, yyjson_get_bool(val));
        case YYJSON_TYPE_NUM: {
            const auto sub = yyjson_get_subtype(val);
            if (sub == YYJSON_SUBTYPE_UINT) return yyjson_mut_uint(mdoc, yyjson_get_uint(val));
            if (sub == YYJSON_SUBTYPE_SINT) return yyjson_mut_sint(mdoc, yyjson_get_sint(val));
            return yyjson_mut_real(mdoc, yyjson_get_real(val));
        }
        case YYJSON_TYPE_STR:
            return yyjson_mut_strncpy(mdoc, yyjson_get_str(val), yyjson_get_len(val));
        case YYJSON_TYPE_ARR: {
            yyjson_mut_val* arr = yyjson_mut_arr(mdoc);
            size_t i = 0, m = 0;
            yyjson_val* elem = nullptr;
            yyjson_arr_foreach(val, i, m, elem) {
                yyjson_mut_arr_append(arr, copy_json_canonical(mdoc, elem));
            }
            return arr;
        }
        case YYJSON_TYPE_OBJ: {
            std::vector<std::pair<std::string_view, yyjson_val*>> kvs;
            kvs.reserve(yyjson_obj_size(val));
            size_t i = 0, m = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(val, i, m, k, v) {
                if (yyjson_is_str(k)) {
                    kvs.emplace_back(std::string_view(yyjson_get_str(k), yyjson_get_len(k)), v);
                }
            }
            std::sort(kvs.begin(), kvs.end(),
                      [](const auto& a, const auto& b) { return a.first < b.first; });
            yyjson_mut_val* obj = yyjson_mut_obj(mdoc);
            for (const auto& [ksv, child] : kvs) {
                yyjson_mut_val* mk = yyjson_mut_strncpy(mdoc, ksv.data(), ksv.size());
                yyjson_mut_obj_add(obj, mk, copy_json_canonical(mdoc, child));
            }
            return obj;
        }
        default:
            return yyjson_mut_null(mdoc);
    }
}

std::string build_dynamic_project_context(const IdeProjectDoc& doc, size_t external_tool_count) {
    std::string tag = "\n\n<easylens_context>当前工程实时状态：窗口/页面数 ";
    tag += std::to_string(doc.raw.resource.forms.size());
    tag += "，程序集数 ";
    tag += std::to_string(doc.raw.program.assemblies.size());
    if (external_tool_count > 0) {
        tag += "，已挂载外部 MCP 工具 ";
        tag += std::to_string(external_tool_count);
        tag += " 个";
    }
    tag += "</easylens_context>";
    return tag;
}

int64_t estimate_request_tokens(std::string_view sys_prompt,
                                const std::vector<AiChatMessage>& msgs,
                                const std::vector<AiToolDefinition>& tools) noexcept {
    int64_t total = 16 + estimate_text_tokens(sys_prompt);
    for (const auto& t : tools) {
        total += 16 + estimate_text_tokens(t.name) + estimate_text_tokens(t.description) +
                 estimate_text_tokens(t.parameters_json);
    }
    for (const auto& m : msgs) {
        total += estimate_message_tokens(m);
    }
    return total;
}

} // namespace

std::string truncate_ai_tool_output_utf8(std::string_view text,
                                         size_t max_codepoints,
                                         size_t head_codepoints,
                                         size_t tail_codepoints) {
    const size_t total = count_utf8_codepoints(text);
    if (total <= max_codepoints || max_codepoints < 64) {
        return std::string(text);
    }
    if (head_codepoints + tail_codepoints >= max_codepoints) {
        head_codepoints = (max_codepoints * 6) / 10;
        tail_codepoints = max_codepoints - head_codepoints;
    }
    const std::string_view head = utf8_prefix_codepoints(text, head_codepoints);
    const std::string_view tail = utf8_suffix_codepoints(text, tail_codepoints);
    const size_t kept = head_codepoints + tail_codepoints;
    const size_t omitted = total > kept ? (total - kept) : 0;

    std::string out;
    out.reserve(head.size() + tail.size() + 160);
    out.append(head);
    out += "\n...[输出过长，已省略中间 ";
    out += std::to_string(omitted);
    out += " 字符（原始共 ";
    out += std::to_string(total);
    out += " 字符），请缩小查询范围或分段读取]...\n";
    out.append(tail);
    return out;
}

std::string canonicalize_ai_json_args(std::string_view raw_json) {
    const std::string trimmed = trim_copy(raw_json);
    if (trimmed.empty()) return "{}";
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return trimmed;
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return trimmed;
    yyjson_mut_doc_set_root(mdoc.get(), copy_json_canonical(mdoc.get(), yyjson_doc_get_root(doc.get())));
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) return trimmed;
    std::string out(raw, len);
    std::free(raw);
    return out;
}

bool is_ai_context_overflow_error(int32_t http_status, std::string_view error_text) noexcept {
    if (http_status != 0 && http_status != 400 && http_status != 413 && http_status != 422) {
        return false;
    }
    const std::string low = lower_ascii(error_text);
    if (low.find("context_length_exceeded") != std::string::npos ||
        low.find("maximum context length") != std::string::npos ||
        low.find("prompt is too long") != std::string::npos ||
        low.find("request too large") != std::string::npos ||
        low.find("too many tokens") != std::string::npos ||
        low.find("exceeds the context") != std::string::npos ||
        low.find("context window") != std::string::npos ||
        low.find("token limit") != std::string::npos ||
        (low.find("input length") != std::string::npos && low.find("exceed") != std::string::npos) ||
        (low.find("tokens") != std::string::npos && low.find("exceed") != std::string::npos)) {
        return true;
    }
    if (error_text.find("上下文") != std::string_view::npos &&
        (error_text.find("超") != std::string_view::npos || error_text.find("过长") != std::string_view::npos)) {
        return true;
    }
    return false;
}

std::vector<AiChatMessage> prune_ai_messages_for_request(
    const std::vector<AiChatMessage>& history,
    const AiContextPruneOptions& opts,
    AiContextPruneStats* out_stats) {
    AiContextPruneStats stats;
    std::vector<AiChatMessage> out = history;
    if (out.empty()) {
        if (out_stats) *out_stats = stats;
        return out;
    }

    const size_t keep_blocks = opts.aggressive
        ? std::min<size_t>(opts.keep_recent_blocks, 2u)
        : opts.keep_recent_blocks;
    const size_t threshold = opts.aggressive
        ? std::min<size_t>(opts.tool_result_threshold_chars, 600u)
        : opts.tool_result_threshold_chars;
    const size_t head_cp = opts.aggressive
        ? std::min<size_t>(opts.tool_result_head_chars, 250u)
        : opts.tool_result_head_chars;
    const size_t tail_cp = opts.aggressive
        ? std::min<size_t>(opts.tool_result_tail_chars, 150u)
        : opts.tool_result_tail_chars;
    const size_t max_img_msgs = opts.aggressive
        ? std::min<size_t>(opts.max_recent_image_messages, 1u)
        : opts.max_recent_image_messages;
    const size_t max_imgs = opts.aggressive
        ? std::min<size_t>(opts.max_total_images, 1u)
        : opts.max_total_images;
    const size_t max_img_bytes = opts.aggressive
        ? std::min<size_t>(opts.max_total_image_base64_bytes, 2u * 1024u * 1024u)
        : opts.max_total_image_base64_bytes;

    // 1. 按原子块划分历史（Assistant+Tool 归为同一块），保护尾部最近 keep_blocks 块不做工具内容折叠
    struct MsgBlock { size_t begin = 0; size_t end = 0; };
    std::vector<MsgBlock> blocks;
    blocks.reserve(out.size());
    size_t idx = 0;
    while (idx < out.size()) {
        const size_t start = idx;
        if (out[idx].role == AiMessageRole::Assistant && !out[idx].tool_calls.empty()) {
            ++idx;
            while (idx < out.size() && out[idx].role == AiMessageRole::Tool) ++idx;
            blocks.push_back({start, idx});
        } else if (out[idx].role == AiMessageRole::Tool) {
            ++idx;
            while (idx < out.size() && out[idx].role == AiMessageRole::Tool) ++idx;
            if (!blocks.empty()) blocks.back().end = idx;
            else blocks.push_back({start, idx});
        } else {
            ++idx;
            blocks.push_back({start, idx});
        }
    }

    size_t protect_from = 0;
    if (blocks.size() > keep_blocks) {
        protect_from = blocks[blocks.size() - keep_blocks].begin;
    }

    // 2. 免模型工具结果剪枝（保留首尾语义，折叠中间大块 JSON/源码输出）
    for (size_t i = 0; i < protect_from; ++i) {
        auto& m = out[i];
        if (m.role != AiMessageRole::Tool) continue;
        const size_t total_cps = count_utf8_codepoints(m.content);
        if (total_cps <= threshold) continue;
        const std::string_view head = utf8_prefix_codepoints(m.content, head_cp);
        const std::string_view tail = utf8_suffix_codepoints(m.content, tail_cp);
        const size_t kept = head_cp + tail_cp;
        if (total_cps <= kept + 32) continue;
        const size_t omitted = total_cps - kept;

        std::string pruned;
        pruned.reserve(head.size() + tail.size() + 128);
        pruned.append(head);
        pruned += "\n...[较早工具输出已折叠，省略中间 ";
        pruned += std::to_string(omitted);
        pruned += " 字符以节省上下文]...\n";
        pruned.append(tail);
        m.content = std::move(pruned);
        ++stats.pruned_tool_results;
        stats.saved_chars += omitted;
    }

    // 3. 图片卸载（Image Offload）：从新到旧保留预算内的最近图片，较早或超预算的替换为轻量文本占位
    size_t kept_img_msgs = 0;
    size_t kept_imgs = 0;
    size_t kept_img_bytes = 0;
    for (size_t rev = out.size(); rev > 0; --rev) {
        auto& m = out[rev - 1];
        if (m.images.empty()) continue;

        const bool allow_this_msg = kept_img_msgs < max_img_msgs;
        std::vector<AiImageAttachment> kept_list;
        std::vector<std::string> offloaded_labels;
        for (auto& img : m.images) {
            const size_t bsz = img.base64_data.size();
            if (allow_this_msg && kept_imgs < max_imgs && (kept_img_bytes + bsz) <= max_img_bytes) {
                kept_img_bytes += bsz;
                ++kept_imgs;
                kept_list.push_back(std::move(img));
            } else {
                ++stats.offloaded_images;
                stats.saved_image_bytes += bsz;
                std::string lbl = img.label.empty() ? "图片" : img.label;
                if (img.width > 0 && img.height > 0) {
                    lbl += " (" + std::to_string(img.width) + "×" + std::to_string(img.height) + ")";
                }
                offloaded_labels.push_back(std::move(lbl));
            }
        }
        if (!kept_list.empty()) {
            ++kept_img_msgs;
        }
        m.images = std::move(kept_list);
        if (!offloaded_labels.empty()) {
            std::string note = "\n[较早轮次图片已卸载以节省上下文：";
            for (size_t li = 0; li < offloaded_labels.size(); ++li) {
                if (li > 0) note += "、";
                note += offloaded_labels[li];
            }
            note += "]";
            m.content += note;
        }
    }

    if (out_stats) *out_stats = stats;
    return out;
}

std::string AiRepeatToolGuard::record_and_maybe_remind(std::string_view tool_name,
                                                       std::string_view arguments_json) {
    const std::string canon = canonicalize_ai_json_args(arguments_json);
    std::string sig;
    sig.reserve(tool_name.size() + 1 + canon.size());
    sig.append(tool_name);
    sig.push_back('\n');
    sig.append(canon);

    if (sig == last_sig_) {
        ++consecutive_count_;
    } else {
        last_sig_ = std::move(sig);
        consecutive_count_ = 1;
    }

    if (consecutive_count_ == 3) {
        return "\n\n[系统提醒] 你已连续 3 次以完全相同的参数调用工具 `" + std::string(tool_name) +
               "`。请仔细检查已有结果，调整参数或改用其他工具，避免原地循环。";
    }
    if (consecutive_count_ == 5 || consecutive_count_ == 8 ||
        (consecutive_count_ > 8 && (consecutive_count_ % 3) == 0)) {
        std::string preview = canon;
        if (count_utf8_codepoints(preview) > 400) {
            preview = std::string(utf8_prefix_codepoints(preview, 400)) + "...";
        }
        return "\n\n[循环警告] 你已连续 " + std::to_string(consecutive_count_) +
               " 次重复调用工具 `" + std::string(tool_name) + "`（参数：" + preview +
               "）。禁止继续重复相同调用；请改变排查策略、换用其他工具，或向用户说明当前卡点并请求确认。";
    }
    return {};
}

std::string AiAgentSession::build_system_prompt(const IdeProjectDoc& doc, const IdeAiSettings& settings) const {
    std::string out;
    if (!knowledge_.merged_agents_md.empty()) {
        out += knowledge_.merged_agents_md;
        out += "\n\n";
    } else {
        out += "你是易镜 IDE（EasyLens）内置 AI 编程助手。请严格遵循易语言 2.0 文本语法（.版本 2、.程序集、.子程序、.参数、.局部变量、全角“＝”与引号“”），"
               "修改前先调用 get_project_overview 与 search_sdk 核对真实符号，严禁编造支持库命令或属性，修改完成后调用 check_project 确认 0 错误。\n\n";
    }

    if (!knowledge_.skills.empty()) {
        std::vector<const AiSkillEntry*> general_skills;
        std::vector<const AiSkillEntry*> active_lib_skills;
        size_t inactive_lib_skills = 0;
        for (const auto& s : knowledge_.skills) {
            if (s.library_stem.empty()) {
                general_skills.push_back(&s);
            } else if (is_library_enabled_in_doc(doc, s.library_stem)) {
                active_lib_skills.push_back(&s);
            } else {
                ++inactive_lib_skills;
            }
        }
        out += "## 可用按需技能目录（调用 read_skill 按需读取完整文档）\n";
        for (const auto* s : general_skills) {
            out += "- `" + s->name + "` (" + s->source + ")";
            if (!s->description.empty()) out += ": " + s->description;
            out += "\n";
        }
        if (!active_lib_skills.empty()) {
            out += "\n### 当前工程已启用支持库专属避坑技能（强烈建议写入前 read_skill 读取）\n";
            for (const auto* s : active_lib_skills) {
                out += "- `" + s->name + "` (library: " + s->library_stem + ")";
                if (!s->description.empty()) out += ": " + s->description;
                out += "\n";
            }
        }
        if (inactive_lib_skills > 0) {
            out += "- （另有 " + std::to_string(inactive_lib_skills) +
                   " 个已安装支持库自带专属技能；调用 `list_skills` 查看，或调用 `ensure_support_library` 启用后按提示 `read_skill` 读取）\n";
        }
        out += "\n";
    }

    // 仅将跨步骤稳定的静态信息留在 System Prompt 前缀（确保 KV-Cache 高命中）；
    // 窗口/程序集数量等易变状态改由每步请求尾部 <easylens_context> 动态注入。
    out += "## 当前工程摘要\n";
    out += "- 工程名：" + (doc.raw.userInfo.programName.empty() ? std::string("未命名") : doc.raw.userInfo.programName) + "\n";
    out += "- 工程类型：" + std::string(compile_target_name(doc.raw.systemInfo.target)) + "\n";
    if (settings.auto_check) {
        out += "- 自动编译校验已开启：完成任何界面或代码写入后，请务必调用 `check_project` 直到错误数为 0。\n";
    }
    const IdeAiModelProfile* prof = active_ai_profile(settings);
    if (prof && prof->supports_vision) {
        out += "- 当前模型已启用视觉多模态：修改界面布局后可调用 `capture_designer_preview`，系统会自动附带设计器预览截图供你目视检查排版与留白。\n";
    }
    return out;
}

int64_t AiAgentSession::estimate_context_tokens_with_prompt(std::string_view sys_prompt) const {
    int64_t total = 16 + estimate_text_tokens(sys_prompt) + builtin_tools_token_overhead();
    for (const auto& h : history_) {
        total += estimate_message_tokens(h);
    }
    return total;
}

int64_t AiAgentSession::estimate_context_tokens(const IdeProjectDoc& doc, const IdeAiSettings& settings) const {
    return estimate_context_tokens_with_prompt(build_system_prompt(doc, settings));
}

bool AiAgentSession::compact_history(const IdeAiSettings& settings,
                                     std::string* out_summary,
                                     std::atomic<bool>* cancel) {
    if (history_.size() < 3) return false;

    // 1. 将 history_ 划分为不可拆分的原子块：每个 Assistant(tool_calls) 与其后紧邻的全部 Tool 结果必须归属同一块。
    struct MsgBlock {
        size_t begin = 0;
        size_t end = 0;
    };
    std::vector<MsgBlock> blocks;
    blocks.reserve(history_.size());
    size_t i = 0;
    while (i < history_.size()) {
        const size_t start = i;
        const auto& m = history_[i];
        if (m.role == AiMessageRole::Assistant && !m.tool_calls.empty()) {
            ++i;
            while (i < history_.size() && history_[i].role == AiMessageRole::Tool) {
                ++i;
            }
            blocks.push_back({start, i});
        } else if (m.role == AiMessageRole::Tool) {
            ++i;
            while (i < history_.size() && history_[i].role == AiMessageRole::Tool) {
                ++i;
            }
            if (!blocks.empty()) {
                blocks.back().end = i;
            } else {
                blocks.push_back({start, i});
            }
        } else {
            ++i;
            blocks.push_back({start, i});
        }
    }

    if (blocks.size() < 3) return false;

    // 2. 选择切分点：保留最近若干原子块完整不动，压缩较早前缀 [0, cut_msg_idx)
    size_t keep_blocks = 1;
    if (blocks.size() >= 8) keep_blocks = 4;
    else if (blocks.size() >= 5) keep_blocks = 3;
    else if (blocks.size() >= 4) keep_blocks = 2;
    else keep_blocks = 1;

    size_t cut_block = blocks.size() - keep_blocks;
    if (history_[blocks[cut_block].begin].role != AiMessageRole::User) {
        // 优先向后对齐到最近的 User 边界（保证至少保留 1 个完整块，同时最大化释放旧工具大块）
        bool aligned = false;
        for (size_t cand = cut_block + 1; cand < blocks.size(); ++cand) {
            if (history_[blocks[cand].begin].role == AiMessageRole::User) {
                cut_block = cand;
                aligned = true;
                break;
            }
        }
        if (!aligned) {
            for (size_t cand = cut_block; cand >= 2; --cand) {
                if (history_[blocks[cand - 1].begin].role == AiMessageRole::User) {
                    cut_block = cand - 1;
                    aligned = true;
                    break;
                }
            }
        }
    }
    if (cut_block == 0 || cut_block >= blocks.size()) return false;

    const size_t cut_msg_idx = blocks[cut_block].begin;
    if (cut_msg_idx == 0 || cut_msg_idx >= history_.size()) return false;
    // 防御性不变量检查：保留后缀的起点绝不能是孤立的 Tool 消息
    if (history_[cut_msg_idx].role == AiMessageRole::Tool) return false;

    // 3. 优先调用模型生成高质量中文摘要；离线/无配置/失败时自动退回确定性本地提炼摘要
    std::string summary;
    const IdeAiModelProfile* active_prof = active_ai_profile(settings);
    const int32_t ctx_window = active_prof ? std::clamp(active_prof->context_window, 4096, 2000000) : 128000;
    const bool can_call_model = !trim_copy(settings.model).empty() &&
                                (has_custom_completion_fn_ || !trim_copy(settings.base_url).empty());
    if (can_call_model) {
        if (cancel && cancel->load()) return false;
        const size_t max_transcript_bytes = std::min<size_t>(24000u, static_cast<size_t>(ctx_window) * 2u);
        const std::string transcript = build_transcript_for_compaction(history_, cut_msg_idx, max_transcript_bytes);
        AiCompletionRequest sum_req;
        sum_req.settings = settings;
        sum_req.settings.temperature = 0.2;
        sum_req.max_tokens = 1024;
        sum_req.stream = false;

        AiChatMessage sys_m;
        sys_m.role = AiMessageRole::System;
        sys_m.content = "你是对话历史压缩器。请用简洁中文要点总结较早轮次中：用户的核心需求、已修改的窗口/程序集/文件、已确认的 SDK 结论或编译错误、以及尚未完成的事项。不要虚构细节，控制在 400 字以内。";
        sum_req.messages.push_back(std::move(sys_m));

        AiChatMessage usr_m;
        usr_m.role = AiMessageRole::User;
        usr_m.content = "请压缩以下较早对话记录：\n\n" + transcript;
        sum_req.messages.push_back(std::move(usr_m));

        AiStreamCallbacks dummy_cbs;
        const AiCompletionResponse sum_resp = completion_fn_(sum_req, dummy_cbs, cancel);
        if (sum_resp.cancelled || (cancel && cancel->load())) return false;
        if (sum_resp.ok) {
            summary = trim_copy(sum_resp.text);
        }
    }

    if (summary.empty()) {
        summary = build_local_extractive_summary(history_, cut_msg_idx);
    }

    // 4. 重建 history_：摘要消息 + （若保留后缀以 User 开头则插入简短 Assistant 确认以兼容 Anthropic 交替约束） + 保留后缀
    std::vector<AiChatMessage> compacted;
    compacted.reserve((history_.size() - cut_msg_idx) + 2);

    AiChatMessage sum_user;
    sum_user.role = AiMessageRole::User;
    sum_user.content = "[对话历史已压缩，以下是较早轮次的关键摘要]\n" + summary;
    compacted.push_back(std::move(sum_user));

    if (history_[cut_msg_idx].role == AiMessageRole::User) {
        AiChatMessage sum_ack;
        sum_ack.role = AiMessageRole::Assistant;
        sum_ack.content = "已了解较早对话摘要，我将在此基础上继续处理后续需求。";
        compacted.push_back(std::move(sum_ack));
    }

    for (size_t k = cut_msg_idx; k < history_.size(); ++k) {
        compacted.push_back(std::move(history_[k]));
    }
    history_ = std::move(compacted);
    last_provider_prompt_tokens_ = 0;

    if (out_summary) *out_summary = summary;
    return true;
}

AiAgentTurnResult AiAgentSession::run_turn(const std::string& user_message,
                                           const IdeAiSettings& settings,
                                           IdeProjectDoc& doc,
                                           const SdkMetadataIndex& sdk,
                                           const AiHostHooks& hooks,
                                           const AiAgentCallbacks& callbacks,
                                           std::atomic<bool>* cancel,
                                           std::vector<AiImageAttachment> images) {
    AiAgentTurnResult res;
    std::string effective_user_msg = user_message;
    if (trim_copy(effective_user_msg).empty()) {
        if (images.empty()) {
            res.error = "用户输入为空。";
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }
        effective_user_msg = "请结合附图分析并回答。";
    }

    if (!has_explicit_knowledge_) {
        std::string doc_path_copy;
        run_in_host(hooks, [&] { doc_path_copy = doc.path_utf8; });
        std::string proj_dir;
        if (!doc_path_copy.empty()) {
            const fs::path resolved = resolve_ai_project_dir(doc_path_copy);
            if (!resolved.empty()) proj_dir = fs_path_to_utf8(resolved);
        }
        knowledge_ = load_ai_workspace_knowledge({}, {}, proj_dir);
    }

    std::string sys_prompt;
    run_in_host(hooks, [&] { sys_prompt = build_system_prompt(doc, settings); });

    AiChatMessage user_msg;
    user_msg.role = AiMessageRole::User;
    user_msg.content = std::move(effective_user_msg);
    user_msg.images = std::move(images);
    history_.push_back(std::move(user_msg));

    std::vector<AiToolDefinition> tool_defs = builtin_ai_tool_definitions();
    std::unordered_set<std::string> builtin_tool_names;
    builtin_tool_names.reserve(tool_defs.size());
    for (const auto& t : tool_defs) builtin_tool_names.insert(t.name);

    std::unordered_set<std::string> external_tool_names;
    if (hooks.list_external_tools) {
        try {
            auto ext_tools = hooks.list_external_tools(cancel);
            for (auto& et : ext_tools) {
                if (et.name.empty()) continue;
                if (builtin_tool_names.find(et.name) != builtin_tool_names.end()) continue;
                if (external_tool_names.insert(et.name).second) {
                    tool_defs.push_back(std::move(et));
                }
            }
        } catch (...) {
            // 外部 MCP 探测异常不影响内置 AI 主流程
        }
    }

    const int32_t max_steps = std::clamp(settings.max_turns, 1, 1000);
    const IdeAiModelProfile* active_prof = active_ai_profile(settings);
    const int32_t ctx_window = active_prof ? std::clamp(active_prof->context_window, 4096, 2000000) : 128000;
    const int32_t max_out_tokens = active_prof ? std::clamp(active_prof->max_tokens, 16, 65536) : 4096;
    const int64_t auto_prune_threshold = (static_cast<int64_t>(ctx_window) * 55) / 100;
    const int64_t auto_compact_threshold = (static_cast<int64_t>(ctx_window) * 80) / 100;

    bool turn_snapshot_taken = false;
    std::optional<eobjparse::Project> pending_snapshot;
    bool pending_prev_dirty = false;
    bool turn_mutated = false;
    bool force_aggressive_prune = false;
    AiTokenUsage turn_usage;
    AiRepeatToolGuard repeat_guard;
    int32_t auto_continues = 0;
    int32_t empty_nudges = 0;
    constexpr int32_t kMaxAutoContinues = 2;
    constexpr int32_t kMaxEmptyNudges = 2;
    constexpr int32_t kMaxTransientRetries = 3;

    auto is_truncated_finish = [](std::string_view fr) -> bool {
        const std::string low = lower_ascii(trim_copy(fr));
        return low == "length" || low == "max_tokens" || low == "max_output_tokens" || low == "incomplete";
    };
    auto is_transient_failure = [](const AiCompletionResponse& r) -> bool {
        if (r.cancelled) return false;
        if (r.finish_reason == "stream_truncated") return true;
        if (r.http_status == 408 || r.http_status == 429 || r.http_status == 500 ||
            r.http_status == 502 || r.http_status == 503 || r.http_status == 504 ||
            r.http_status == 520 || r.http_status == 522 || r.http_status == 524 ||
            r.http_status == 529) {
            return true;
        }
        if (r.http_status == 0) {
            const std::string err_low = lower_ascii(r.error);
            if (r.error.find("Win32 12002") != std::string::npos ||
                r.error.find("Win32 12029") != std::string::npos ||
                r.error.find("Win32 12030") != std::string::npos ||
                r.error.find("Win32 12031") != std::string::npos ||
                r.error.find("Win32 12152") != std::string::npos ||
                r.error.find("意外断开") != std::string::npos ||
                r.error.find("流式响应中断") != std::string::npos ||
                r.error.find("空响应") != std::string::npos ||
                err_low.find("timeout") != std::string::npos ||
                err_low.find("timed out") != std::string::npos ||
                err_low.find("connection reset") != std::string::npos ||
                err_low.find("temporarily unavailable") != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    auto compute_retry_wait_ms = [&](int32_t retry_idx, int32_t step_idx, int32_t retry_after_ms) -> int32_t {
        if (has_custom_completion_fn_) return 5;
        if (retry_after_ms > 0) {
            return std::clamp(retry_after_ms, 500, 30000);
        }
        const int32_t base = std::min<int32_t>(15000, 1000 * (1 << std::min<int32_t>(retry_idx, 4)));
        // 确定性抖动（-20% .. +20%），避免雪崩重试
        const int32_t jitter_bucket = static_cast<int32_t>(((step_idx * 37 + retry_idx * 17 + 13) % 9) - 4);
        return std::clamp(base + (base * jitter_bucket) / 20, 500, 20000);
    };
    auto sleep_cancellable_ms = [](int32_t ms, std::atomic<bool>* c) {
        int32_t waited = 0;
        while (waited < ms) {
            if (c && c->load()) return;
            const int32_t slice = std::min<int32_t>(50, ms - waited);
            std::this_thread::sleep_for(std::chrono::milliseconds(slice));
            waited += slice;
        }
    };
    auto is_valid_json_object = [](std::string_view raw_json) -> bool {
        const std::string trimmed = trim_copy(raw_json);
        if (trimmed.empty()) return true;
        DocPtr d(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
        return d && yyjson_is_obj(yyjson_doc_get_root(d.get()));
    };
    auto needs_image_offload = [](const std::vector<AiChatMessage>& hist) -> bool {
        size_t img_msgs = 0;
        size_t total_imgs = 0;
        size_t total_bytes = 0;
        for (const auto& m : hist) {
            if (m.images.empty()) continue;
            ++img_msgs;
            total_imgs += m.images.size();
            for (const auto& im : m.images) total_bytes += im.base64_data.size();
        }
        return img_msgs > 2u || total_imgs > 6u || total_bytes > (8u * 1024u * 1024u);
    };

    auto commit_turn_snapshot_if_mutated = [&]() noexcept {
        if (turn_mutated && pending_snapshot.has_value()) {
            last_turn_snapshot_ = std::move(pending_snapshot);
            last_turn_prev_dirty_ = pending_prev_dirty;
            pending_snapshot.reset();
        }
    };
    auto finalize_usage_fields = [&]() {
        last_turn_usage_ = turn_usage;
        res.usage = turn_usage;
        res.cumulative_usage = cumulative_usage_;
        res.estimated_context_tokens = estimate_context_tokens_with_prompt(sys_prompt);
    };
    struct TurnSnapshotScopeGuard {
        decltype(commit_turn_snapshot_if_mutated)& fn;
        ~TurnSnapshotScopeGuard() { fn(); }
    } snapshot_scope_guard{commit_turn_snapshot_if_mutated};

    for (int32_t step = 0; step < max_steps; ++step) {
        if (cancel && cancel->load()) {
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            res.cancelled = true;
            res.project_modified = turn_mutated;
            res.error = "已取消本轮 AI 任务。";
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }

        // Tier-2：超过 55% 上下文预算或图片超预算时，先执行免模型工具结果剪枝与旧图卸载（零 LLM 成本）
        auto build_projected_history = [&](bool aggressive, AiContextPruneStats* out_ps) -> std::vector<AiChatMessage> {
            const int64_t raw_est = estimate_request_tokens(sys_prompt, history_, tool_defs);
            if (aggressive || raw_est > auto_prune_threshold || needs_image_offload(history_)) {
                AiContextPruneOptions popts;
                popts.aggressive = aggressive;
                return prune_ai_messages_for_request(history_, popts, out_ps);
            }
            return history_;
        };

        AiContextPruneStats prune_stats{};
        std::vector<AiChatMessage> req_history = build_projected_history(force_aggressive_prune, &prune_stats);
        int64_t step_est_ctx = estimate_request_tokens(sys_prompt, req_history, tool_defs);
        if ((prune_stats.pruned_tool_results > 0 || prune_stats.offloaded_images > 0) && callbacks.on_status) {
            callbacks.on_status("已自动折叠较早工具输出/卸载旧图以节省上下文（约 " +
                                std::to_string(step_est_ctx) + " tokens）…");
        }

        // Tier-3：即使经过免模型剪枝后仍超过 80% 上下文窗口，才触发 LLM 历史摘要压缩
        if (step_est_ctx > auto_compact_threshold && history_.size() >= 4) {
            if (callbacks.on_status) callbacks.on_status("上下文接近上限，正在自动压缩较早对话历史…");
            std::string auto_summary;
            if (compact_history(settings, &auto_summary, cancel)) {
                req_history = build_projected_history(force_aggressive_prune, nullptr);
                step_est_ctx = estimate_request_tokens(sys_prompt, req_history, tool_defs);
                if (callbacks.on_status) {
                    callbacks.on_status("已自动压缩较早对话历史（当前约 " + std::to_string(step_est_ctx) + " tokens）。");
                }
            }
            if (cancel && cancel->load()) {
                commit_turn_snapshot_if_mutated();
                finalize_usage_fields();
                res.cancelled = true;
                res.project_modified = turn_mutated;
                res.error = "已取消本轮 AI 任务。";
                if (callbacks.on_error) callbacks.on_error(res.error);
                return res;
            }
        }

        res.steps_executed = step + 1;
        if (callbacks.on_status) {
            callbacks.on_status("正在思考（第 " + std::to_string(step + 1) + " 步）…");
        }

        std::string dynamic_ctx;
        run_in_host(hooks, [&] {
            dynamic_ctx = build_dynamic_project_context(doc, external_tool_names.size());
        });

        auto populate_request_messages = [&](AiCompletionRequest& target_req,
                                             const std::vector<AiChatMessage>& projected) {
            target_req.messages.clear();
            target_req.messages.reserve(projected.size() + 1);
            AiChatMessage sys_msg;
            sys_msg.role = AiMessageRole::System;
            sys_msg.content = sys_prompt;
            target_req.messages.push_back(std::move(sys_msg));
            for (const auto& h : projected) target_req.messages.push_back(h);
            // 动态工程状态仅挂在请求尾部（不污染 System Prompt 前缀，最大化 KV-Cache 命中率）
            if (!dynamic_ctx.empty() && target_req.messages.size() > 1u) {
                auto& tail = target_req.messages.back();
                if (tail.role == AiMessageRole::User || tail.role == AiMessageRole::Tool) {
                    tail.content += dynamic_ctx;
                }
            }
        };

        AiCompletionRequest req;
        req.settings = settings;
        req.tools = tool_defs;
        req.stream = true;
        req.max_tokens = max_out_tokens;
        populate_request_messages(req, req_history);

        bool step_emitted_visible_text = false;
        AiStreamCallbacks stream_cbs;
        stream_cbs.on_text_delta = [&](std::string_view delta) {
            if (!delta.empty()) step_emitted_visible_text = true;
            if (callbacks.on_text_delta) callbacks.on_text_delta(delta);
        };
        stream_cbs.on_reasoning_delta = callbacks.on_reasoning_delta;
        stream_cbs.on_usage = [&](const AiTokenUsage& live_usage) {
            if (!callbacks.on_usage) return;
            AiTokenUsage projected = cumulative_usage_;
            accumulate_token_usage(projected, live_usage);
            const int64_t cur_ctx = live_usage.prompt_tokens > 0 ? live_usage.prompt_tokens : step_est_ctx;
            callbacks.on_usage(live_usage, projected, cur_ctx);
        };

        AiCompletionResponse resp;
        bool overflow_recovered = false;
        for (int32_t retry_idx = 0; retry_idx <= kMaxTransientRetries; ) {
            step_emitted_visible_text = false;
            resp = completion_fn_(req, stream_cbs, cancel);

            // 即便流式过程中被取消或出错，也记录已经收到的部分用量与速度
            if (resp.usage.prompt_tokens > 0 || resp.usage.completion_tokens > 0 ||
                resp.usage.total_tokens > 0 || resp.usage.elapsed_ms > 0.0) {
                if (resp.usage.prompt_tokens > 0) {
                    last_provider_prompt_tokens_ = resp.usage.prompt_tokens;
                }
                accumulate_token_usage(turn_usage, resp.usage);
                accumulate_token_usage(cumulative_usage_, resp.usage);
            }

            if (resp.ok || resp.cancelled || (cancel && cancel->load())) break;

            // 上下文超限自动恢复：遇到 400/413 context_length_exceeded 时，自动裁剪/压缩历史并重试一次
            if (!step_emitted_visible_text && !overflow_recovered &&
                is_ai_context_overflow_error(resp.http_status, resp.error)) {
                overflow_recovered = true;
                force_aggressive_prune = true;
                if (callbacks.on_status) {
                    callbacks.on_status("上下文超出模型上限，正在自动裁剪工具输出并压缩历史后重试…");
                }
                if (history_.size() >= 3) {
                    std::string ovf_summary;
                    (void)compact_history(settings, &ovf_summary, cancel);
                    if (cancel && cancel->load()) {
                        resp.cancelled = true;
                        break;
                    }
                }
                req_history = build_projected_history(true, nullptr);
                step_est_ctx = estimate_request_tokens(sys_prompt, req_history, tool_defs);
                populate_request_messages(req, req_history);
                continue;
            }

            // 若尚未向界面吐出可见正文，且属于可恢复的网络波动/429/5xx/中途静默断流，则按 Retry-After 或抖动指数退避重试
            if (!step_emitted_visible_text && is_transient_failure(resp) && retry_idx < kMaxTransientRetries) {
                const int32_t wait_ms = compute_retry_wait_ms(retry_idx, step, resp.retry_after_ms);
                ++retry_idx;
                if (callbacks.on_status) {
                    callbacks.on_status("网络或服务端波动，正在自动重试（第 " +
                                        std::to_string(retry_idx) + "/" +
                                        std::to_string(kMaxTransientRetries) + " 次）…");
                }
                sleep_cancellable_ms(wait_ms, cancel);
                if (cancel && cancel->load()) {
                    resp.cancelled = true;
                    break;
                }
                continue;
            }
            break;
        }

        if (resp.cancelled || (cancel && cancel->load())) {
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            if (callbacks.on_usage) callbacks.on_usage(resp.usage, cumulative_usage_, res.estimated_context_tokens);
            res.cancelled = true;
            res.project_modified = turn_mutated;
            res.error = resp.error.empty() ? "已取消本轮 AI 任务。" : resp.error;
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }

        // 流式在已输出部分正文后中途断流：把已收到的半截正文写入历史并自动续接，避免重复输出或直接失败中断
        if (!resp.ok && resp.finish_reason == "stream_truncated" &&
            !trim_copy(resp.text).empty() && auto_continues < kMaxAutoContinues && (step + 1) < max_steps) {
            AiChatMessage partial_asst;
            partial_asst.role = AiMessageRole::Assistant;
            partial_asst.content = resp.text;
            partial_asst.reasoning_content = resp.reasoning;
            history_.push_back(std::move(partial_asst));

            AiChatMessage cont_user;
            cont_user.role = AiMessageRole::User;
            cont_user.content = "上一条回复因网络连接中断未能输出完整，请紧接上文继续完成剩余内容或工具调用，不要重复已输出的部分。";
            history_.push_back(std::move(cont_user));
            ++auto_continues;
            if (callbacks.on_status) {
                callbacks.on_status("流式连接中途断开，正在自动续接（" + std::to_string(auto_continues) +
                                    "/" + std::to_string(kMaxAutoContinues) + "）…");
            }
            continue;
        }

        if (!resp.ok) {
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            res.project_modified = turn_mutated;
            res.error = resp.error.empty() ? "AI 模型调用失败。" : resp.error;
            if (callbacks.on_error) callbacks.on_error(res.error);
            return res;
        }

        const bool truncated = is_truncated_finish(resp.finish_reason);
        const bool empty_reply = resp.tool_calls.empty() && trim_copy(resp.text).empty();

        // 模型只输出了思考过程或空内容就停止：自动轻推一次继续执行，避免无报错静默中断
        if (empty_reply && empty_nudges < kMaxEmptyNudges && (step + 1) < max_steps) {
            AiChatMessage placeholder_asst;
            placeholder_asst.role = AiMessageRole::Assistant;
            placeholder_asst.content = "（继续处理中）";
            placeholder_asst.reasoning_content = resp.reasoning;
            history_.push_back(std::move(placeholder_asst));

            AiChatMessage nudge_user;
            nudge_user.role = AiMessageRole::User;
            nudge_user.content = truncated
                ? "上一条输出在思考阶段达到了单次最大输出 token 上限，未能输出正文或工具调用。请直接精简思考并发起下一步工具调用，或直接给出结论。"
                : "你刚才没有输出正文或工具调用，请继续执行下一步工具调用；如果任务已全部完成，请给出简洁总结。";
            history_.push_back(std::move(nudge_user));
            ++empty_nudges;
            if (callbacks.on_status) {
                callbacks.on_status(truncated ? "思考达到单次输出上限，正在自动续接…"
                                              : "模型未返回正文或工具调用，正在自动续接…");
            }
            continue;
        }

        AiChatMessage asst_msg;
        asst_msg.role = AiMessageRole::Assistant;
        asst_msg.content = resp.text;
        asst_msg.reasoning_content = resp.reasoning;
        asst_msg.tool_calls = resp.tool_calls;
        history_.push_back(std::move(asst_msg));

        const int64_t post_step_ctx = estimate_context_tokens_with_prompt(sys_prompt);
        if (callbacks.on_usage) {
            const int64_t display_ctx = resp.usage.prompt_tokens > 0
                ? std::max(post_step_ctx, resp.usage.prompt_tokens + resp.usage.completion_tokens)
                : post_step_ctx;
            callbacks.on_usage(resp.usage, cumulative_usage_, display_ctx);
        }

        if (resp.tool_calls.empty()) {
            // 输出因单次 max_tokens 截断：自动续接，避免写代码或回复写到一半就提前结束
            if (truncated && auto_continues < kMaxAutoContinues && (step + 1) < max_steps) {
                AiChatMessage cont_user;
                cont_user.role = AiMessageRole::User;
                cont_user.content = "你的上一条输出因单次最大输出 token 限制被截断，请紧接上文直接继续完成剩余内容或工具调用，不要重复已输出的部分。";
                history_.push_back(std::move(cont_user));
                ++auto_continues;
                if (callbacks.on_status) {
                    callbacks.on_status("输出达到单次 token 上限，正在自动续接（" +
                                        std::to_string(auto_continues) + "/" +
                                        std::to_string(kMaxAutoContinues) + "）…");
                }
                continue;
            }
            if (truncated) {
                commit_turn_snapshot_if_mutated();
                finalize_usage_fields();
                res.project_modified = turn_mutated;
                res.final_text = resp.text;
                res.error = "模型输出多次达到单次最大输出 token 上限（" + std::to_string(max_out_tokens) +
                            "），可点击下方「继续」接着执行，或在 AI 设置中调大 max_tokens。";
                if (callbacks.on_error) callbacks.on_error(res.error);
                return res;
            }
            res.ok = true;
            res.project_modified = turn_mutated;
            res.final_text = resp.text;
            commit_turn_snapshot_if_mutated();
            finalize_usage_fields();
            if (callbacks.on_complete) callbacks.on_complete(res.final_text);
            return res;
        }

        for (size_t ti = 0; ti < resp.tool_calls.size(); ++ti) {
            const auto& tc = resp.tool_calls[ti];
            if (cancel && cancel->load()) {
                // 补齐未执行工具的已取消占位结果，保证后续续聊时消息历史仍严格符合 OpenAI/Anthropic 协议约束。
                for (size_t rem = ti; rem < resp.tool_calls.size(); ++rem) {
                    AiChatMessage cmsg;
                    cmsg.role = AiMessageRole::Tool;
                    cmsg.tool_call_id = resp.tool_calls[rem].id;
                    cmsg.tool_name = resp.tool_calls[rem].name;
                    cmsg.content = R"({"ok":false,"cancelled":true,"error":"用户已取消本轮任务"})";
                    history_.push_back(std::move(cmsg));
                }
                commit_turn_snapshot_if_mutated();
                finalize_usage_fields();
                res.cancelled = true;
                res.project_modified = turn_mutated;
                res.error = "已取消本轮 AI 任务。";
                if (callbacks.on_error) callbacks.on_error(res.error);
                return res;
            }

            if (callbacks.on_status) callbacks.on_status("正在执行工具：" + tc.name);
            if (callbacks.on_tool_start) callbacks.on_tool_start(tc.id, tc.name, tc.arguments_json);

            // 若工具参数 JSON 因单次 max_tokens 截断而不完整，直接返回明确的恢复提示让模型拆分重试
            AiToolExecutionResult exec_res;
            std::vector<AiImageAttachment> ext_images;
            if (truncated && !is_valid_json_object(tc.arguments_json)) {
                exec_res.ok = false;
                exec_res.result_json = make_error_json(
                    "工具参数 JSON 因单次 max_tokens 输出截断而不完整，请将改动拆分为更小的单次写入或精简参数后重试。");
            } else if ((external_tool_names.find(tc.name) != external_tool_names.end() ||
                        tc.name.starts_with("mcp__")) &&
                       hooks.execute_external_tool) {
                try {
                    exec_res = hooks.execute_external_tool(tc.name, tc.arguments_json, ext_images, cancel);
                } catch (const std::exception& e) {
                    exec_res.ok = false;
                    exec_res.result_json = make_error_json(std::string("外部 MCP 工具执行异常：") + e.what());
                } catch (...) {
                    exec_res.ok = false;
                    exec_res.result_json = make_error_json("外部 MCP 工具执行发生未知异常。");
                }
            } else {
                // 每轮首次写工具前，在宿主线程留存整轮原子工程快照，支持一键整轮撤销。
                if (!turn_snapshot_taken && is_ai_write_tool(tc.name)) {
                    run_in_host(hooks, [&] {
                        pending_snapshot = doc.raw;
                        pending_prev_dirty = doc.dirty;
                        turn_snapshot_taken = true;
                    });
                }
                exec_res = execute_ai_tool(tc.name, tc.arguments_json, doc, sdk, knowledge_, hooks);
            }
            ++res.tool_calls_executed;
            if (exec_res.mutated_project) {
                turn_mutated = true;
                res.project_modified = true;
            }

            // Tier-1 超大单次工具输出首尾安全截断，防止单条巨型响应撑爆上下文
            const std::string capped_result = truncate_ai_tool_output_utf8(exec_res.result_json);

            if (callbacks.on_tool_finish) {
                callbacks.on_tool_finish(tc.id, tc.name, exec_res.ok, capped_result);
            }

            AiChatMessage tool_msg;
            tool_msg.role = AiMessageRole::Tool;
            tool_msg.tool_call_id = tc.id;
            tool_msg.tool_name = tc.name;
            tool_msg.content = capped_result;

            // 重复工具调用循环守卫：连续相同工具+参数达到 3/5/8 次时逐级注入纠偏提醒
            const std::string loop_reminder = repeat_guard.record_and_maybe_remind(tc.name, tc.arguments_json);
            if (!loop_reminder.empty()) {
                tool_msg.content += loop_reminder;
            }

            // 外部 MCP 工具返回的图片观察（当活跃模型支持视觉时自动附加）
            if (!ext_images.empty() && active_prof && active_prof->supports_vision) {
                for (auto& img : ext_images) {
                    if (!img.base64_data.empty()) tool_msg.images.push_back(std::move(img));
                }
            }

            // 当活跃模型具备视觉能力且 capture_designer_preview 成功时，自动附带预览截图供模型目视检查 UI 布局
            if (exec_res.ok && tc.name == "capture_designer_preview" && active_prof && active_prof->supports_vision) {
                DocPtr rdoc(yyjson_read(exec_res.result_json.data(), exec_res.result_json.size(), 0), &yyjson_doc_free);
                yyjson_val* rroot = rdoc ? yyjson_doc_get_root(rdoc.get()) : nullptr;
                yyjson_val* png_v = rroot ? yyjson_obj_get(rroot, "pngPath") : nullptr;
                if (png_v && yyjson_is_str(png_v)) {
                    const std::string png_path(yyjson_get_str(png_v), yyjson_get_len(png_v));
                    yyjson_val* form_v = yyjson_obj_get(rroot, "formName");
                    const std::string form_label = (form_v && yyjson_is_str(form_v))
                        ? ("设计器预览:" + std::string(yyjson_get_str(form_v), yyjson_get_len(form_v)))
                        : std::string("设计器预览");
                    AiImageAttachment preview_att;
                    std::string img_err;
                    if (encode_image_file_to_attachment(png_path, preview_att, img_err, form_label)) {
                        tool_msg.images.push_back(std::move(preview_att));
                    }
                }
            }

            history_.push_back(std::move(tool_msg));
        }
    }

    commit_turn_snapshot_if_mutated();
    finalize_usage_fields();
    res.project_modified = turn_mutated;
    res.error = "已达到最大工具调用轮数上限（" + std::to_string(max_steps) + "），可点击下方「继续」接着执行。";
    if (callbacks.on_error) callbacks.on_error(res.error);
    return res;
}

bool AiAgentSession::undo_last_turn(IdeProjectDoc& doc,
                                    const AiHostHooks& hooks,
                                    std::string* out_error) {
    if (!last_turn_snapshot_.has_value()) {
        if (out_error) *out_error = "当前没有可撤销的 AI 本轮修改快照。";
        return false;
    }
    eobjparse::Project restored = std::move(*last_turn_snapshot_);
    const bool prev_dirty = last_turn_prev_dirty_;
    last_turn_snapshot_.reset();
    last_turn_prev_dirty_ = false;

    run_in_host(hooks, [&] {
        doc.raw = std::move(restored);
        doc.dirty = prev_dirty;
        if (hooks.on_project_mutated) hooks.on_project_mutated();
    });
    return true;
}

} // namespace easycore_ide::core
