#include "ide_live_source_index.hpp"
#include <cstdio>
#include "ide_completion_internal.hpp"
#include "ide_window_types.hpp"
#include "ide_universal_symbols.hpp"

#include "../ec_core/ec_formatter.h"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algorithm>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

std::vector<std::string> split_live_decl_fields(std::string_view text,
                                                size_t max_fields,
                                                bool quote_aware) {
    auto out = split_decl_fields(text, max_fields, quote_aware);
    for (auto& s : out) {
        const std::string_view trimmed = trim_easy_ws_sv(s);
        if (trimmed.size() != s.size()) s.assign(trimmed);
    }
    return out;
}

bool ends_with_fullwidth_delim(std::string_view sv) noexcept {
    if (sv.size() < 3) return false;
    const std::string_view tri = sv.substr(sv.size() - 3, 3);
    return tri == "（" || tri == "）" || tri == "，" || tri == "＝" ||
           tri == "≠" || tri == "＜" || tri == "＞" || tri == "≤" ||
           tri == "≥" || tri == "≈" || tri == "＋" || tri == "－" || tri == "×" ||
           tri == "÷" || tri == "［" || tri == "］" || tri == "｛" ||
           tri == "｝" || tri == "“" || tri == "”" || tri == "‘" ||
           tri == "’" || tri == "　";
}

} // namespace

std::string normalize_live_array_spec(std::string_view raw) {
    raw = trim_easy_ws_sv(raw);
    if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
        raw = trim_easy_ws_sv(raw.substr(1, raw.size() - 2));
    }
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ) {
        if (raw.substr(i).starts_with("，")) {
            out.push_back(',');
            i += 3;
        } else {
            out.push_back(raw[i]);
            ++i;
        }
    }
    return out;
}

