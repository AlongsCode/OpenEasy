#include "ide_commands_internal.hpp"
#include "dialogs_assets.h"
#include "ide_designer_provider.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>

namespace easycore_ide {

// ---- 声明 / 资源插入与设计器组件摆放 / 撤销重做命令 ----------------------------

bool append_decl_row_in_editor(IdeApp& app,
                               alg_widget ed,
                               const std::string& decl_block_utf8,
                               int32_t focus_decl_kind,
                               bool start_edit_name) {
    if (is_debug_readonly(app)) return false;
    if (!ed) return false;
    std::string src = export_code_editor_source_utf8(ed);
    if (!src.empty() && src.back() != '\n') src.push_back('\n');
    src += decl_block_utf8;
    if (!src.empty() && src.back() != '\n') src.push_back('\n');

    int32_t err_ln = 0;
    if (!algui_code_editor_replace_source_undoable(ed, src.c_str(), &err_ln)) {
        log_out(app, ALG_CONSOLE_WARN, "插入声明行失败（语法行 " + std::to_string(err_ln) + "）");
        return false;
    }
    mark_code_editor_unsaved(app, ed);

    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = rc - 1;
    if (focus_decl_kind != ALGUI_CODE_DECL_NONE) {
        for (int32_t r = rc - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) == focus_decl_kind) {
                target_row = r;
                break;
            }
        }
    }
    if (target_row >= 0 && target_row < rc) {
        algui_code_editor_scroll_to_row(ed, target_row);
        algui_code_editor_focus_cell(ed, target_row, 0, start_edit_name ? 1 : 0);
    }
    refresh_locate_toolbar(app);
    return true;
}


std::string next_unique_decl_name(std::string_view src, const char* prefix) {
    for (int i = 1; i < 1000; ++i) {
        std::string cand = std::string(prefix) + std::to_string(i);
        if (src.find(cand) == std::string_view::npos) return cand;
    }
    return std::string(prefix) + "_新";
}


void insert_global_var_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    open_doc_by_key(app, "code:globals");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur_src = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur_src, "全局变量");
    const std::string decl = app.general_settings.decl_insert_with_defaults
        ? (".全局变量 " + nm + ", 整数型\n")
        : (".全局变量 " + nm + "\n");
    if (append_decl_row_in_editor(app, ed, decl, ALGUI_CODE_DECL_GLOBAL, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新全局变量: " + nm);
        sync_status_and_title(app, ("已插入新全局变量: " + nm).c_str());
    }
}


void insert_constant_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    open_doc_by_key(app, "code:constants");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur, "常量");
    const std::string decl = app.general_settings.decl_insert_with_defaults
        ? (".常量 " + nm + ", \"\"\n")
        : (".常量 " + nm + "\n");
    if (append_decl_row_in_editor(app, ed, decl, ALGUI_CODE_DECL_CONSTANT, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新常量: " + nm);
        sync_status_and_title(app, ("已插入新常量: " + nm).c_str());
    }
}


