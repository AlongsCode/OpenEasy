#include "mcp_server_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <edk/abi.hpp>

namespace easyc::cli::mcp_detail {
namespace {

namespace fs = std::filesystem;

void parse_skill_frontmatter(std::string_view content, std::string& out_name, std::string& out_desc) {
    std::size_t pos = 0;
    auto next_line = [&](std::string_view& line) -> bool {
        if (pos >= content.size()) return false;
        std::size_t nl = content.find('\n', pos);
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
        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) continue;
        const std::string key = lower_ascii(trim_copy(line.substr(0, colon)));
        std::string val = trim_copy(line.substr(colon + 1));
        if (val.size() >= 2 &&
            ((val.front() == '"' && val.back() == '"') ||
             (val.front() == '\'' && val.back() == '\''))) {
            val = val.substr(1, val.size() - 2);
        }
        if (key == "name" && !val.empty()) out_name = val;
        else if (key == "description" && !val.empty()) out_desc = val;
    }
}

std::string data_type_label(edk::abi::data_type_t dt, const easy_libmeta::LibraryMeta* owner_lib = nullptr) {
    const bool is_ary = (dt & edk::abi::dt_is_ary) != 0u;
    const edk::abi::data_type_t base = dt & ~edk::abi::dt_is_ary;
    std::string label;
    switch (base) {
        case edk::abi::sdt_null: label = "无"; break;
        case edk::abi::sdt_byte: label = "字节型"; break;
        case edk::abi::sdt_short: label = "短整数型"; break;
        case edk::abi::sdt_int: label = "整数型"; break;
        case edk::abi::sdt_int64: label = "长整数型"; break;
        case edk::abi::sdt_uint16: label = "无符号短整数型"; break;
        case edk::abi::sdt_uint32: label = "无符号整数型"; break;
        case edk::abi::sdt_uint64: label = "无符号长整数型"; break;
        case edk::abi::sdt_float: label = "小数型"; break;
        case edk::abi::sdt_double: label = "双精度小数型"; break;
        case edk::abi::sdt_bool: label = "逻辑型"; break;
        case edk::abi::sdt_date_time: label = "日期时间型"; break;
        case edk::abi::sdt_sub_ptr: label = "子程序指针"; break;
        case edk::abi::sdt_text: label = "文本型"; break;
        case edk::abi::sdt_bin: label = "字节集"; break;
        case edk::abi::sdt_all: label = "通用型"; break;
        case edk::abi::sdt_int_ptr: label = "整数指针型"; break;
        case edk::abi::sdt_ptr: label = "无符号指针型"; break;
        case edk::abi::kJsonDataType: label = "JSON"; break;
        case edk::abi::kErrorInfoDataType: label = "错误信息"; break;
        case edk::abi::kTimerDataType: label = "定时器"; break;
        default: break;
    }
    if (label.empty() && owner_lib && base >= 1u && base <= owner_lib->types.size()) {
        const auto& t = owner_lib->types[base - 1u];
        if (!t.name.empty()) label = t.name;
    }
    if (label.empty()) {
        const std::uint32_t low = base & 0xFFFFu;
        if (owner_lib && low >= 1u && low <= owner_lib->types.size()) {
            const auto& t = owner_lib->types[low - 1u];
            if (!t.name.empty()) label = t.name;
        }
    }
    if (label.empty()) {
        std::ostringstream oss;
        oss << "0x" << std::hex << std::uppercase << base;
        label = oss.str();
    }
    if (is_ary) label += "数组";
    return label;
}

// 兼容历史 e26-* 内置技能名别名，统一规范化为标准 easy-* 名称。
std::string canonical_builtin_skill_name(std::string_view raw_name) {
    const std::string trimmed = trim_copy(raw_name);
    const std::string low = lower_ascii(trimmed);
    if (low == "e26-modern-syntax" || low == "easy-modern-syntax") return "easy-modern-syntax";
    if (low == "e26-attributes" || low == "easy-attributes") return "easy-attributes";
    if (low == "e26-backend-concurrency" || low == "easy-backend-concurrency") return "easy-backend-concurrency";
    return trimmed;
}

// 在标准 easy-* 与历史 e26-* 内置技能目录名之间提供互查别名，兼容旧版目录布局。
std::string alternate_builtin_skill_dir_name(std::string_view raw_name) {
    const std::string low = lower_ascii(trim_copy(raw_name));
    if (low == "easy-modern-syntax") return "e26-modern-syntax";
    if (low == "e26-modern-syntax") return "easy-modern-syntax";
    if (low == "easy-attributes") return "e26-attributes";
    if (low == "e26-attributes") return "easy-attributes";
    if (low == "easy-backend-concurrency") return "e26-backend-concurrency";
    if (low == "e26-backend-concurrency") return "easy-backend-concurrency";
    if (low.starts_with("easy-")) return "e26-" + low.substr(5);
    if (low.starts_with("e26-")) return "easy-" + low.substr(4);
    return {};
}

}  // namespace