void parse_source_into_live(std::string_view src,
                            bool is_active,
                            const LiveSourceParseOptions& opts,
                            LiveSymbolIndex& idx) {
    if (src.empty()) return;
    if (src.size() >= 3 &&
        static_cast<unsigned char>(src[0]) == 0xEFu &&
        static_cast<unsigned char>(src[1]) == 0xBBu &&
        static_cast<unsigned char>(src[2]) == 0xBFu) {
        src.remove_prefix(3);
    }

    bool cur_is_class = is_active && opts.assembly && opts.assembly->IsClass();
    bool cur_is_window = is_active && opts.assembly && opts.assembly->IsWindow();
    std::string cur_asm_name = is_active && opts.assembly ? opts.assembly->name : std::string{};
    const bool hide_windows = opts.respect_compile_conditions && opts.project &&
                              !project_windows_enabled(*opts.project);
    if (hide_windows && is_active && opts.assembly && opts.assembly->IsWindow()) return;
    bool assembly_enabled = true;
    enum class AttrOwner { None, Assembly, Sub, Dll } attr_owner = AttrOwner::None;
    LiveVarDecl* attr_variable = nullptr;
    size_t cur_class_idx = std::string::npos;
    size_t cur_sub_idx = std::string::npos; // index into idx.subs (if !cur_is_class) or idx.classes[cur_class_idx].methods
    bool cur_sub_in_class = false;
    size_t cur_struct_idx = std::string::npos;
    size_t cur_dll_idx = std::string::npos;

    std::vector<LiveSubDecl> active_subs_collected;
    std::vector<size_t> active_sub_class_idx;

    auto current_sub_ptr = [&]() -> LiveSubDecl* {
        if (is_active) {
            return active_subs_collected.empty() ? nullptr : &active_subs_collected.back();
        }
        if (cur_sub_idx == std::string::npos) return nullptr;
        if (cur_sub_in_class) {
            if (cur_class_idx < idx.classes.size() && cur_sub_idx < idx.classes[cur_class_idx].methods.size())
                return &idx.classes[cur_class_idx].methods[cur_sub_idx];
            return nullptr;
        }
        return cur_sub_idx < idx.subs.size() ? &idx.subs[cur_sub_idx] : nullptr;
    };

    int32_t line_idx = 0;
    int32_t editor_row = 0;
    size_t pos = 0;
    while (pos < src.size()) {
        const size_t nl = src.find('\n', pos);
        std::string_view ln = (nl == std::string_view::npos)
            ? src.substr(pos)
            : src.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? src.size() : nl + 1;
        ln = trim_easy_ws_sv(ln);

        const int32_t cur_line_idx = line_idx++;
        const bool is_version = ln.starts_with(".版本");
        const bool is_blank = ln.empty();
        if (!is_version && !is_blank) {
            ++editor_row;
        }
        if (is_blank) continue;
        if (ln.front() != '.') {
            if (!(is_active && ln.starts_with("出错"))) continue;
            const std::string_view after_catch =
                trim_easy_ws_sv(ln.substr(std::string_view("出错").size()));
            if (!(after_catch.starts_with("(") || after_catch.starts_with("（"))) continue;
        }

        std::string_view rest;
        if (starts_with_decl_kw(ln, ".属性", rest)) {
            if (attr_variable) {
                const auto af = split_live_decl_fields(rest, 2, false);
                const std::string an = af.size() > 0 ? af[0] : std::string{};
                const std::string av = af.size() > 1 ? af[1] : std::string{};
                if (!an.empty() || !av.empty()) attr_variable->attrs.emplace_back(an, av);
            } else if (attr_owner == AttrOwner::Dll && cur_dll_idx < idx.dll_cmds.size()) {
                const auto af = split_live_decl_fields(rest, 2, false);
                if (!af.empty()) idx.dll_cmds[cur_dll_idx].attrs.emplace_back(af[0], af.size()>1 ? af[1] : std::string{});
            } else if (attr_owner == AttrOwner::Sub) {
                if (auto* sub = current_sub_ptr()) {
                    const auto af = split_live_decl_fields(rest, 2, false);
                    const std::string an = af.size() > 0 ? af[0] : std::string{};
                    const std::string av = af.size() > 1 ? af[1] : std::string{};
                    if (!an.empty() || !av.empty()) sub->attrs.emplace_back(an, av);
                }
            }
            if (!opts.respect_compile_conditions || !opts.project ||
                !opts.project->compileConditions.target) {
                continue;
            }
            const size_t comma = rest.find(',');
            if (comma == std::string_view::npos ||
                !eobjparse::sections::IsEnableCondition(trim_easy_ws_sv(rest.substr(0, comma)))) {
                continue;
            }
            const bool enabled = opts.project->compileConditions.Evaluate(
                trim_easy_ws_sv(rest.substr(comma + 1))).value_or(false);
            if (attr_owner == AttrOwner::Dll && cur_dll_idx < idx.dll_cmds.size()) {
                idx.dll_cmds[cur_dll_idx].enabled &= enabled;
            } else if (attr_owner == AttrOwner::Dll && cur_dll_idx < idx.dll_cmds.size()) {
                const auto af = split_live_decl_fields(rest, 2, false);
                if (!af.empty()) idx.dll_cmds[cur_dll_idx].attrs.emplace_back(af[0], af.size()>1 ? af[1] : std::string{});
            } else if (attr_owner == AttrOwner::Sub) {
                if (auto* sub = current_sub_ptr()) sub->enabled &= enabled;
            } else if (attr_owner == AttrOwner::Assembly) {
                assembly_enabled &= enabled;
            }
            continue;
        }
        attr_owner = AttrOwner::None;
        attr_variable = nullptr;
        if (starts_with_decl_kw(ln, ".程序集", rest) || starts_with_decl_kw(ln, ".类", rest)) {
            assembly_enabled = true;
            attr_owner = AttrOwner::Assembly;
            const bool explicit_class = ln.starts_with(".类");
            const auto f = split_live_decl_fields(rest, 4, false);
            cur_asm_name = f.empty() ? std::string{} : f[0];
            if (!cur_asm_name.empty()) {
                idx.assembly_names.push_back(cur_asm_name);
            }
            const eobjparse::sections::Assembly* matched_asm = nullptr;
            if (opts.project && !cur_asm_name.empty()) {
                for (const auto& a : opts.project->program.assemblies) {
                    if (ascii_iequal(a.name, cur_asm_name)) {
                        matched_asm = &a;
                        break;
                    }
                }
            }
            cur_is_window = matched_asm ? matched_asm->IsWindow()
                                        : (is_active && opts.assembly && opts.assembly->IsWindow());
            if (hide_windows && cur_is_window)
                assembly_enabled = false;
            const std::string base = f.size() > 1 ? f[1] : std::string{};
            const std::string flags = f.size() > 2 ? f[2] : std::string{};
            const std::string remark = f.size() > 3 ? f[3] : std::string{};
            cur_is_class = explicit_class || !base.empty() || flags.find("公开") != std::string::npos ||
                           (matched_asm && matched_asm->IsClass()) ||
                           (is_active && opts.assembly && opts.assembly->IsClass());
            if (cur_is_class) cur_is_window = false;
            if (is_active) {
                idx.has_active_asm = true;
                idx.active_asm_name = cur_asm_name;
                idx.active_is_class = cur_is_class;
            }
            if (cur_is_class && !cur_asm_name.empty()) {
                cur_class_idx = idx.classes.size();
                idx.classes.push_back(LiveClassDecl{cur_asm_name, base, remark, {}});
            } else {
                cur_class_idx = std::string::npos;
            }
            cur_sub_idx = std::string::npos;
            cur_struct_idx = std::string::npos;
            cur_dll_idx = std::string::npos;
        } else if (starts_with_decl_kw(ln, ".程序集变量", rest)) {
            if (!is_active) continue;
            const auto f = split_live_decl_fields(rest, 5, true);
            if (!f.empty() && !f[0].empty()) {
                idx.active_asm_vars.push_back(LiveVarDecl{
                    f[0],
                    f.size() > 1 ? f[1] : std::string{},
                    f.size() > 2 ? f[2] : std::string{},
                    f.size() > 3 ? normalize_live_array_spec(f[3]) : std::string{},
                    f.size() > 4 ? f[4] : std::string{}
                });
                attr_variable = &idx.active_asm_vars.back();
            }
        } else if (starts_with_decl_kw(ln, ".全局变量", rest)) {
            const auto f = split_live_decl_fields(rest, 5, true);
            if (!f.empty() && !f[0].empty()) {
                idx.globals.push_back(LiveVarDecl{
                    f[0],
                    f.size() > 1 ? f[1] : std::string{},
                    f.size() > 2 ? f[2] : std::string{},
                    f.size() > 3 ? normalize_live_array_spec(f[3]) : std::string{},
                    f.size() > 4 ? f[4] : std::string{}
                });
                attr_variable = &idx.globals.back();
            }
        } else if (starts_with_decl_kw(ln, ".常量", rest) ||
                   starts_with_decl_kw(ln, ".资源文件", rest) ||
                   starts_with_decl_kw(ln, ".图片资源", rest) ||
                   starts_with_decl_kw(ln, ".声音资源", rest)) {
            const uint8_t rk = (ln.starts_with(".图片资源") || ln.starts_with(".资源文件")) ? 1u : (ln.starts_with(".声音资源") ? 2u : 0u);
            const auto f = split_live_decl_fields(rest, 4, true);
            if (!f.empty() && !f[0].empty()) {
                const bool is_pub = f.size() > 2 && f[2].find("公开") != std::string::npos;
                idx.constants.push_back(LiveConstDecl{
                    f[0],
                    f.size() > 1 ? f[1] : std::string{},
                    f.size() > 3 ? f[3] : std::string{},
                    rk,
                    is_pub
                });
            }
        } else if (starts_with_decl_kw(ln, ".数据类型", rest)) {
            const auto f = split_live_decl_fields(rest, 3, false);
            if (!f.empty() && !f[0].empty()) {
                cur_struct_idx = idx.structs.size();
                idx.structs.push_back(LiveStructDecl{
                    f[0],
                    f.size() > 2 ? f[2] : std::string{},
                    {}
                });
            } else {
                cur_struct_idx = std::string::npos;
            }
            cur_sub_idx = std::string::npos;
            cur_dll_idx = std::string::npos;
        } else if (starts_with_decl_kw(ln, ".成员", rest)) {
            if (cur_struct_idx < idx.structs.size()) {
                const auto f = split_live_decl_fields(rest, 5, true);
                if (!f.empty() && !f[0].empty()) {
                    idx.structs[cur_struct_idx].members.push_back(LiveVarDecl{
                        f[0],
                        f.size() > 1 ? f[1] : std::string{},
                        f.size() > 2 ? f[2] : std::string{},
                        f.size() > 3 ? normalize_live_array_spec(f[3]) : std::string{},
                        f.size() > 4 ? f[4] : std::string{}
                    });
                    attr_variable = &idx.structs[cur_struct_idx].members.back();
                }
            }
        } else if (starts_with_decl_kw(ln, ".DLL命令", rest)) {
            const auto f = split_live_decl_fields(rest, 4, false);
            if (!f.empty() && !f[0].empty()) {
                cur_dll_idx = idx.dll_cmds.size();
                attr_owner = AttrOwner::Dll;
                idx.dll_cmds.push_back(LiveDllDecl{
                    f[0],
                    f.size() > 1 ? f[1] : std::string{},
                    {},
                    {},
                    f.size() > 3 ? f[3] : std::string{},
                    {}
                });
            } else {
                cur_dll_idx = std::string::npos;
            }
            cur_sub_idx = std::string::npos;
            cur_struct_idx = std::string::npos;
        } else if (starts_with_decl_kw(ln, ".DLL库", rest)) {
            if (cur_dll_idx < idx.dll_cmds.size()) idx.dll_cmds[cur_dll_idx].library = std::string(rest);
        } else if (starts_with_decl_kw(ln, ".DLL入口", rest)) {
            if (cur_dll_idx < idx.dll_cmds.size()) idx.dll_cmds[cur_dll_idx].api = std::string(rest);
        } else if (starts_with_decl_kw(ln, ".DLL参数", rest)) {
            if (cur_dll_idx < idx.dll_cmds.size()) {
                const auto f = split_live_decl_fields(rest, 5, true);
                if (!f.empty() && !f[0].empty()) {
                    idx.dll_cmds[cur_dll_idx].params.push_back(LiveVarDecl{
                        f[0],
                        f.size() > 1 ? f[1] : std::string{},
                        f.size() > 2 ? f[2] : std::string{},
                        f.size() > 3 ? f[3] : std::string{},
                        f.size() > 4 ? f[4] : std::string{}
                    });
                    attr_variable = &idx.dll_cmds[cur_dll_idx].params.back();
                }
            }
        } else if (starts_with_decl_kw(ln, ".子程序", rest)) {
            const auto f = split_live_decl_fields(rest, 5, false);
            const bool has_name = !f.empty() && !f[0].empty();
            if (has_name || (is_active && opts.include_unnamed_subs)) {
                LiveSubDecl s;
                s.name = has_name ? f[0] : std::string{};
                s.return_type = f.size() > 1 ? f[1] : std::string{};
                s.flags = f.size() > 2 ? f[2] : std::string{};
                s.remark = f.size() >= 5 ? f[4] : (f.size() > 3 ? f[3] : std::string{});
                s.start_line = cur_line_idx;
                s.start_editor_row = std::max(0, editor_row - 1);
                s.is_public = s.flags.find("公开") != std::string::npos;
                attr_owner = AttrOwner::Sub;
                s.owner_assembly = cur_asm_name;
                s.owner_is_window = cur_is_window;
                s.in_active_assembly = is_active ||
                    (!cur_asm_name.empty() && opts.assembly && ascii_iequal(cur_asm_name, opts.assembly->name));
                s.enabled = assembly_enabled;
                if (cur_is_class) s.owner_class = cur_asm_name;
                if (is_active) {
                    active_subs_collected.push_back(std::move(s));
                    active_sub_class_idx.push_back(
                        (cur_is_class && cur_class_idx < idx.classes.size()) ? cur_class_idx : std::string::npos);
                } else if (cur_is_class && cur_class_idx < idx.classes.size()) {
                    cur_sub_in_class = true;
                    cur_sub_idx = idx.classes[cur_class_idx].methods.size();
                    idx.classes[cur_class_idx].methods.push_back(std::move(s));
                } else {
                    cur_sub_in_class = false;
                    cur_sub_idx = idx.subs.size();
                    idx.subs.push_back(std::move(s));
                }
            } else {
                cur_sub_idx = std::string::npos;
            }
            cur_struct_idx = std::string::npos;
            cur_dll_idx = std::string::npos;
        } else if (starts_with_decl_kw(ln, ".参数", rest)) {
            if (auto* sub = current_sub_ptr()) {
                const auto f = split_live_decl_fields(rest, 4, false);
                if (!f.empty() && !f[0].empty()) {
                    sub->params.push_back(LiveVarDecl{
                        f[0],
                        f.size() > 1 ? f[1] : std::string{},
                        f.size() > 2 ? f[2] : std::string{},
                        {},
                        f.size() > 3 ? f[3] : std::string{}
                    });
                    attr_variable = &sub->params.back();
                }
            }
        } else if (starts_with_decl_kw(ln, ".局部变量", rest)) {
            if (is_active) {
                if (auto* sub = current_sub_ptr()) {
                    const auto f = split_live_decl_fields(rest, 5, true);
                    if (!f.empty() && !f[0].empty()) {
                        sub->locals.push_back(LiveVarDecl{
                            f[0],
                            f.size() > 1 ? f[1] : std::string{},
                            f.size() > 2 ? f[2] : std::string{},
                            f.size() > 3 ? normalize_live_array_spec(f[3]) : std::string{},
                            f.size() > 4 ? f[4] : std::string{}
                        });
                        attr_variable = &sub->locals.back();
                    }
                }
            }
        } else if (is_active && (ln.starts_with(".出错") || ln.starts_with("出错"))) {
            if (auto* sub = current_sub_ptr()) {
                std::string_view tail = ln;
                if (tail.starts_with(".")) tail.remove_prefix(1);
                tail.remove_prefix(std::string_view("出错").size());
                tail = trim_easy_ws_sv(tail);
                if (tail.starts_with("(") && tail.ends_with(")") && tail.size() >= 2) {
                    tail = trim_easy_ws_sv(tail.substr(1, tail.size() - 2));
                } else if (tail.starts_with("（") && tail.ends_with("）") && tail.size() >= 6) {
                    tail = trim_easy_ws_sv(tail.substr(3, tail.size() - 6));
                }
                if (!tail.empty()) {
                    const std::string vname(tail);
                    bool exists = false;
                    for (const auto& lv : sub->locals) {
                        if (lv.name == vname) { exists = true; break; }
                    }
                    if (!exists) {
                        sub->locals.push_back(LiveVarDecl{
                            vname, "错误信息", {}, {}, "由 .出错 自动绑定"});
                    }
                }
            }
        }
    }

    if (is_active && !active_subs_collected.empty()) {
        std::string_view want_sub = opts.live_active_sub;
        if (want_sub.empty() && opts.handler) want_sub = opts.handler->name;

        size_t matched_idx = std::string::npos;
        if (!want_sub.empty()) {
            for (size_t i = 0; i < active_subs_collected.size(); ++i) {
                if (active_subs_collected[i].name == want_sub) {
                    matched_idx = i;
                    break;
                }
            }
        } else if (active_subs_collected.size() == 1) {
            matched_idx = 0;
        }

        if (matched_idx != std::string::npos) {
            idx.has_active_sub = true;
            idx.active_params = active_subs_collected[matched_idx].params;
            idx.active_locals = active_subs_collected[matched_idx].locals;
        }

        for (size_t i = 0; i < active_subs_collected.size(); ++i) {
            const size_t cidx = active_sub_class_idx[i];
            if (cidx < idx.classes.size()) {
                idx.classes[cidx].methods.push_back(std::move(active_subs_collected[i]));
            } else {
                idx.subs.push_back(std::move(active_subs_collected[i]));
            }
        }
    }
}

