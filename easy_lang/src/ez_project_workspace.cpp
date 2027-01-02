#include "ez_project_internal.hpp"

namespace easy_lang {

// 3. .easy/<stem>.workspace.json Reader / Writer

bool parse_ez_workspace_state(std::string_view jsonc_utf8, EzWorkspaceState& out, std::string* error) {
    using namespace ez_proj_detail;

    const std::string_view clean = strip_bom(jsonc_utf8);
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(clean.data()), clean.size(), kJsoncReadFlags, nullptr, &err);
    if (!doc) {
        if (error) {
            *error = std::string("workspace.json 解析失败 (byte ") + std::to_string(err.pos) + "): " +
                     (err.msg ? err.msg : "unknown error");
        }
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        if (error) *error = "workspace.json 根节点必须是对象";
        return false;
    }

    EzWorkspaceState ws;
    ws.version = get_u32(root, "version", 1);

    if (yyjson_val* tabs = yyjson_obj_get(root, "openTabs"); tabs && yyjson_is_arr(tabs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(tabs, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            EzOpenTab tab;
            tab.file = normalize_posix_path(get_str(item, "file"));
            tab.kind = get_str(item, "kind", "code");
            tab.pinned = get_bool(item, "pinned", false);
            if (!tab.file.empty()) ws.open_tabs.push_back(std::move(tab));
        }
    }

    ws.active_tab = normalize_posix_path(get_str(root, "activeTab"));

    // Accept both "cursors" (canonical) and "editors" (compatible alias).
    yyjson_val* curs = yyjson_obj_get(root, "cursors");
    if (!curs) curs = yyjson_obj_get(root, "editors");
    if (curs && yyjson_is_obj(curs)) {
        size_t idx = 0, max = 0;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(curs, idx, max, k, v) {
            if (!yyjson_is_str(k) || !yyjson_is_obj(v)) continue;
            const std::string file = normalize_posix_path(std::string_view(yyjson_get_str(k), yyjson_get_len(k)));
            EzEditorCursor c;
            c.line = get_u32(v, "line", 1);
            c.col = get_u32(v, "col", 1);
            c.scroll_y = get_i32(v, "scrollY", 0);
            if (yyjson_val* folded = yyjson_obj_get(v, "foldedSubs"); folded && yyjson_is_arr(folded)) {
                size_t fi = 0, fmax = 0;
                yyjson_val* fn = nullptr;
                yyjson_arr_foreach(folded, fi, fmax, fn) {
                    if (yyjson_is_str(fn)) {
                        c.folded_subs.emplace_back(yyjson_get_str(fn), yyjson_get_len(fn));
                    }
                }
            }
            ws.cursors[file] = std::move(c);
        }
    }

    if (yyjson_val* bps = yyjson_obj_get(root, "breakpoints"); bps && yyjson_is_arr(bps)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(bps, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            EzBreakpoint bp;
            bp.file = normalize_posix_path(get_str(item, "file"));
            bp.line = get_u32(item, "line", 1);
            bp.enabled = get_bool(item, "enabled", true);
            bp.condition = get_str(item, "condition");
            bp.hit_count = get_u32(item, "hitCount", 0);
            bp.log_message = get_str(item, "logMessage");
            if (!bp.file.empty()) ws.breakpoints.push_back(std::move(bp));
        }
    }

    if (yyjson_val* watches = yyjson_obj_get(root, "watches"); watches && yyjson_is_arr(watches)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(watches, idx, max, item) {
            if (yyjson_is_str(item)) {
                ws.watches.emplace_back(yyjson_get_str(item), yyjson_get_len(item));
            }
        }
    }

    if (yyjson_val* libs = yyjson_obj_get(root, "ideEnabledLibraries"); libs && yyjson_is_arr(libs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(libs, idx, max, item) {
            if (yyjson_is_str(item)) {
                ws.ide_enabled_libraries.emplace_back(yyjson_get_str(item), yyjson_get_len(item));
            }
        }
    }

    ws.active_condition_profile = get_str(root, "activeConditionProfile");

    if (yyjson_val* tgt = yyjson_obj_get(root, "activeBuildTarget"); tgt && yyjson_is_obj(tgt)) {
        ws.active_build_target.present = true;
        ws.active_build_target.os = get_str(tgt, "os");
        ws.active_build_target.arch = get_str(tgt, "arch");
        ws.active_build_target.link = get_str(tgt, "link");
        ws.active_build_target.debug = get_bool(tgt, "debug", true);
    }

    yyjson_doc_free(doc);
    out = std::move(ws);
    return true;
}

std::string write_ez_workspace_state(const EzWorkspaceState& ws, bool pretty) {
    using namespace ez_proj_detail;

    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return {};
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    yyjson_mut_obj_add_uint(doc, root, "version", ws.version);

    yyjson_mut_val* tabs = yyjson_mut_arr(doc);
    for (const auto& t : ws.open_tabs) {
        yyjson_mut_val* obj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, obj, "file", t.file.data(), t.file.size());
        yyjson_mut_obj_add_strncpy(doc, obj, "kind", t.kind.data(), t.kind.size());
        yyjson_mut_obj_add_bool(doc, obj, "pinned", t.pinned);
        yyjson_mut_arr_append(tabs, obj);
    }
    yyjson_mut_obj_add_val(doc, root, "openTabs", tabs);

    yyjson_mut_obj_add_strncpy(doc, root, "activeTab", ws.active_tab.data(), ws.active_tab.size());

    yyjson_mut_val* curs = yyjson_mut_obj(doc);
    for (const auto& [file, c] : ws.cursors) {
        yyjson_mut_val* cobj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_uint(doc, cobj, "line", c.line);
        yyjson_mut_obj_add_uint(doc, cobj, "col", c.col);
        yyjson_mut_obj_add_sint(doc, cobj, "scrollY", c.scroll_y);
        if (!c.folded_subs.empty()) {
            yyjson_mut_val* farr = yyjson_mut_arr(doc);
            for (const auto& s : c.folded_subs) {
                yyjson_mut_arr_add_strncpy(doc, farr, s.data(), s.size());
            }
            yyjson_mut_obj_add_val(doc, cobj, "foldedSubs", farr);
        }
        yyjson_mut_val* fk = yyjson_mut_strncpy(doc, file.data(), file.size());
        yyjson_mut_obj_add(curs, fk, cobj);
    }
    yyjson_mut_obj_add_val(doc, root, "cursors", curs);

    yyjson_mut_val* bps = yyjson_mut_arr(doc);
    for (const auto& bp : ws.breakpoints) {
        yyjson_mut_val* obj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, obj, "file", bp.file.data(), bp.file.size());
        yyjson_mut_obj_add_uint(doc, obj, "line", bp.line);
        yyjson_mut_obj_add_bool(doc, obj, "enabled", bp.enabled);
        if (!bp.condition.empty()) {
            yyjson_mut_obj_add_strncpy(doc, obj, "condition", bp.condition.data(), bp.condition.size());
        }
        if (bp.hit_count > 0) {
            yyjson_mut_obj_add_uint(doc, obj, "hitCount", bp.hit_count);
        }
        if (!bp.log_message.empty()) {
            yyjson_mut_obj_add_strncpy(doc, obj, "logMessage", bp.log_message.data(), bp.log_message.size());
        }
        yyjson_mut_arr_append(bps, obj);
    }
    yyjson_mut_obj_add_val(doc, root, "breakpoints", bps);