void McpContext::ensure_loaded() {
    if (loaded) return;
    loaded = true;
    std::error_code ec;
    if (!libs_dir.empty() && fs::is_directory(libs_dir, ec)) {
        (void)catalog.scan_directory(libs_dir, true);
    }

    std::map<std::string, McpSkillEntry> by_name;
    auto scan_lib_dir = [&](const fs::path& dir) {
        if (dir.empty() || !fs::is_directory(dir, ec)) return;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code iec;
            if (!it->is_directory(iec) || iec) continue;
            const std::string stem = path_to_utf8(it->path().filename());
            if (!is_safe_leaf(stem)) continue;
            const fs::path md = it->path() / "SKILL.md";
            std::string text;
            if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
            McpSkillEntry e;
            e.name = "lib-" + stem;
            parse_skill_frontmatter(text, e.name, e.description);
            if (!is_safe_leaf(e.name)) e.name = "lib-" + stem;
            e.source = "library";
            e.library_stem = stem;
            e.path = md;
            by_name[e.name] = std::move(e);
        }
    };

    scan_lib_dir(libs_dir);
    if (!toolchain_root.empty() && fs::is_directory(toolchain_root.parent_path() / "thirdrt", ec)) {
        scan_lib_dir(toolchain_root.parent_path() / "thirdrt");
    }

    if (!ai_dir.empty() && fs::is_directory(ai_dir / "skills", ec)) {
        for (fs::directory_iterator it(ai_dir / "skills", ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code iec;
            if (!it->is_directory(iec) || iec) continue;
            const std::string dir_name = path_to_utf8(it->path().filename());
            if (!is_safe_leaf(dir_name)) continue;
            const fs::path md = it->path() / "SKILL.md";
            std::string text;
            if (!read_file_utf8_capped(md, 256u * 1024u, text)) continue;
            McpSkillEntry e;
            e.name = dir_name;
            e.dir_name = dir_name;
            parse_skill_frontmatter(text, e.name, e.description);
            if (!is_safe_leaf(e.name)) e.name = dir_name;
            e.name = canonical_builtin_skill_name(e.name);
            e.source = "builtin";
            e.path = md;
            const auto existing = by_name.find(e.name);
            if (existing == by_name.end() || lower_ascii(dir_name) == lower_ascii(e.name)) {
                by_name[e.name] = std::move(e);
            }
        }
    }
    for (auto& [_, entry] : by_name) {
        skills.push_back(std::move(entry));
    }
}

const McpSkillEntry* McpContext::find_skill_for_library(std::string_view stem) const {
    const std::string low = lower_ascii(trim_copy(stem));
    if (low.empty()) return nullptr;
    for (const auto& s : skills) {
        if (!s.library_stem.empty() && lower_ascii(s.library_stem) == low) return &s;
    }
    return nullptr;
}

const McpSkillEntry* McpContext::find_skill(std::string_view name) const {
    const std::string trimmed = trim_copy(name);
    if (!is_safe_leaf(trimmed)) return nullptr;
    const std::string canon = canonical_builtin_skill_name(trimmed);
    for (const auto& s : skills) {
        if (s.name == trimmed || s.name == canon) return &s;
    }
    const std::string low = lower_ascii(trimmed);
    const std::string low_canon = lower_ascii(canon);
    const std::string low_alt = lower_ascii(alternate_builtin_skill_dir_name(trimmed));
    for (const auto& s : skills) {
        const std::string s_low = lower_ascii(s.name);
        const std::string dir_low = lower_ascii(s.dir_name);
        if (s_low == low || s_low == low_canon || (!low_alt.empty() && s_low == low_alt)) return &s;
        if (!dir_low.empty() &&
            (dir_low == low || dir_low == low_canon || (!low_alt.empty() && dir_low == low_alt))) {
            return &s;
        }
        if (!s.library_stem.empty() &&
            (lower_ascii(s.library_stem) == low || lower_ascii("lib-" + s.library_stem) == low)) {
            return &s;
        }
    }
    return nullptr;
}