void insert_long_text_constant_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    open_doc_by_key(app, "code:constants");
    if (!ensure_project_doc_ready(app)) return;
    (void)sync_all_code_editors_to_doc(app);
    auto& raw_proj = app.project_doc.raw;
    const std::string cname = core::generate_unique_res_name(
        raw_proj, edk::ids::ResourceKind::Constant, "常量");
    uint32_t max_serial = raw_proj.program.allocatedId;
    for (const auto& existing_c : raw_proj.resource.constants) {
        const uint32_t low = existing_c.id & 0x00FFFFFFu;
        if (low >= max_serial) max_serial = low + 1u;
    }
    if (max_serial == 0u) max_serial = 1u;
    eobjparse::sections::ResourceConstant rc;
    rc.id = edk::ids::SetLow24((1u << 28u) | edk::ids::kKindResource, max_serial);
    raw_proj.program.allocatedId = max_serial + 1u;
    rc.kind = edk::ids::ResourceKind::Constant;
    rc.type = eobjparse::sections::kConstantLongTextFlag;
    rc.hidden = false;
    rc.name = cname;
    rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
    rc.decodedValue.text.clear();
    rc.decodedValue.textHasNul = true;
    rc.decodedValue.textLengthZero = false;
    rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw_proj.Charset());
    rc.complete = true;
    raw_proj.resource.constants.push_back(std::move(rc));
    raw_proj.resource.rawConstantCollection.clear();
    raw_proj.resource.present = true;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    reload_open_constants_tab(app);
    if (alg_widget ed = app.active_code_editor()) {
        const int32_t rc_n = algui_code_editor_row_count(ed);
        for (int32_t r = rc_n - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_CONSTANT) continue;
            const char* n0 = algui_code_editor_cell_text(ed, r, 0);
            if (n0 && core::trim_ascii_sv(n0) == cname) {
                algui_code_editor_scroll_to_row(ed, r);
                algui_code_editor_focus_cell(ed, r, 1, 0);
                break;
            }
        }
    }
    const std::string msg = "已新建长文本常量「" + cname + "」(双击常量值编辑文本)";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void insert_binary_resource_cmd(IdeApp& app, edk::ids::ResourceKind kind, int32_t after_row) {
    if (is_debug_readonly(app) || app.safe_view_only) return;
    if (kind != edk::ids::ResourceKind::Picture && kind != edk::ids::ResourceKind::Sound) return;
    open_doc_by_key(app, "code:resources");
    if (!ensure_project_doc_ready(app)) return;
    uint32_t anchor_id = 0u;
    if (after_row >= 0) {
        if (alg_widget ed = app.active_code_editor()) {
            anchor_id = resolve_resource_id_at_row(app, ed, after_row);
        }
    }
    (void)sync_all_code_editors_to_doc(app);
    auto& raw_proj = app.project_doc.raw;
    const bool is_sound = (kind == edk::ids::ResourceKind::Sound);
    const std::string rname = core::generate_unique_res_name(raw_proj, kind, "资源_");
    uint32_t max_serial = raw_proj.program.allocatedId;
    for (const auto& existing_c : raw_proj.resource.constants) {
        const uint32_t low = existing_c.id & 0x00FFFFFFu;
        if (low >= max_serial) max_serial = low + 1u;
    }
    if (max_serial == 0u) max_serial = 1u;
    eobjparse::sections::ResourceConstant rc;
    const uint32_t hi = is_sound ? ((3u << 28u) | edk::ids::kKindResource)
                                 : ((2u << 28u) | edk::ids::kKindResource);
    rc.id = edk::ids::SetLow24(hi, max_serial);
    raw_proj.program.allocatedId = max_serial + 1u;
    rc.kind = kind;
    rc.type = 0;
    rc.hidden = false;
    rc.name = rname;
    rc.decodedValue = eobjparse::sections::ConstantValue{};
    rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
    rc.decodedValue.binary.clear();
    rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw_proj.Charset());
    rc.rawBody.clear();
    rc.complete = true;
    bool inserted_after_anchor = false;
    if (anchor_id != 0u) {
        auto& vec = raw_proj.resource.constants;
        for (auto it = vec.begin(); it != vec.end(); ++it) {
            if (it->id == anchor_id) {
                vec.insert(std::next(it), std::move(rc));
                inserted_after_anchor = true;
                break;
            }
        }
    }
    if (!inserted_after_anchor) raw_proj.resource.constants.push_back(std::move(rc));
    raw_proj.resource.rawConstantCollection.clear();
    raw_proj.resource.present = true;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    reload_open_resources_tab(app);
    if (alg_widget ed = app.active_code_editor()) {
        const int32_t rc_n = algui_code_editor_row_count(ed);
        for (int32_t r = rc_n - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_RESOURCE) continue;
            const char* n0 = algui_code_editor_cell_text(ed, r, 0);
            if (n0 && core::trim_ascii_sv(n0) == rname) {
                algui_code_editor_scroll_to_row(ed, r);
                algui_code_editor_focus_cell(ed, r, 1, 0);
                break;
            }
        }
    }
    const std::string msg = std::string("已新建资源「") + rname + "」(双击内容导入/编辑)";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}

void insert_datatype_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    open_doc_by_key(app, "code:datatypes");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur, "数据类型");
    const std::string decl = app.general_settings.decl_insert_with_defaults
        ? ("\n.数据类型 " + nm + "\n    .成员 成员1, 整数型\n")
        : ("\n.数据类型 " + nm + "\n");
    if (append_decl_row_in_editor(app, ed, decl, ALGUI_CODE_DECL_DATA_TYPE, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新数据类型: " + nm);
        sync_status_and_title(app, ("已插入新数据类型: " + nm).c_str());
    }
}