    if (!ws.watches.empty()) {
        yyjson_mut_val* warr = yyjson_mut_arr(doc);
        for (const auto& w : ws.watches) {
            yyjson_mut_arr_add_strncpy(doc, warr, w.data(), w.size());
        }
        yyjson_mut_obj_add_val(doc, root, "watches", warr);
    }

    yyjson_mut_val* ide_libs = yyjson_mut_arr(doc);
    for (const auto& lib : ws.ide_enabled_libraries) {
        yyjson_mut_arr_add_strncpy(doc, ide_libs, lib.data(), lib.size());
    }
    yyjson_mut_obj_add_val(doc, root, "ideEnabledLibraries", ide_libs);

    if (!ws.active_condition_profile.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "activeConditionProfile",
                                   ws.active_condition_profile.data(),
                                   ws.active_condition_profile.size());
    }

    if (ws.active_build_target.present) {
        yyjson_mut_val* tgt = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, tgt, "os", ws.active_build_target.os.data(), ws.active_build_target.os.size());
        yyjson_mut_obj_add_strncpy(doc, tgt, "arch", ws.active_build_target.arch.data(), ws.active_build_target.arch.size());
        yyjson_mut_obj_add_strncpy(doc, tgt, "link", ws.active_build_target.link.data(), ws.active_build_target.link.size());
        yyjson_mut_obj_add_bool(doc, tgt, "debug", ws.active_build_target.debug);
        yyjson_mut_obj_add_val(doc, root, "activeBuildTarget", tgt);
    }

    std::string out = serialize_mut_doc(doc, pretty);
    yyjson_mut_doc_free(doc);
    return out;
}

bool load_ez_workspace_state_file(const std::filesystem::path& path, EzWorkspaceState& out, std::string* error) {
    std::string raw;
    if (!ez_proj_detail::read_text_file(path, raw, error)) return false;
    return parse_ez_workspace_state(raw, out, error);
}

bool save_ez_workspace_state_file(const std::filesystem::path& path, const EzWorkspaceState& state, std::string* error) {
    return ez_proj_detail::write_text_file(path, write_ez_workspace_state(state, true), error);
}

} // namespace easy_lang