LiveSymbolIndex build_live_index(std::string_view live_active_source,
                                 const std::vector<std::string_view>& live_extra_sources,
                                 const LiveSourceParseOptions& opts) {
    LiveSymbolIndex idx;
    if (!live_active_source.empty()) {
        parse_source_into_live(live_active_source, true, opts, idx);
    }
    for (std::string_view extra : live_extra_sources) {
        if (!extra.empty()) parse_source_into_live(extra, false, opts, idx);
    }
    if (opts.respect_compile_conditions) {
        std::erase_if(idx.subs, [](const auto& s) { return !s.enabled; });
        std::erase_if(idx.dll_cmds, [](const auto& d) { return !d.enabled; });
    }
    return idx;
}

namespace completion_detail {

bool starts_with_ident_char(std::string_view sv) noexcept {
    if (sv.empty()) return false;
    const unsigned char c = static_cast<unsigned char>(sv.front());
    if (c < 0x80u) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_';
    }
    if (sv.size() >= 3) {
        const std::string_view tri = sv.substr(0, 3);
        if (tri == "（" || tri == "）" || tri == "，" || tri == "＝" ||
            tri == "≠" || tri == "＜" || tri == "＞" || tri == "≤" ||
            tri == "≥" || tri == "≈" || tri == "＋" || tri == "－" || tri == "×" ||
            tri == "÷" || tri == "［" || tri == "］" || tri == "｛" ||
            tri == "｝" || tri == "“" || tri == "”" || tri == "‘" ||
            tri == "’" || tri == "　" || tri == "．" || tri == "。" ||
            tri == "、" || tri == "；" || tri == "：") {
            return false;
        }
    }
    return true;
}