ToolResult handle_list_libraries(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string q = trim_copy(get_str_arg(args, "query"));
    const bool only_with_skill = get_bool_arg(args, "only_with_skill", false);

    MutDocPtr m(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    add_str(m.get(), root, "toolchainRoot", path_to_utf8(ctx.toolchain_root));
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "libraries");
    std::size_t count = 0;
    for (const auto& lib : ctx.catalog.libraries()) {
        const McpSkillEntry* sk = ctx.find_skill_for_library(lib.file_stem);
        if (only_with_skill && !sk) continue;
        if (!q.empty() && !contains_ci(lib.file_stem, q) && !contains_ci(lib.name, q) &&
            !contains_ci(lib.explain, q)) {
            continue;
        }
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), o, "stem", lib.file_stem);
        add_str(m.get(), o, "name", lib.name);
        add_str(m.get(), o, "version",
                std::to_string(lib.version.major) + "." + std::to_string(lib.version.minor));
        yyjson_mut_obj_add_uint(m.get(), o, "commands", lib.commands.size());
        yyjson_mut_obj_add_uint(m.get(), o, "types", lib.types.size());
        yyjson_mut_obj_add_uint(m.get(), o, "constants", lib.constants.size());
        yyjson_mut_obj_add_uint(m.get(), o, "attributes", lib.attr_schemas.size());
        if (sk) {
            yyjson_mut_obj_add_bool(m.get(), o, "hasSkill", true);
            add_str(m.get(), o, "skillName", sk->name);
        }
        if (!lib.explain.empty()) {
            const std::size_t nl = lib.explain.find('\n');
            std::string brief = (nl == std::string::npos) ? lib.explain : lib.explain.substr(0, nl);
            if (brief.size() > 160) {
                std::size_t cut = 160;
                while (cut > 0 && (static_cast<unsigned char>(brief[cut]) & 0xC0u) == 0x80u) --cut;
                brief.resize(cut);
            }
            add_str(m.get(), o, "explain", brief);
        }
        ++count;
    }
    yyjson_mut_obj_add_uint(m.get(), root, "total", count);
    return {false, dump_doc(m.get())};
}

ToolResult handle_list_skills(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string lib_filter = trim_copy(get_str_arg(args, "library"));
    const std::string source_filter = lower_ascii(trim_copy(get_str_arg(args, "source")));

    MutDocPtr m(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_val* arr = yyjson_mut_obj_add_arr(m.get(), root, "skills");
    std::size_t count = 0;
    for (const auto& s : ctx.skills) {
        if (!source_filter.empty() && s.source != source_filter) continue;
        if (!lib_filter.empty()) {
            if (s.library_stem.empty()) continue;
            if (!contains_ci(s.library_stem, lib_filter) && !contains_ci(s.name, lib_filter)) continue;
        }
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), arr);
        add_str(m.get(), o, "name", s.name);
        add_str(m.get(), o, "source", s.source);
        if (!s.library_stem.empty()) add_str(m.get(), o, "library", s.library_stem);
        add_str(m.get(), o, "description", s.description);
        ++count;
    }
    yyjson_mut_obj_add_uint(m.get(), root, "total", count);
    return {false, dump_doc(m.get())};
}

ToolResult handle_read_skill(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string name = trim_copy(get_str_arg(args, "name"));
    if (name.empty()) {
        return {true, "请提供技能名称（name），例如 easy-modern-syntax、easy-attributes、easy-backend-concurrency、lib-esql 或支持库短名 esql。"};
    }
    std::string content;
    if (const McpSkillEntry* sk = ctx.find_skill(name)) {
        if (read_file_utf8_capped(sk->path, 256u * 1024u, content)) {
            return {false, content};
        }
        const std::string alt = alternate_builtin_skill_dir_name(sk->name);
        if (!alt.empty() && is_safe_leaf(alt)) {
            const fs::path alt_path = sk->path.parent_path().parent_path() / path_from_utf8(alt) / "SKILL.md";
            if (read_file_utf8_capped(alt_path, 256u * 1024u, content)) {
                return {false, content};
            }
        }
        return {true, "无法读取技能文件：" + path_to_utf8(sk->path)};
    }
    if (!ctx.ai_dir.empty() && is_safe_leaf(name)) {
        const std::string canon = canonical_builtin_skill_name(name);
        const std::string alt = alternate_builtin_skill_dir_name(name);
        for (const std::string& candidate : {canon, name, alt}) {
            if (candidate.empty() || !is_safe_leaf(candidate)) continue;
            const fs::path md = ctx.ai_dir / "skills" / path_from_utf8(candidate) / "SKILL.md";
            if (read_file_utf8_capped(md, 256u * 1024u, content)) {
                return {false, content};
            }
        }
    }
    return {true, "未找到名为“" + name + "”的技能，请先调用 openeasy_list_skills 查看可用列表。"};
}

