#include "ide_core/ide_ai_agent_internal.hpp"

#include "ec_core/ec_formatter.h"
#include "ide_core/ide_ez_project_io.hpp"
#include "eobjparse/universal_layout.hpp"

#include <yyjson.h>

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core {

using namespace ai_detail;

namespace {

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

} // namespace

namespace ai_detail {

AiToolExecutionResult tool_get_project_overview(IdeProjectDoc& doc, const SdkMetadataIndex& sdk) {
    MutDocPtr m(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(m.get());
    yyjson_mut_doc_set_root(m.get(), root);
    yyjson_mut_obj_add_bool(m.get(), root, "ok", true);

    const auto& proj = doc.raw;
    const bool is_uni = proj.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
    const bool is_ez = (doc.project_format == ProjectFormat::EzDir) || is_ez_project_path_utf8(doc.path_utf8);
    add_str(m.get(), root, "projectName", proj.userInfo.programName);
    add_str(m.get(), root, "projectFormat", is_ez ? "easy" : "e");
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
        // 多词严格 AND 无命中时的 OR 回退匹配：比如一次搜 "读入文件 写到文件" 或 "取现行时间 取启动时间"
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

} // namespace ai_detail

} // namespace easycore_ide::core