// 查找包含 '.' / '．' 的接收者链起点（用于 `按钮1.标` / `_启动窗口.按钮1.bt` / `j["a.b]c"].`）
size_t find_expr_chain_start(std::string_view prefix) noexcept {
    size_t pos = prefix.size();
    int paren = 0;
    int bracket = 0;
    bool in_ascii_quote = false;
    int cn_quote_depth = 0;
    while (pos > 0) {
        if (in_ascii_quote) {
            --pos;
            if (prefix[pos] == '"') in_ascii_quote = false;
            continue;
        }
        if (cn_quote_depth > 0) {
            if (pos >= 3) {
                const std::string_view tri = prefix.substr(pos - 3, 3);
                if (tri == "”") { ++cn_quote_depth; pos -= 3; continue; }
                if (tri == "“") { --cn_quote_depth; pos -= 3; continue; }
            }
            --pos;
            continue;
        }
        auto skip_ws_before_postfix = [&]() {
            // 易语言格式化在数组下标/调用括号前保留空格（如 `pt [1].`、`obj.取项 (1).`），
            // 闭合 `[...]` / `(...)` 后若左侧越过空白紧接标识符或后缀闭合符，则并入同一表达式链。
            size_t scan = pos;
            while (scan > 0 && (prefix[scan - 1] == ' ' || prefix[scan - 1] == '\t')) --scan;
            if (scan > 0 && scan < pos &&
                !is_delim_ascii(static_cast<unsigned char>(prefix[scan - 1])) &&
                !ends_with_fullwidth_delim(prefix.substr(0, scan))) {
                pos = scan;
            }
        };
        if (pos >= 3) {
            const std::string_view tri = prefix.substr(pos - 3, 3);
            if (tri == "”") { ++cn_quote_depth; pos -= 3; continue; }
            if (tri == "）") { ++paren; pos -= 3; continue; }
            if (tri == "（") {
                if (paren > 0) {
                    --paren;
                    pos -= 3;
                    if (paren == 0 && bracket == 0) skip_ws_before_postfix();
                    continue;
                }
                break;
            }
            if (tri == "］") { ++bracket; pos -= 3; continue; }
            if (tri == "［") {
                if (bracket > 0) {
                    --bracket;
                    pos -= 3;
                    if (paren == 0 && bracket == 0) skip_ws_before_postfix();
                    continue;
                }
                break;
            }
        }
        const unsigned char c = static_cast<unsigned char>(prefix[pos - 1]);
        if (c == '"') { in_ascii_quote = true; --pos; continue; }
        if (c == ')') { ++paren; --pos; continue; }
        if (c == '(') {
            if (paren > 0) {
                --paren;
                --pos;
                if (paren == 0 && bracket == 0) skip_ws_before_postfix();
                continue;
            }
            break;
        }
        if (c == ']') { ++bracket; --pos; continue; }
        if (c == '[') {
            if (bracket > 0) {
                --bracket;
                --pos;
                if (paren == 0 && bracket == 0) skip_ws_before_postfix();
                continue;
            }
            break;
        }
        if (paren > 0 || bracket > 0) { --pos; continue; }
        if (is_delim_ascii(c)) break;
        if (ends_with_fullwidth_delim(prefix.substr(0, pos))) break;
        --pos;
    }
    return pos;
}