void insert_dll_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    open_doc_by_key(app, "code:dll");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur, "动态库命令");
    if (append_decl_row_in_editor(
            app, ed, "\n.DLL命令 " + nm + "\n.DLL库 \n.DLL入口 \n",
            ALGUI_CODE_DECL_DLL_CMD, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新动态库命令: " + nm);
        sync_status_and_title(app, ("已插入新动态库命令: " + nm).c_str());
    }
}


void insert_current_unit_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    std::string key;
    bool is_form = false;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
        key = app.doc_list[static_cast<size_t>(sel)].key;
        is_form = (app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form);
    }
    if (key == "code:globals") {
        insert_global_var_cmd(app);
        return;
    }
    if (key == "code:datatypes") {
        insert_datatype_cmd(app);
        return;
    }
    if (key == "code:constants") {
        insert_constant_cmd(app);
        return;
    }
    if (key == "code:resources") {
        insert_binary_resource_cmd(app, edk::ids::ResourceKind::Picture);
        return;
    }
    if (key == "code:dll") {
        insert_dll_cmd(app);
        return;
    }

    // 程序集代码页或窗体页：插入新子程序
    if (is_form) {
        select_doc_tab(app, std::clamp(app.last_code_tab_index, 1,
            std::max<int32_t>(1, static_cast<int32_t>(app.doc_list.size()) - 1)));
    }
    if (app.has_loaded_project) {
        insert_subprogram_cmd(app);
    } else if (alg_widget ed = app.active_code_editor()) {
        const std::string cur = export_code_editor_source_utf8(ed);
        const std::string nm = next_unique_decl_name(cur, "子程序");
        if (append_decl_row_in_editor(app, ed,
                "\n.子程序 " + nm + "\n\n返回 ()\n",
                ALGUI_CODE_DECL_SUB, true)) {
            log_out(app, ALG_CONSOLE_INFO, "已插入新子程序: " + nm);
            sync_status_and_title(app, ("已插入新子程序: " + nm).c_str());
        }
    }
}


void default_size_for_component(const char* comp_name_utf8, int32_t& w, int32_t& h) {
    w = 96; h = 28;
    if (!comp_name_utf8) return;
    const std::string nm(comp_name_utf8);
    if (nm == "按钮") { w = 88; h = 30; }
    else if (nm == "编辑框" || nm == "组合框") { w = 140; h = 26; }
    else if (nm == "标签" || nm == "透明标签" || nm == "选择框" || nm == "单选框") { w = 96; h = 24; }
    else if (nm == "选择夹") { w = 220; h = 120; }
    else if (nm == "超级列表框" || nm == "树型框") { w = 180; h = 120; }
    else if (nm == "工具条" || nm == "状态条") { w = 220; h = 28; }
    else if (nm == "分组框" || nm == "图片框" || nm == "画板" || nm == "列表框" || nm == "选择列表框") { w = 156; h = 96; }
    else if (nm == "进度条" || nm == "滑块条" || nm == "横向滚动条") { w = 150; h = 22; }
    else if (nm == "纵向滚动条") { w = 22; h = 110; }
}


void disarm_toolbox_tool(IdeApp& app, bool quiet) {
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0;
    if (app.tb_list && !app.visible_toolbox_indices.empty()) {
        const int32_t first_idx = app.visible_toolbox_indices.front();
        if (first_idx >= 0 && static_cast<size_t>(first_idx) < app.toolbox_items.size() &&
            app.toolbox_items[static_cast<size_t>(first_idx)].name == "指针") {
            algui_list_view_set_selected(app.tb_list, 0);
        }
    }
    if (!quiet) sync_status_and_title(app, "设计模式: 指针选择");
}


bool is_designer_unit_locked(const IdeApp& app, size_t unit_index) {
    if (is_debug_readonly(app)) return true;
    const auto& units = active_designer(app).units(app);
    if (unit_index == 0 || unit_index >= units.size()) return false;
    return app.locked_unit_ids.count(units[unit_index].id) != 0;
}


