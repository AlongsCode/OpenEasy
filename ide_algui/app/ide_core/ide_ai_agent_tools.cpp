#include "ide_core/ide_ai_agent_internal.hpp"

#include "easy_lang/ui_dsl.hpp"
#include "ide_core/ide_ez_project_io.hpp"
#include "eobjparse/universal_layout.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <system_error>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace fs = std::filesystem;

namespace {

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

} // namespace

namespace ai_detail {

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

std::string get_arg_str(yyjson_val* args, const char* key, std::string_view fallback) {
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
        case CT::WindowsForm:      return "WinForm";
        case CT::WindowsConsole:   return "WinConsole";
        case CT::WindowsDll:       return "WinDll";
        case CT::WindowsModule:    return "WinModule";
        case CT::LinuxConsole:     return "LinuxConsole";
        case CT::LinuxModule:      return "LinuxModule";
        case CT::UniversalApp:     return "UniversalApp";
        case CT::AndroidNativeApp: return "AndroidApp";
        case CT::HarmonyNativeApp: return "HarmonyApp";
        default:                   return "Unknown";
    }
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

std::string number_source_lines(std::string_view text, int32_t first_line) {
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

void append_commit_diagnostics_json(yyjson_mut_doc* doc,
                                    yyjson_mut_val* arr,
                                    const std::vector<CodeCompileDiagnostic>& diags,
                                    int32_t only_kind) {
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

} // namespace ai_detail

// 20 项内置工具定义与分发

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
            "按技能名称或支持库短名按需读取完整 SKILL.md 规范文档（如 easy-modern-syntax、lib-esql 或 esql）。",
            R"({"type":"object","properties":{"name":{"type":"string","description":"技能名称（如 easy-modern-syntax / algui-ui-design / lib-esql）或支持库短名"}},"required":["name"]})"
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

} // namespace easycore_ide::core