// 在表达式链中定位最后一个顶层点号（支持 ASCII '.' 与全角 '．'，自动跳过字符串字面量）
bool find_last_dot_utf8(std::string_view chain, size_t& out_pos, size_t& out_len) noexcept {
    int paren = 0;
    int bracket = 0;
    QuoteScannerState qs;
    bool found = false;
    for (size_t i = 0; i < chain.size(); ) {
        if (const size_t n = qs.try_consume(chain, i); n > 0) {
            i += n;
            continue;
        }
        if (qs.in_string()) {
            ++i;
            continue;
        }
        if (chain.substr(i).starts_with("（")) { ++paren; i += 3; continue; }
        if (chain.substr(i).starts_with("）")) { if (paren > 0) --paren; i += 3; continue; }
        if (chain.substr(i).starts_with("［")) { ++bracket; i += 3; continue; }
        if (chain.substr(i).starts_with("］")) { if (bracket > 0) --bracket; i += 3; continue; }
        if (paren == 0 && bracket == 0 && chain.substr(i).starts_with("．")) {
            out_pos = i;
            out_len = 3;
            found = true;
            i += 3;
            continue;
        }
        const char c = chain[i];
        if (c == '(') ++paren;
        else if (c == ')' && paren > 0) --paren;
        else if (c == '[') ++bracket;
        else if (c == ']' && bracket > 0) --bracket;
        else if (c == '.' && paren == 0 && bracket == 0) {
            out_pos = i;
            out_len = 1;
            found = true;
        }
        ++i;
    }
    return found;
}

std::string describe_type(const eobjparse::Project* proj,
                          const SdkMetadataIndex* sdk,
                          uint32_t dt) {
    if (dt == 0u) return {};
    if (proj) {
        const std::string t = ec::core::type_name(*proj, dt);
        if (!t.empty() && !t.starts_with("类型_")) return t;
    }
    if (sdk) {
        const std::string t = sdk->resolve_type_name(dt);
        if (!t.empty()) return t;
    }
    if (proj) return ec::core::type_name(*proj, dt);
    eobjparse::Project empty_proj;
    const std::string t = ec::core::type_name(empty_proj, dt);
    return t.starts_with("类型_") ? std::string{} : t;
}

std::string resolve_sdk_lib_display_name(const SdkMetadataIndex* sdk, uint16_t slot) {
    if (sdk) {
        if (const auto* li = sdk->find_library_info(slot)) {
            if (!li->name.empty()) return li->name;
            if (!li->file_stem.empty()) return li->file_stem;
        }
    }
    return slot == 0u ? "系统核心支持库" : "扩展支持库";
}

std::string resolve_sdk_category_name(const SdkMetadataIndex* sdk, uint16_t slot, int16_t cat_id) {
    if (cat_id <= 0) return {};
    if (sdk) {
        if (const auto* li = sdk->find_library_info(slot)) {
            const size_t idx = static_cast<size_t>(cat_id - 1);
            if (idx < li->categories.size() && !li->categories[idx].empty()) {
                return li->categories[idx];
            }
        }
    }
    return {};
}