bool is_active_tab_form(const IdeApp& app) {
    if (is_project_windowless(app) || !app.doc_tabs || count_visible_doc_tabs(app) == 0) return false;
    const int32_t sel = algui_tab_selected(app.doc_tabs);
    if (sel < 0 || is_doc_tab_hidden(app, sel)) return false;
    if (static_cast<size_t>(sel) < app.doc_list.size()) {
        return app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form;
    }
    return sel == 0;
}


uint32_t active_designer_form_id(const IdeApp& app) {
    if (app.project_doc.loaded && app.active_form_index >= 0 &&
        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size()) {
        const auto& f = app.project_doc.raw.resource.forms[static_cast<size_t>(app.active_form_index)];
        return f.id ? f.id : (0x52010001u + static_cast<uint32_t>(app.active_form_index));
    }
    return app.fne_host.active_form_id() ? app.fne_host.active_form_id() : 0x52010001u;
}


bool capture_current_designer_state(IdeApp& app, const char* label, core::DesignerFormState& out) {
    return active_designer(app).capture_undo(app, label, out);
}


void push_captured_designer_undo(IdeApp& app, core::DesignerFormState before) {
    if (before.units.empty() && before.layout_json.empty()) return;
    app.designer_undo[active_designer_form_id(app)].push_before(std::move(before));
}


void push_designer_undo_snapshot(IdeApp& app, const char* action_label) {
    core::DesignerFormState st;
    if (capture_current_designer_state(app, action_label, st)) {
        push_captured_designer_undo(app, std::move(st));
    }
}


bool restore_designer_form_state(IdeApp& app, const core::DesignerFormState& st) {
    return active_designer(app).restore_undo(app, st);
}


bool designer_undo_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return false;
    if (!active_designer(app).is_ready(app)) return false;
    const uint32_t fid = active_designer_form_id(app);
    auto it = app.designer_undo.find(fid);
    if (it == app.designer_undo.end() || !it->second.can_undo()) {
        sync_status_and_title(app, "当前设计窗没有可撤销的操作");
        return false;
    }
    core::DesignerFormState current;
    if (!capture_current_designer_state(app, "", current)) return false;
    core::DesignerFormState target;
    if (!it->second.undo(current, target)) return false;
    if (!restore_designer_form_state(app, target)) return false;
    const std::string msg = target.action_label.empty()
        ? std::string("已撤销设计窗操作")
        : ("已撤销设计窗操作: " + target.action_label);
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}


bool designer_redo_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return false;
    if (!active_designer(app).is_ready(app)) return false;
    const uint32_t fid = active_designer_form_id(app);
    auto it = app.designer_undo.find(fid);
    if (it == app.designer_undo.end() || !it->second.can_redo()) {
        sync_status_and_title(app, "当前设计窗没有可重做的操作");
        return false;
    }
    core::DesignerFormState current;
    if (!capture_current_designer_state(app, "", current)) return false;
    core::DesignerFormState target;
    if (!it->second.redo(current, target)) return false;
    if (!restore_designer_form_state(app, target)) return false;
    const std::string msg = target.action_label.empty()
        ? std::string("已重做设计窗操作")
        : ("已重做设计窗操作: " + target.action_label);
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}


size_t find_container_unit_at_form_point(const IdeApp& app, int32_t form_x, int32_t form_y) {
    const auto& designer = active_designer(app);
    const auto& units = designer.units(app);
    if (units.size() <= 1) return 0;
    const DesignerClientSize cli = designer.client_size(app);
    const float fw = static_cast<float>(std::max<int32_t>(1, cli.width > 0 ? cli.width : app.form_w));
    const float fh = static_cast<float>(std::max<int32_t>(1, cli.height > 0 ? cli.height : app.form_h));
    const alg_rect form_client{0.0f, 0.0f, fw, fh};
    const float px = static_cast<float>(form_x);
    const float py = static_cast<float>(form_y);
    size_t best_idx = 0;
    int best_depth = -1;
    uint32_t best_z = UINT32_MAX;
    for (size_t i = 1; i < units.size(); ++i) {
        if (!units[i].design_visible) continue;
        if (!app.fne_host.is_unit_type_container(units[i].data_type)) continue;
        const alg_rect ur = unit_rect_in_canvas_coord(units, i, form_client);
        const alg_rect clip = unit_parent_clip_in_canvas(units, i, form_client);
        const alg_rect vis = intersect_rects(ur, clip);
        if (vis.w > 0.0f && vis.h > 0.0f &&
            px >= vis.x && px <= vis.x + vis.w && py >= vis.y && py <= vis.y + vis.h) {
            const int d = unit_ancestor_depth(units, i);
            if (d > best_depth || (d == best_depth && units[i].z_order < best_z)) {
                best_depth = d;
                best_z = units[i].z_order;
                best_idx = i;
            }
        }
    }
    return best_idx;
}