ToolResult handle_search_sdk(McpContext& ctx, yyjson_val* args) {
    ctx.ensure_loaded();
    const std::string query = trim_copy(get_str_arg(args, "query"));
    const std::string kind = lower_ascii(trim_copy(get_str_arg(args, "kind", "all")));
    const std::string lib_filter = trim_copy(get_str_arg(args, "library"));
    const std::size_t limit = static_cast<std::size_t>(std::clamp<std::int64_t>(get_int_arg(args, "limit", 25), 1, 60));

    std::vector<std::string> tokens;
    {
        const std::string q_low = lower_ascii(query);
        std::size_t pos = 0;
        while (pos < q_low.size()) {
            while (pos < q_low.size() && (q_low[pos] == ' ' || q_low[pos] == '\t' || q_low[pos] == '.')) ++pos;
            const std::size_t st = pos;
            while (pos < q_low.size() && q_low[pos] != ' ' && q_low[pos] != '\t' && q_low[pos] != '.') ++pos;
            if (pos > st) tokens.push_back(q_low.substr(st, pos - st));
        }
    }
    const std::string eff_q = (tokens.size() == 1) ? tokens.front() : lower_ascii(query);

    auto score = [&](std::string_view primary, std::string_view secondary, std::string_view tertiary) -> std::int32_t {
        if (tokens.empty()) return 10;
        const std::string p = lower_ascii(primary);
        const std::string s = lower_ascii(secondary);
        const std::string t = lower_ascii(tertiary);
        if (p == eff_q || (!s.empty() && s == eff_q)) return 100;
        std::int32_t total = 0;
        for (const auto& tok : tokens) {
            if (p == tok || (!s.empty() && s == tok)) total += 60;
            else if (p.starts_with(tok) || (!s.empty() && s.starts_with(tok))) total += 40;
            else if (p.find(tok) != std::string::npos || (!s.empty() && s.find(tok) != std::string::npos)) total += 24;
            else if (t.find(tok) != std::string::npos) total += 8;
            else return 0;
        }
        return total;
    };

    struct Hit {
        std::int32_t score = 0;
        std::string sort_name;
        std::string lib_stem;
        std::string kind_str;
        std::function<void(yyjson_mut_doc*, yyjson_mut_val*)> write;
    };
    std::vector<Hit> hits;

    const bool want_all = kind.empty() || kind == "all";
    const bool want_cmd = want_all || kind == "command";
    const bool want_method = want_all || kind == "method" || kind == "command";
    const bool want_type = want_all || kind == "type" || kind == "control";
    const bool want_const = want_all || kind == "constant";
    const bool want_attr = want_all || kind == "attribute";

    for (const auto& lib : ctx.catalog.libraries()) {
        if (!lib_filter.empty() && !contains_ci(lib.file_stem, lib_filter) && !contains_ci(lib.name, lib_filter)) {
            continue;
        }
        std::set<std::int32_t> method_indices;
        for (const auto& t : lib.types) {
            for (auto mid : t.method_cmd_ids) method_indices.insert(mid);
        }

        if (want_cmd) {
            for (const auto& cmd : lib.commands) {
                if ((cmd.state & static_cast<std::uint16_t>(edk::abi::CommandState::Hidden)) != 0u) continue;
                if (method_indices.contains(cmd.index)) continue;
                const std::int32_t sc = score(cmd.name, cmd.english, cmd.explain);
                if (sc <= 0) continue;
                const easy_libmeta::LibraryMeta* lptr = &lib;
                const easy_libmeta::CommandMeta* cptr = &cmd;
                hits.push_back({sc + 5, cmd.name, lib.file_stem, "command",
                    [lptr, cptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "command");
                        add_str(d, o, "library", lptr->file_stem);
                        add_str(d, o, "name", cptr->name);
                        if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                        add_str(d, o, "returnType", data_type_label(cptr->return_type, lptr));
                        yyjson_mut_val* aa = yyjson_mut_obj_add_arr(d, o, "args");
                        for (const auto& a : cptr->args) {
                            yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, aa);
                            add_str(d, ao, "name", a.name);
                            add_str(d, ao, "type", data_type_label(a.type, lptr));
                            yyjson_mut_obj_add_bool(d, ao, "optional", (a.state & 0x02u) != 0u);
                            yyjson_mut_obj_add_bool(d, ao, "byRef", (a.state & 0x01u) != 0u);
                            if (!a.explain.empty()) add_str(d, ao, "explain", a.explain);
                        }
                        if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
                    }});
            }
        }

        for (const auto& t : lib.types) {
            if ((t.state & edk::abi::ldt_is_hided) != 0u) continue;
            if (want_type) {
                const std::int32_t sc = score(t.name, t.english, t.explain);
                if (sc > 0) {
                    const easy_libmeta::LibraryMeta* lptr = &lib;
                    const easy_libmeta::TypeMeta* tptr = &t;
                    const bool is_ctrl = t.has_interface ||
                                         ((t.state & (edk::abi::ldt_win_unit | edk::abi::ldt_universal_unit)) != 0u);
                    hits.push_back({sc + 10, t.name, lib.file_stem, is_ctrl ? "control" : "type",
                        [lptr, tptr, is_ctrl](yyjson_mut_doc* d, yyjson_mut_val* o) {
                            add_str(d, o, "kind", is_ctrl ? "control" : "type");
                            add_str(d, o, "library", lptr->file_stem);
                            add_str(d, o, "name", tptr->name);
                            if (!tptr->english.empty()) add_str(d, o, "english", tptr->english);
                            if (!tptr->explain.empty()) add_str(d, o, "explain", tptr->explain);
                            yyjson_mut_val* ma = yyjson_mut_obj_add_arr(d, o, "methods");
                            for (auto mid : tptr->method_cmd_ids) {
                                if (mid >= 0 && static_cast<std::size_t>(mid) < lptr->commands.size()) {
                                    const auto& mc = lptr->commands[static_cast<std::size_t>(mid)];
                                    if (!mc.name.empty()) {
                                        yyjson_mut_arr_add_strncpy(d, ma, mc.name.data(), mc.name.size());
                                    }
                                }
                            }
                            if (!tptr->properties.empty()) {
                                yyjson_mut_val* pa = yyjson_mut_obj_add_arr(d, o, "properties");
                                for (const auto& p : tptr->properties) {
                                    yyjson_mut_arr_add_strncpy(d, pa, p.name.data(), p.name.size());
                                }
                            }
                            if (!tptr->events.empty()) {
                                yyjson_mut_val* ea = yyjson_mut_obj_add_arr(d, o, "events");
                                for (const auto& e : tptr->events) {
                                    yyjson_mut_arr_add_strncpy(d, ea, e.name.data(), e.name.size());
                                }
                            }
                        }});
                }
            }

            if (want_method) {
                for (auto mid : t.method_cmd_ids) {
                    if (mid < 0 || static_cast<std::size_t>(mid) >= lib.commands.size()) continue;
                    const auto& mc = lib.commands[static_cast<std::size_t>(mid)];
                    if ((mc.state & static_cast<std::uint16_t>(edk::abi::CommandState::Hidden)) != 0u) continue;
                    const std::string combo = t.name + "." + mc.name;
                    const std::string en_combo = (!t.english.empty() && !mc.english.empty())
                                                     ? (t.english + "." + mc.english)
                                                     : mc.english;
                    const std::int32_t sc = std::max(score(combo, en_combo, mc.explain),
                                                     score(mc.name, mc.english, mc.explain));
                    if (sc <= 0) continue;
                    const easy_libmeta::LibraryMeta* lptr = &lib;
                    const easy_libmeta::TypeMeta* tptr = &t;
                    const easy_libmeta::CommandMeta* cptr = &mc;
                    hits.push_back({sc + 8, combo, lib.file_stem, "method",
                        [lptr, tptr, cptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                            add_str(d, o, "kind", "method");
                            add_str(d, o, "library", lptr->file_stem);
                            add_str(d, o, "owner", tptr->name);
                            add_str(d, o, "name", cptr->name);
                            if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                            add_str(d, o, "returnType", data_type_label(cptr->return_type, lptr));
                            yyjson_mut_val* aa = yyjson_mut_obj_add_arr(d, o, "args");
                            for (const auto& a : cptr->args) {
                                yyjson_mut_val* ao = yyjson_mut_arr_add_obj(d, aa);
                                add_str(d, ao, "name", a.name);
                                add_str(d, ao, "type", data_type_label(a.type, lptr));
                                yyjson_mut_obj_add_bool(d, ao, "optional", (a.state & 0x02u) != 0u);
                                yyjson_mut_obj_add_bool(d, ao, "byRef", (a.state & 0x01u) != 0u);
                                if (!a.explain.empty()) add_str(d, ao, "explain", a.explain);
                            }
                            if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
                        }});
                }
            }
        }

        if (want_const) {
            for (const auto& c : lib.constants) {
                const std::int32_t sc = score(c.name, c.english, c.explain);
                if (sc <= 0) continue;
                const easy_libmeta::LibraryMeta* lptr = &lib;
                const easy_libmeta::ConstantMeta* cptr = &c;
                hits.push_back({sc, c.name, lib.file_stem, "constant",
                    [lptr, cptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "constant");
                        add_str(d, o, "library", lptr->file_stem);
                        add_str(d, o, "name", cptr->name);
                        if (!cptr->english.empty()) add_str(d, o, "english", cptr->english);
                        if (cptr->kind == edk::abi::ConstType::Text) {
                            add_str(d, o, "value", cptr->text_value);
                        } else if (cptr->kind == edk::abi::ConstType::Bool) {
                            yyjson_mut_obj_add_bool(d, o, "value", cptr->bool_value);
                        } else if (cptr->kind == edk::abi::ConstType::Num) {
                            yyjson_mut_obj_add_real(d, o, "value", cptr->num_value);
                        }
                        if (!cptr->explain.empty()) add_str(d, o, "explain", cptr->explain);
                    }});
            }
        }

        if (want_attr) {
            for (const auto& a : lib.attr_schemas) {
                const std::int32_t sc = score(a.name, a.alias, a.doc);
                if (sc <= 0) continue;
                const easy_libmeta::LibraryMeta* lptr = &lib;
                const easy_libmeta::AttrSchemaMeta* aptr = &a;
                hits.push_back({sc + 6, a.name, lib.file_stem, "attribute",
                    [lptr, aptr](yyjson_mut_doc* d, yyjson_mut_val* o) {
                        add_str(d, o, "kind", "attribute");
                        add_str(d, o, "library", lptr->file_stem);
                        add_str(d, o, "name", aptr->name);
                        if (!aptr->alias.empty()) add_str(d, o, "alias", aptr->alias);
                        if (!aptr->default_value.empty()) add_str(d, o, "defaultValue", aptr->default_value);
                        if (!aptr->enum_options.empty()) add_str(d, o, "enumOptions", aptr->enum_options);
                        if (!aptr->doc.empty()) add_str(d, o, "doc", aptr->doc);
                    }});
            }
        }
    }

    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.sort_name < b.sort_name;
    });
    const std::size_t total_matches = hits.size();
    if (hits.size() > limit) hits.resize(limit);

    MutDocPtr m(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);
    yyjson_mut_obj_add_uint(m.get(), root, "totalMatches", total_matches);
    yyjson_mut_obj_add_uint(m.get(), root, "returned", hits.size());
    yyjson_mut_val* items = yyjson_mut_obj_add_arr(m.get(), root, "items");
    std::vector<std::string> matched_libs;
    auto push_lib = [&](std::string_view l) {
        if (l.empty()) return;
        const std::string low = lower_ascii(l);
        for (const auto& e : matched_libs) if (lower_ascii(e) == low) return;
        matched_libs.emplace_back(l);
    };
    if (!lib_filter.empty()) push_lib(lib_filter);
    for (const auto& h : hits) {
        yyjson_mut_val* o = yyjson_mut_arr_add_obj(m.get(), items);
        h.write(m.get(), o);
        push_lib(h.lib_stem);
    }

    std::vector<const McpSkillEntry*> related;
    for (const auto& l : matched_libs) {
        if (const McpSkillEntry* sk = ctx.find_skill_for_library(l)) {
            if (std::find(related.begin(), related.end(), sk) == related.end()) related.push_back(sk);
        }
    }
    if (!related.empty()) {
        yyjson_mut_val* rs = yyjson_mut_obj_add_arr(m.get(), root, "relatedSkills");
        for (const McpSkillEntry* sk : related) {
            yyjson_mut_val* so = yyjson_mut_arr_add_obj(m.get(), rs);
            add_str(m.get(), so, "name", sk->name);
            add_str(m.get(), so, "library", sk->library_stem);
            add_str(m.get(), so, "description", sk->description);
        }
    }
    return {false, dump_doc(m.get())};
}

}  // namespace easyc::cli::mcp_detail