std::vector<ChainSegment> split_receiver_chain(std::string_view chain) {
    std::vector<ChainSegment> segs;
    int paren = 0;
    int bracket = 0;
    QuoteScannerState qs;
    size_t start = 0;

    auto push_seg = [&](std::string_view raw) {
        std::string s = trim_easy_ws_str(raw);
        if (s.empty()) return;
        ChainSegment seg;
        // 剥离尾部 [idx] / ［idx］ / (args) / （args），自动跳过字符串字面量内的括号
        while (!s.empty()) {
            bool stripped = false;
            if (s.back() == ']' || s.back() == ')') {
                const char close = s.back();
                const char open = (close == ']') ? '[' : '(';
                if (close == ')') seg.is_call = true;
                int d = 0;
                bool q_ascii = false;
                int q_cn = 0;
                size_t j = s.size();
                while (j > 0) {
                    if (q_ascii) {
                        --j;
                        if (s[j] == '"') q_ascii = false;
                        continue;
                    }
                    if (q_cn > 0) {
                        if (j >= 3) {
                            const std::string_view tri = std::string_view(s).substr(j - 3, 3);
                            if (tri == "”") { ++q_cn; j -= 3; continue; }
                            if (tri == "“") { --q_cn; j -= 3; continue; }
                        }
                        --j;
                        continue;
                    }
                    if (j >= 3 && std::string_view(s).substr(j - 3, 3) == "”") {
                        ++q_cn;
                        j -= 3;
                        continue;
                    }
                    --j;
                    if (s[j] == '"') { q_ascii = true; continue; }
                    if (s[j] == close) ++d;
                    else if (s[j] == open && --d == 0) break;
                }
                s.resize(j);
                s = trim_easy_ws_str(s);
                stripped = true;
            } else if (s.size() >= 3 && (s.substr(s.size() - 3) == "］" || s.substr(s.size() - 3) == "）")) {
                const bool is_p = (s.substr(s.size() - 3) == "）");
                if (is_p) seg.is_call = true;
                const std::string_view close_s = is_p ? "）" : "］";
                const std::string_view open_s = is_p ? "（" : "［";
                int d = 0;
                bool q_ascii = false;
                int q_cn = 0;
                size_t j = s.size();
                while (j > 0) {
                    if (q_ascii) {
                        --j;
                        if (s[j] == '"') q_ascii = false;
                        continue;
                    }
                    if (q_cn > 0) {
                        if (j >= 3) {
                            const std::string_view tri = std::string_view(s).substr(j - 3, 3);
                            if (tri == "”") { ++q_cn; j -= 3; continue; }
                            if (tri == "“") { --q_cn; j -= 3; continue; }
                        }
                        --j;
                        continue;
                    }
                    if (j >= 3 && std::string_view(s).substr(j - 3, 3) == "”") {
                        ++q_cn;
                        j -= 3;
                        continue;
                    }
                    if (s[j - 1] == '"') { q_ascii = true; --j; continue; }
                    if (j >= 3 && std::string_view(s).substr(j - 3, 3) == close_s) { ++d; j -= 3; }
                    else if (j >= 3 && std::string_view(s).substr(j - 3, 3) == open_s) {
                        j -= 3;
                        if (--d == 0) break;
                    } else {
                        --j;
                    }
                }
                s.resize(j);
                s = trim_easy_ws_str(s);
                stripped = true;
            }
            if (!stripped) break;
        }
        seg.name = std::move(s);
        if (!seg.name.empty()) segs.push_back(std::move(seg));
    };

    for (size_t i = 0; i < chain.size(); ) {
        if (const size_t n = qs.try_consume(chain, i); n > 0) {
            i += n;
            continue;
        }
        if (qs.in_string()) {
            ++i;
            continue;
        }
        if (chain.substr(i).starts_with("（")) { ++paren; i += 3; continue; }
        if (chain.substr(i).starts_with("）")) { if (paren > 0) --paren; i += 3; continue; }
        if (chain.substr(i).starts_with("［")) { ++bracket; i += 3; continue; }
        if (chain.substr(i).starts_with("］")) { if (bracket > 0) --bracket; i += 3; continue; }
        if (paren == 0 && bracket == 0 && chain.substr(i).starts_with("．")) {
            push_seg(chain.substr(start, i - start));
            i += 3;
            start = i;
            continue;
        }
        const char c = chain[i];
        if (c == '(') ++paren;
        else if (c == ')' && paren > 0) --paren;
        else if (c == '[') ++bracket;
        else if (c == ']' && bracket > 0) --bracket;
        else if (c == '.' && paren == 0 && bracket == 0) {
            push_seg(chain.substr(start, i - start));
            start = i + 1;
        }
        ++i;
    }
    push_seg(chain.substr(start));
    return segs;
}

bool sdk_cmd_allowed(const CompletionRequest& req, const SdkCommandMeta& cmd) noexcept {
    if (req.sdk) return req.sdk->command_available(cmd, request_target_os(req));
    return is_command_supported_on_os(cmd, request_target_os(req), false);
}

bool sdk_type_allowed(const CompletionRequest& req, const SdkTypeMeta& t) noexcept {
    if (req.sdk) return req.sdk->type_available(t, request_target_os(req));
    return is_type_supported_on_os(t, request_target_os(req), false);
}

const char* sdk_property_label(const SdkTypeMeta& owner, const SdkPropertyMeta& prop) noexcept {
    if (owner.is_enum) return "枚举值";
    if (prop.is_element) return "数据成员";
    if (edk::abi::HasFlag(prop.prop_state, edk::abi::PropertyState::ReadOnly)) return "只读属性";
    return owner.is_window_unit ? "组件属性" : "成员属性";
}

bool sdk_prop_allowed(const CompletionRequest& req,
                      const SdkTypeMeta& owner,
                      const SdkPropertyMeta& p) noexcept {
    if (p.is_element) return true;
    if (edk::runtime::is_universal_unit(owner.state)) return !is_universal_design_property(p);
    const bool live = req.sdk && req.sdk->has_live_lib_info(owner.library_slot);
    if (!live && p.prop_state == 0u) {
        return !owner.is_window_unit || request_target_os(req) == edk::abi::OsFlag::Windows;
    }
    const auto* li = req.sdk ? req.sdk->find_library_info(owner.library_slot) : nullptr;
    const bool legacy_sys = li && (li->req_sys_major < 3 ||
                                   (li->req_sys_major == 3 && li->req_sys_minor < 6));
    return is_property_supported_on_os(p, request_target_os(req), legacy_sys);
}

const SdkCommandMeta* find_sdk_command_for_req(const CompletionRequest& req,
                                               std::string_view name) {
    return req.sdk ? req.sdk->find_global_command(name, request_target_os(req)) : nullptr;
}