void place_component_at_rect(IdeApp& app, const char* comp_name_utf8, uint32_t explicit_data_type,
                             int32_t x, int32_t y, int32_t w, int32_t h, bool use_default_size,
                             uint32_t explicit_parent_id) {
    if (is_debug_readonly(app) || app.safe_view_only) return;
    if (!comp_name_utf8 || std::strcmp(comp_name_utf8, "指针") == 0) {
        disarm_toolbox_tool(app);
        return;
    }
    (void)active_designer(app).place_unit(
        app, comp_name_utf8, explicit_data_type, x, y, w, h, use_default_size, explicit_parent_id);
}


void place_component_from_toolbox(IdeApp& app, const char* comp_name_utf8,
                                  uint32_t explicit_data_type) {
    if (is_debug_readonly(app) || app.safe_view_only) return;
    if (!comp_name_utf8 || std::strcmp(comp_name_utf8, "指针") == 0) {
        disarm_toolbox_tool(app);
        return;
    }
    auto& designer = active_designer(app);
    int32_t w = 96, h = 28;
    default_size_for_component(comp_name_utf8, w, h);
    const int32_t step = app.toolbox_drop_seq++;
    const uint32_t dt = explicit_data_type != 0u
        ? explicit_data_type
        : app.fne_host.find_unit_type_by_name(comp_name_utf8);
    if (dt != 0u && app.fne_host.is_unit_type_function_provider(dt)) {
        w = 32;
        h = 32;
    }
    // 若当前单选了一个容器组件（如分组框/选择夹），双击组件箱直接放入该容器内部（对齐 MFC）
    if (dt != 0u && !app.fne_host.is_unit_type_function_provider(dt)) {
        const auto& units = designer.units(app);
        const size_t sel_cnt = app.selected_live_units.empty()
            ? (app.selected_live_unit > 0 && app.selected_live_unit < units.size() ? 1u : 0u)
            : app.selected_live_units.size();
        const size_t sel_u = !app.selected_live_units.empty() ? app.selected_live_units.front() : app.selected_live_unit;
        if (sel_cnt == 1u && sel_u > 0u && sel_u < units.size() &&
            units[sel_u].design_visible &&
            app.fne_host.is_unit_type_container(units[sel_u].data_type)) {
            const int32_t cw = std::max<int32_t>(32, units[sel_u].width);
            const int32_t ch = std::max<int32_t>(32, units[sel_u].height);
            const int32_t min_cy = app.fne_host.is_unit_type_tab(units[sel_u].data_type) ? 30 : 20;
            const int32_t max_cx = std::max<int32_t>(12, cw - w - 8);
            const int32_t max_cy = std::max<int32_t>(min_cy, ch - h - 8);
            const int32_t cx = 12 + ((step * 16) % std::max<int32_t>(1, max_cx - 12));
            const int32_t cy = min_cy + ((step * 16) % std::max<int32_t>(1, max_cy - min_cy));
            place_component_at_rect(app, comp_name_utf8, dt, cx, cy, w, h, /*use_default_size=*/false, units[sel_u].id);
            return;
        }
    }
    const DesignerClientSize cli = designer.client_size(app);
    const int32_t cli_w = (cli.width > 0) ? cli.width : std::max<int32_t>(120, app.form_w - 16);
    const int32_t cli_h = (cli.height > 0) ? cli.height : std::max<int32_t>(80, app.form_h - 39);
    const int32_t max_x = std::max<int32_t>(20, cli_w - w - 8);
    const int32_t max_y = std::max<int32_t>(20, cli_h - h - 8);
    const int32_t x = 16 + ((step * 24) % std::max<int32_t>(1, max_x - 16));
    const int32_t y = 16 + ((step * 20) % std::max<int32_t>(1, max_y - 16));
    place_component_at_rect(app, comp_name_utf8, explicit_data_type, x, y, w, h, /*use_default_size=*/false);
}

} // namespace easycore_ide