const SdkTypeMeta* find_sdk_type_for_req(const CompletionRequest& req,
                                         std::string_view name) {
    if (!req.sdk) return nullptr;
    if (const auto* tm = req.sdk->find_type_by_name(name)) {
        if (sdk_type_allowed(req, *tm)) return tm;
        for (const auto& t : req.sdk->types()) {
            if (t.name != name && (t.english.empty() || !ascii_iequal(t.english, name))) continue;
            if (sdk_type_allowed(req, t)) return &t;
        }
        return nullptr;
    }
    return nullptr;
}

const SdkCommandMeta* find_sdk_method_for_req(const CompletionRequest& req,
                                              uint32_t owner_type_id,
                                              std::string_view name) {
    if (!req.sdk) return nullptr;
    const auto* tm = req.sdk->find_type_by_id(owner_type_id);
    if (!tm || !sdk_type_allowed(req, *tm)) return nullptr;
    const auto* cmd = req.sdk->find_method(owner_type_id, name);
    return (cmd && sdk_cmd_allowed(req, *cmd)) ? cmd : nullptr;
}

const SdkPropertyMeta* find_sdk_property_for_req(const CompletionRequest& req,
                                                 uint32_t owner_type_id,
                                                 std::string_view name) {
    if (!req.sdk) return nullptr;
    const auto* tm = req.sdk->find_type_by_id(owner_type_id);
    if (!tm || !sdk_type_allowed(req, *tm)) return nullptr;
    const auto* prop = req.sdk->find_property(owner_type_id, name);
    return (prop && sdk_prop_allowed(req, *tm, *prop)) ? prop : nullptr;
}

ResolvedType resolve_type_from_name(const CompletionRequest& req,
                                    const LiveSymbolIndex& live,
                                    std::string_view type_name) {
    ResolvedType out;
    type_name = trim_easy_ws_sv(type_name);
    if (type_name.empty()) return out;

    for (const auto& st : live.structs) {
        if (st.name == type_name) {
            out.live_struct = &st;
            out.display_name = st.name;
            return out;
        }
    }
    for (const auto& cls : live.classes) {
        if (cls.name == type_name) {
            out.live_class = &cls;
            out.display_name = cls.name;
            return out;
        }
    }
    if (req.project) {
        for (const auto& dt : req.project->program.dataTypes) {
            if (dt.name == type_name) {
                out.type_id = dt.id;
                out.display_name = dt.name;
                return out;
            }
        }
        for (const auto& a : req.project->program.assemblies) {
            if (a.IsClass() && a.name == type_name) {
                out.type_id = a.id;
                out.display_name = a.name;
                return out;
            }
        }
        for (const auto& f : visible_forms(*req.project)) {
            if (f.name == type_name) {
                out.type_id = f.id;
                out.display_name = f.name;
                return out;
            }
        }
    }
    if (req.sdk) {
        if (const auto* tm = find_sdk_type_for_req(req, type_name)) {
            out.type_id = tm->type_id;
            out.display_name = tm->name;
            return out;
        }
    }
    if (req.project && req.sdk) {
        const uint32_t dt = resolve_type_name(*req.project, *req.sdk, type_name);
        if (dt != 0u) {
            out.type_id = dt;
            out.display_name = describe_type(req.project, req.sdk, dt);
            return out;
        }
    }
    if (type_name == "JSON" || type_name == "Json" || type_name == "json") {
        // 仅当已加载核心库导出且支持当前目标平台的 JSON 类型时解析为 kJsonDataType
        const auto* jt = req.sdk ? req.sdk->find_type_by_id(edk::abi::kJsonDataType) : nullptr;
        if (jt && sdk_type_allowed(req, *jt)) {
            out.type_id = edk::abi::kJsonDataType;
            out.display_name = "JSON";
            return out;
        }
    }
    return out;
}

ResolvedType make_resolved_from_id(const CompletionRequest& req,
                                   const LiveSymbolIndex& live,
                                   uint32_t dt) {
    ResolvedType out;
    if (dt == 0u) return out;
    if (req.project && !project_windows_enabled(*req.project) &&
        edk::ids::AllType(dt) == edk::ids::kKindForm) return out;
    if (req.sdk && edk::ids::IsLibraryDataType(dt)) {
        const auto* type = req.sdk->find_type_by_id(dt);
        if (type && !sdk_type_allowed(req, *type)) return out;
    }
    out.type_id = dt;
    out.display_name = describe_type(req.project, req.sdk, dt);
    if (!out.display_name.empty()) {
        for (const auto& st : live.structs) {
            if (st.name == out.display_name) { out.live_struct = &st; break; }
        }
        for (const auto& cls : live.classes) {
            if (cls.name == out.display_name) { out.live_class = &cls; break; }
        }
    }
    return out;
}

ResolvedType resolve_root_type(const CompletionRequest& req,
                               const LiveSymbolIndex& live,
                               const ChainSegment& root) {
    auto name_matches = [&](std::string_view cand, std::string_view eng = {}) -> bool {
        if (cand == root.name) return true;
        return static_cast<bool>(match_symbol_utf8(cand, eng, root.name, false, true));
    };

    if (root.is_call) {
        for (const auto& s : live.subs) {
            if (name_matches(s.name)) return resolve_type_from_name(req, live, s.return_type);
        }
        for (const auto& d : live.dll_cmds) {
            if (name_matches(d.name, d.api)) return resolve_type_from_name(req, live, d.return_type);
        }
        if (req.project) {
            for (const auto& h : req.project->program.handlers) {
                if (name_matches(h.name) && declaration_enabled(*req.project, h))
                    return make_resolved_from_id(req, live, h.resultType);
            }
            for (const auto& d : req.project->program.dllCommands) {
                if (name_matches(d.name, d.api)) return make_resolved_from_id(req, live, d.returnType);
            }
        }
        if (req.sdk) {
            if (const auto* cmd = find_sdk_command_for_req(req, root.name)) {
                return make_resolved_from_id(req, live, cmd->return_type);
            }
        }
        return {};
    }

    // 1) 实时未保存的局部 / 参数 / 程序集变量 / 全局变量优先
    for (const auto& v : live.active_locals) {
        if (name_matches(v.name)) return resolve_type_from_name(req, live, v.type_name);
    }
    for (const auto& v : live.active_params) {
        if (name_matches(v.name)) return resolve_type_from_name(req, live, v.type_name);
    }
    for (const auto& v : live.active_asm_vars) {
        if (name_matches(v.name)) return resolve_type_from_name(req, live, v.type_name);
    }
    for (const auto& v : live.globals) {
        if (name_matches(v.name)) return resolve_type_from_name(req, live, v.type_name);
    }

    // 2) 已保存工程的局部 / 参数 / 程序集 / 窗口组件 / 全局 / 窗体
    const auto* proj = req.project;
    if (!proj) return {};

    if (req.handler && !live.has_active_sub) {
        for (const auto& v : req.handler->localVariables)
            if (name_matches(v.name)) return make_resolved_from_id(req, live, v.type);
        for (const auto& v : req.handler->argumentVariables)
            if (name_matches(v.name)) return make_resolved_from_id(req, live, v.type);
    }
    if (req.assembly) {
        if (!live.has_active_asm) {
            for (const auto& v : req.assembly->variableList)
                if (name_matches(v.name)) return make_resolved_from_id(req, live, v.type);
        }
        if (req.assembly->owner != 0u) {
            for (const auto& f : visible_forms(*proj)) {
                if (f.id == req.assembly->owner) {
                    for (const auto& u : f.units)
                        if (name_matches(u.name)) return make_resolved_from_id(req, live, u.dataType);
                    if (name_matches(f.name)) return make_resolved_from_id(req, live, f.id);
                }
            }
        }
    }
    for (const auto& g : proj->program.globals)
        if (name_matches(g.name)) return make_resolved_from_id(req, live, g.type);
    for (const auto& f : visible_forms(*proj)) {
        if (name_matches(f.name)) return make_resolved_from_id(req, live, f.id);
        if (eobjparse::universal::is_form(f)) continue;
        for (const auto& u : f.units)
            if (name_matches(u.name)) return make_resolved_from_id(req, live, u.dataType);
    }
    return {};
}

ResolvedType step_member_type(const CompletionRequest& req,
                              const LiveSymbolIndex& live,
                              const ResolvedType& owner,
                              const ChainSegment& seg) {
    if (!owner.valid()) return {};
    const auto* proj = req.project;

    if (seg.is_call) {
        if (owner.live_class) {
            for (const auto& m : owner.live_class->methods) {
                if (m.name == seg.name) return resolve_type_from_name(req, live, m.return_type);
            }
        }
        if (edk::ids::IsLibraryDataType(owner.type_id) && req.sdk) {
            if (const auto* m = find_sdk_method_for_req(req, owner.type_id, seg.name))
                return make_resolved_from_id(req, live, m->return_type);
        }
        if (edk::ids::AllType(owner.type_id) == edk::ids::kKindForm && req.sdk) {
            if (const auto* m = find_sdk_method_for_req(req, window_root_type(req.sdk), seg.name))
                return make_resolved_from_id(req, live, m->return_type);
        }
        if (proj && edk::ids::AssemblyKindOf(owner.type_id) == edk::ids::AssemblyKind::Class) {
            uint32_t cur_cls = owner.type_id;
            std::unordered_set<uint32_t> seen_cls;
            while (cur_cls != 0u && cur_cls != 0xFFFFFFFFu && seen_cls.insert(cur_cls).second) {
                for (const auto& h : proj->program.handlers) {
                    if (h.assembly == cur_cls && h.name == seg.name)
                        return make_resolved_from_id(req, live, h.resultType);
                }
                const auto* cls_asm = proj->program.FindAssembly(cur_cls);
                cur_cls = (cls_asm && cls_asm->IsClass()) ? cls_asm->baseClass : 0u;
            }
        }
        return {};
    }

    if (owner.live_struct) {
        for (const auto& m : owner.live_struct->members) {
            if (m.name == seg.name) return resolve_type_from_name(req, live, m.type_name);
        }
    }
    if (proj && edk::ids::IsUserDataType(owner.type_id)) {
        for (const auto& dt : proj->program.dataTypes) {
            if (dt.id == owner.type_id) {
                for (const auto& m : dt.memberList)
                    if (m.name == seg.name) return make_resolved_from_id(req, live, m.type);
            }
        }
    }
    if (proj && edk::ids::AllType(owner.type_id) == edk::ids::kKindForm) {
        for (const auto& f : visible_forms(*proj)) {
            if (f.id == owner.type_id) {
                for (const auto& u : f.units)
                    if (u.name == seg.name) return make_resolved_from_id(req, live, u.dataType);
            }
        }
        if (req.sdk) {
            if (const auto* p = find_sdk_property_for_req(req, window_root_type(req.sdk), seg.name))
                return make_resolved_from_id(req, live, p->value_type);
        }
    }
    if (edk::ids::IsLibraryDataType(owner.type_id) && req.sdk) {
        if (const auto* p = find_sdk_property_for_req(req, owner.type_id, seg.name))
            return make_resolved_from_id(req, live, p->value_type);
    }
    return {};
}

ResolvedType resolve_receiver_expr(const CompletionRequest& req,
                                   const LiveSymbolIndex& live,
                                   std::string_view recv_expr) {
    const auto segs = split_receiver_chain(recv_expr);
    if (segs.empty()) return {};
    ResolvedType cur = resolve_root_type(req, live, segs[0]);
    for (size_t i = 1; i < segs.size() && cur.valid(); ++i) {
        cur = step_member_type(req, live, cur, segs[i]);
    }
    return cur;
}

} // namespace completion_detail

} // namespace easycore_ide::core
