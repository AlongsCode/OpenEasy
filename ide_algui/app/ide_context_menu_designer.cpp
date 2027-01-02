#include "ide_context_menu_internal.hpp"
#include "dialogs_config.h"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace easycore_ide {

bool handle_design_form_menubar_click(IdeApp& app, float click_x, float bar_left, float bar_bottom,
                                      bool open_editor_direct) {
    if (!app.project_doc.loaded || app.project_doc.raw.resource.forms.empty()) return false;
    const size_t fi = (app.active_form_index >= 0 &&
                       static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size())
                          ? static_cast<size_t>(app.active_form_index)
                          : 0u;
    const auto& menus = app.project_doc.raw.resource.forms[fi].menus;
    auto clean_caption = [](const std::string& raw) -> std::string {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '&') {
                if (i + 1 < raw.size() && raw[i + 1] == '&') {
                    out.push_back('&');
                    ++i;
                }
                continue;
            }
            out.push_back(raw[i]);
        }
        return out;
    };
    auto approx_px = [](const std::string& s) -> float {
        float w = 0.0f;
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) { w += 7.0f; ++i; }
            else if ((c & 0xE0) == 0xC0) { w += 10.0f; i += 2; }
            else if ((c & 0xF0) == 0xE0) { w += 12.5f; i += 3; }
            else { w += 13.0f; i += 4; }
        }
        return std::max(24.0f, w);
    };

    struct TopSlot {
        size_t idx = 0;
        float x0 = 0.0f;
        float x1 = 0.0f;
    };
    std::vector<TopSlot> tops;
    float cur_x = bar_left + 7.0f;
    for (size_t i = 0; i < menus.size(); ++i) {
        if (menus[i].level == 0 && !menus[i].caption.empty() && menus[i].caption != "-") {
            const float tw = approx_px(clean_caption(menus[i].caption));
            tops.push_back(TopSlot{i, cur_x - 3.0f, cur_x + tw + 11.0f});
            cur_x += tw + 14.0f;
        }
    }
    if (tops.empty()) return false;
    if (open_editor_direct) {
        open_menu_editor_dialog(app, true);
        return true;
    }

    size_t picked_top = tops.size();
    for (size_t k = 0; k < tops.size(); ++k) {
        if (click_x >= tops[k].x0 && click_x <= tops[k].x1) {
            picked_top = k;
            break;
        }
    }
    if (picked_top >= tops.size()) {
        // 点击菜单栏右侧空白区域：直接打开菜单编辑器
        open_menu_editor_dialog(app, true);
        return true;
    }

    alg_widget m = prepare_context_menu(app);
    if (!m) return true;
    const size_t start_idx = tops[picked_top].idx;
    const auto& root_m = menus[start_idx];
    const std::string root_cap = clean_caption(root_m.caption);
    const bool root_hidden = (root_m.flags & 0x01u) != 0u;
    const std::string hdr = root_hidden ? (root_cap + "（运行期隐藏弹出菜单）") : root_cap;
    ctx_menu_add(app, -1, hdr.c_str(), "", ALGUI_MENU_ITEM_DISABLED, nullptr);

    size_t end_idx = start_idx + 1;
    while (end_idx < menus.size() && menus[end_idx].level > 0) ++end_idx;

    if (end_idx > start_idx + 1) {
        algui_menu_add_separator(m, -1);
        std::vector<std::pair<int32_t, int32_t>> stack;
        stack.push_back({0, -1});
        for (size_t i = start_idx + 1; i < end_idx; ++i) {
            const auto& cm = menus[i];
            while (stack.size() > 1 && stack.back().first >= cm.level) stack.pop_back();
            const int32_t parent_id = stack.back().second;
            const bool has_children = (i + 1 < end_idx && menus[i + 1].level > cm.level);
            if (cm.caption == "-") {
                algui_menu_add_separator(m, parent_id);
                continue;
            }
            const std::string lbl = clean_caption(cm.caption);
            if (has_children) {
                const int32_t sub_id = algui_menu_add_item(m, parent_id, lbl.c_str(), ALGUI_MENU_ITEM_SUB);
                if (sub_id >= 0) stack.push_back({cm.level, sub_id});
            } else {
                const std::string mname = cm.name;
                ctx_menu_add(app, parent_id, lbl.c_str(), "",
                             mname.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                             [&app, mname]() {
                                 defer_ui_task(app, [&app, mname]() {
                                     (void)open_or_create_menu_click_event(app, mname);
                                 });
                             });
            }
        }
    } else if (!root_m.name.empty()) {
        algui_menu_add_separator(m, -1);
        const std::string mname = root_m.name;
        ctx_menu_add(app, -1, ("转到「" + mname + "」被选择事件").c_str(), "", 0,
                     [&app, mname]() {
                         defer_ui_task(app, [&app, mname]() {
                             (void)open_or_create_menu_click_event(app, mname);
                         });
                     });
    }

    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "M.菜单编辑器...", "Ctrl+E", 0, [&app]() {
        defer_ui_task(app, [&app]() { open_menu_editor_dialog(app, true); });
    });
    algui_menu_popup(m, tops[picked_top].x0 + 2.0f, bar_bottom);
    return true;
}


void show_designer_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return;

    const auto sel = current_designer_child_selection(app);
    const bool has_child_sel = !sel.empty();
    const bool multi_sel = sel.size() >= 2;
    const auto* ds = find_designer_subsystem(app);
    const bool has_clip = using_universal(app) ? !app.universal.clipboard.empty()
                                               : (ds && !ds->designer_clipboard.empty());
    const bool has_any_children = designer_units(app).size() > 1;

    if (has_child_sel) {
        const auto& u = designer_units(app)[sel.front()];
        const std::string hdr = (sel.size() == 1)
            ? ("当前组件: " + u.name)
            : ("已选中 " + std::to_string(sel.size()) + " 个组件（主: " + u.name + "）");
        ctx_menu_add(app, -1, hdr.c_str(), "", ALGUI_MENU_ITEM_DISABLED, nullptr);
        if (sel.size() == 1) {
            std::vector<FnePropertyItem> uprops;
            if (designer_properties(app, sel.front(), uprops)) {
                bool added_custom = false;
                for (const auto& up : uprops) {
                    if (!up.is_customize || up.index < 8) continue;
                    const std::string label = (up.name == "子夹管理")
                        ? "子夹管理..."
                        : ("设置" + up.name + "...");
                    const size_t uidx = sel.front();
                    const int32_t pidx = up.index;
                    const std::string pname = up.name;
                    ctx_menu_add(app, -1, label.c_str(), "", is_debug_readonly(app) ? ALGUI_MENU_ITEM_DISABLED : 0, [&app, uidx, pidx, pname]() {
                        defer_ui_task(app, [&app, uidx, pidx, pname]() {
                            invoke_unit_customize_property(app, uidx, pidx, pname);
                        });
                    });
                    added_custom = true;
                }
                if (added_custom) algui_menu_add_separator(m, -1);
            }
        }
        ctx_menu_add(app, -1, "生成 / 转到默认事件", "双击", 0, [&app, uidx = sel.front()]() {
            (void)open_default_unit_event(app, uidx);
        });
        ctx_menu_add(app, -1, "查看组件属性表", "F4", 0, [&app]() {
            if (app.dock && app.slot_prop) {
                algui::DockPane(app.dock).set_pane_visible(app.slot_prop, true).select(app.slot_prop);
            }
        });
        ctx_menu_add(app, -1, "A.查看数据类型定义", "F1", 0, [&app, dt = u.data_type, tname = u.type_name]() {
            (void)locate_data_type_in_lib_tree(app, dt, tname);
        });
        algui_menu_add_separator(m, -1);
    } else if (!designer_units(app).empty()) {
        const auto& root_u = designer_units(app).front();
        const uint32_t root_dt = root_u.data_type;
        const std::string root_tname = !root_u.type_name.empty()
            ? root_u.type_name
            : (using_universal(app) ? std::string("页面") : std::string("窗口"));
        ctx_menu_add(app, -1, "A.查看数据类型定义", "F1", 0, [&app, root_dt, root_tname]() {
            (void)locate_data_type_in_lib_tree(app, root_dt, root_tname);
        });
        if (!using_universal(app) && app.fne_host.core_loaded()) {
            ctx_menu_add(app, -1, "转到窗口创建完毕事件", "双击", 0, [&app]() {
                (void)open_default_unit_event(app, 0);
            });
        }
        algui_menu_add_separator(m, -1);
    }

    const uint32_t cur_fid = active_designer_form_id(app);
    const auto undo_it = app.designer_undo.find(cur_fid);
    const bool can_undo = !is_debug_readonly(app) && (undo_it != app.designer_undo.end() && undo_it->second.can_undo());
    const bool can_redo = !is_debug_readonly(app) && (undo_it != app.designer_undo.end() && undo_it->second.can_redo());
    ctx_menu_add(app, -1, "撤销", "Ctrl+Z", can_undo ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)designer_undo_cmd(app); });
    ctx_menu_add(app, -1, "重做", "Ctrl+Y", can_redo ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)designer_redo_cmd(app); });
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "复制组件", "Ctrl+C", has_child_sel ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_designer_units(app, false); });
    ctx_menu_add(app, -1, "剪切组件", "Ctrl+X", has_child_sel && !is_debug_readonly(app) ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_designer_units(app, true); });
    ctx_menu_add(app, -1, "粘贴组件", "Ctrl+V", has_clip && !is_debug_readonly(app) ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)paste_designer_units(app); });
    ctx_menu_add(app, -1, "删除组件", "Del", has_child_sel && !is_debug_readonly(app) ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)delete_selected_designer_units(app); });
    ctx_menu_add(app, -1, "全选组件", "Ctrl+A", has_any_children ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { edit_select_all(app); });
    if (using_universal(app)) {
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "收藏为组件模板...", "",
            (sel.size() == 1 && !is_debug_readonly(app)) ? 0 : ALGUI_MENU_ITEM_DISABLED,
            [&app]() { (void)open_save_widget_preset_dialog(app, true); });
        ctx_menu_add(app, -1, "组件模板收藏箱...", "", is_debug_readonly(app) ? ALGUI_MENU_ITEM_DISABLED : 0,
            [&app]() { (void)open_widget_preset_box_dialog(app, true); });
    }

    algui_menu_add_separator(m, -1);

    const int32_t align_sub = algui_menu_add_item(m, -1, "对齐与布局",
        has_child_sel && !is_debug_readonly(app) ? ALGUI_MENU_ITEM_SUB : (ALGUI_MENU_ITEM_SUB | ALGUI_MENU_ITEM_DISABLED));
    if (align_sub >= 0) {
        using Op = core::DesignerAlignOp;
        const int32_t f2 = multi_sel ? 0 : ALGUI_MENU_ITEM_DISABLED;
        const int32_t f3 = (sel.size() >= 3) ? 0 : ALGUI_MENU_ITEM_DISABLED;
        ctx_menu_add(app, align_sub, "左对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignLeft); });
        ctx_menu_add(app, align_sub, "右对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignRight); });
        ctx_menu_add(app, align_sub, "顶对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignTop); });
        ctx_menu_add(app, align_sub, "底对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignBottom); });
        algui_menu_add_separator(m, align_sub);
        ctx_menu_add(app, align_sub, "在窗口内水平居中", "", 0, [&app]() { (void)apply_designer_alignment(app, Op::CenterInFormH); });
        ctx_menu_add(app, align_sub, "在窗口内垂直居中", "", 0, [&app]() { (void)apply_designer_alignment(app, Op::CenterInFormV); });
        ctx_menu_add(app, align_sub, "水平中心对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::CenterAlignH); });
        ctx_menu_add(app, align_sub, "垂直中心对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::CenterAlignV); });
        ctx_menu_add(app, align_sub, "水平等距", "", f3, [&app]() { (void)apply_designer_alignment(app, Op::DistributeH); });
        ctx_menu_add(app, align_sub, "垂直等距", "", f3, [&app]() { (void)apply_designer_alignment(app, Op::DistributeV); });
        algui_menu_add_separator(m, align_sub);
        ctx_menu_add(app, align_sub, "等宽", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::SameWidth); });
        ctx_menu_add(app, align_sub, "等高", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::SameHeight); });
        ctx_menu_add(app, align_sub, "等宽高", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::SameSize); });
        algui_menu_add_separator(m, align_sub);
        ctx_menu_add(app, align_sub, "对齐到点阵网格 (8×8)", "", 0, [&app]() { (void)apply_designer_alignment(app, Op::SnapToGrid); });
    }

    ctx_menu_add(app, -1, "T.到最顶层", "Ctrl+T",
        has_child_sel && !is_debug_readonly(app) ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)reorder_selected_designer_units_zorder(app, true); });
    ctx_menu_add(app, -1, "B.到最底层", "",
        has_child_sel && !is_debug_readonly(app) ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)reorder_selected_designer_units_zorder(app, false); });

    bool any_unlocked = false, any_locked = false;
    for (size_t idx : sel) {
        if (is_designer_unit_locked(app, idx)) any_locked = true;
        else any_unlocked = true;
    }
    ctx_menu_add(app, -1, "锁定组件", "", any_unlocked ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { set_selected_units_locked(app, true); });
    ctx_menu_add(app, -1, "解除锁定", "", any_locked && !is_debug_readonly(app) ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { set_selected_units_locked(app, false); });
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "M.菜单编辑器...", "Ctrl+E", is_debug_readonly(app) ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { open_menu_editor_dialog(app, true); });

    const int32_t grid_id = ctx_menu_add(app, -1, "显示对齐点阵", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        toggle_design_grid_cmd(app);
    });
    if (grid_id >= 0) algui_menu_set_item_check(m, grid_id, app.show_grid ? 1 : 0);

    if (!using_universal(app)) {
        const int32_t tray_id = ctx_menu_add(app, -1, "不可视组件独立托盘", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
            toggle_nonvisual_tray_cmd(app);
        });
        if (tray_id >= 0) {
            algui_menu_set_item_check(m, tray_id, app.general_settings.nonvisual_component_tray ? 1 : 0);
        }
    }

    const int32_t ins_sub = algui_menu_add_item(m, -1, "插入常用组件", ALGUI_MENU_ITEM_SUB);
    if (ins_sub >= 0) {
        static constexpr const char* kQuickUnits[] = {
            "按钮", "编辑框", "标签", "选择框", "单选框",
            "组合框", "列表框", "选择夹", "分组框", "图片框", "进度条"
        };
        for (const char* nm : kQuickUnits) {
            ctx_menu_add(app, ins_sub, nm, "", 0, [&app, nm]() {
                place_component_from_toolbox(app, nm);
            });
        }
    }

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "L.支持库配置...", "", 0,
        [&app]() { open_lib_config_dialog(app, true); });
    ctx_menu_add(app, -1, "J.到对应窗口程序集", "Ctrl+U", 0,
        [&app]() { switch_form_and_code_cmd(app); });

    algui_menu_popup(m, wx, wy);
}

namespace {

std::string read_window_clipboard_utf8(alg_window win) {
    if (!win) return {};
    const int32_t need = alg_clipboard_get_text(win, nullptr, 0);
    if (need <= 0) return {};
    std::string out(static_cast<size_t>(need), '\0');
    const int32_t got = alg_clipboard_get_text(win, out.data(), need + 1);
    if (got <= 0) return {};
    out.resize(static_cast<size_t>(got));
    return out;
}

std::string read_prop_grid_row_display(alg_widget grid, int32_t row) {
    if (!grid || row < 0) return {};
    const int32_t need = algui_prop_grid_get_value(grid, row, nullptr, 0);
    if (need <= 0) return {};
    std::string out(static_cast<size_t>(need), '\0');
    const int32_t got = algui_prop_grid_get_value(grid, row, out.data(), need + 1);
    if (got <= 0) return {};
    out.resize(static_cast<size_t>(got));
    return out;
}

alg_widget prepare_window_context_menu(
    IdeApp& app, alg_window win,
    std::unordered_map<int32_t, std::function<void()>>*& out_actions) {
    out_actions = nullptr;
    if (!win) return 0;
    if (win == app.window) {
        alg_widget m = prepare_context_menu(app);
        if (m) out_actions = &app.ctx_actions;
        return m;
    }

    // 清理已关闭对话框留下的旧句柄（AlGUI 句柄带世代号，失效后 alg_widget_window 返回 0）
    for (auto it = app.win_ctx_menus.begin(); it != app.win_ctx_menus.end();) {
        if (!it->second.menu || alg_widget_window(it->second.menu) != it->first) {
            it = app.win_ctx_menus.erase(it);
        } else {
            ++it;
        }
    }

    auto& slot = app.win_ctx_menus[win];
    if (!slot.menu || alg_widget_window(slot.menu) != win) {
        alg_widget root = alg_window_root(win);
        if (!root) return 0;
        slot.menu = alg_widget_create_ex(root, ALGUI_CLASS_MENU, &kZeroRect);
        if (!slot.menu) return 0;
        alg_widget_set_font_size(slot.menu, 13.0f);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_ITEM_H, 22.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_SEP_H, 7.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_LEFT_W, 24.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_PAD, 4.0f, ALG_STYLE_ANY_STATE);
        algui_menu_on_pick(slot.menu, [](alg_widget m, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            alg_window mw = alg_widget_window(m);
            auto wit = a.win_ctx_menus.find(mw);
            if (wit == a.win_ctx_menus.end()) return;
            auto ait = wit->second.actions.find(id);
            if (ait != wit->second.actions.end() && ait->second) {
                auto fn = std::move(ait->second);
                wit->second.actions.clear();
                fn();
            }
        }, &app);
    }

    algui_menu_close(slot.menu);
    algui_menu_clear(slot.menu);
    slot.actions.clear();
    style_ide_popup_menu(slot.menu, app.light_theme);
    out_actions = &slot.actions;
    return slot.menu;
}

int32_t add_window_menu_item(
    alg_widget menu, std::unordered_map<int32_t, std::function<void()>>& actions,
    const char* label, const char* shortcut, int32_t flags, std::function<void()> fn) {
    if (!menu) return -1;
    const int32_t id = algui_menu_add_item(menu, -1, label, flags);
    if (id >= 0) {
        if (shortcut && shortcut[0]) algui_menu_set_item_shortcut(menu, id, shortcut);
        if ((flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
            actions[id] = std::move(fn);
        }
    }
    return id;
}

void add_edit_box_standard_menu_items(
    alg_widget menu, std::unordered_map<int32_t, std::function<void()>>& actions,
    alg_widget ed, bool include_copy_all) {
    alg_window win = alg_widget_window(ed);
    const bool readonly =
        alg_widget_style_number(ed, ALGUI_STYLE_READONLY, 0.0f, ALG_STYLE_ANY_STATE) != 0.0f;
    const bool password =
        alg_widget_style_number(ed, ALGUI_STYLE_PASSWORD, 0.0f, ALG_STYLE_ANY_STATE) != 0.0f;
    int32_t sel_a = 0;
    int32_t sel_b = 0;
    algui_edit_box_selection(ed, &sel_a, &sel_b);
    const bool has_sel = (sel_a != sel_b);
    const char* raw_txt = alg_widget_get_text(ed);
    const bool has_text = (raw_txt != nullptr && raw_txt[0] != '\0');
    const bool can_undo = !readonly && (algui_edit_box_can_undo(ed) != 0);
    const bool can_redo = !readonly && (algui_edit_box_can_redo(ed) != 0);
    const bool has_clip = (win != 0) && (alg_clipboard_get_text(win, nullptr, 0) > 0);

    add_window_menu_item(menu, actions, "撤销", "Ctrl+Z",
                         can_undo ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_undo(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "重做", "Ctrl+Y",
                         can_redo ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_redo(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    algui_menu_add_separator(menu, -1);

    add_window_menu_item(menu, actions, "剪切", "Ctrl+X",
                         (!readonly && !password && has_sel) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_cut(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "复制", "Ctrl+C",
                         (!password && has_sel) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_copy(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "粘贴", "Ctrl+V",
                         (!readonly && has_clip) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_paste(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "删除", "Del",
                         (!readonly && has_sel) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_delete(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    algui_menu_add_separator(menu, -1);

    add_window_menu_item(menu, actions, "全选", "Ctrl+A",
                         has_text ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_select_all(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    if (include_copy_all) {
        add_window_menu_item(menu, actions, "复制全部", "",
                             (!password && has_text) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                             [ed]() {
                                 if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                     if (alg_window w = alg_widget_window(ed)) {
                                         const char* t = alg_widget_get_text(ed);
                                         (void)alg_clipboard_set_text(w, t ? t : "");
                                     }
                                     algui_edit_box_focus(ed);
                                 }
                             });
    }
}

struct PropRowCtxInfo {
    std::string name;
    std::string value;
    bool read_only = false;
    bool multiline_ellipsis = false;
    bool has_action = false;
    bool inline_editable = false;
    bool can_paste_value = false;
};

bool resolve_prop_grid_row_info(const IdeApp& app, int32_t row, PropRowCtxInfo& out) {
    if (!app.prop_grid || row < 0 || row >= algui_prop_grid_row_count(app.prop_grid)) return false;
    const uint32_t flags = algui_prop_grid_get_flags(app.prop_grid, row);
    out.read_only = (flags & ALGUI_PROP_FLAG_READ_ONLY) != 0u || is_debug_readonly(app) || app.safe_view_only;

    if (static_cast<size_t>(row) < app.live_props.size()) {
        const auto& p = app.live_props[static_cast<size_t>(row)];
        const auto* ds = find_designer_subsystem(app);
        const bool has_bind = ds && static_cast<size_t>(row) < ds->live_prop_bindings.size();
        const bool mixed = has_bind && ds->live_prop_bindings[static_cast<size_t>(row)].mixed;
        out.name = p.name;
        out.value = (!mixed && !p.value_utf8.empty())
            ? p.value_utf8
            : read_prop_grid_row_display(app.prop_grid, row);
        out.multiline_ellipsis = is_prop_multiline_text_ellipsis(p);
        namespace abi = edk::abi;
        out.has_action = out.multiline_ellipsis || p.is_customize ||
                         p.kind == abi::PropertyKind::Font ||
                         p.kind == abi::PropertyKind::FileName ||
                         EdkFneHost::is_property_kind_blob_editable(p.kind) ||
                         p.kind == abi::PropertyKind::Color ||
                         p.kind == abi::PropertyKind::ColorBack ||
                         p.kind == abi::PropertyKind::ColorTrans;
        const bool text_or_num =
            p.index < 0 || out.multiline_ellipsis ||
            p.kind == abi::PropertyKind::Text ||
            p.kind == abi::PropertyKind::Int ||
            p.kind == abi::PropertyKind::Double ||
            p.kind == abi::PropertyKind::DateTime ||
            p.kind == abi::PropertyKind::FileName ||
            (p.kind == abi::PropertyKind::EditPickText && p.choices.empty());
        out.inline_editable = !out.read_only && text_or_num;
        out.can_paste_value = out.inline_editable;
        return true;
    }

    const char* nm = algui_prop_grid_row_name(app.prop_grid, row);
    out.name = nm ? nm : "";
    out.value = read_prop_grid_row_display(app.prop_grid, row);
    out.inline_editable = !out.read_only;
    out.can_paste_value = false;
    return true;
}

} // namespace


int32_t show_edit_box_context_menu(IdeApp& app, alg_widget edit_box, float wx, float wy) {
    if (!edit_box || alg_widget_kind_of(edit_box) != ALG_WIDGET_EDIT_BOX) return 0;
    alg_window win = alg_widget_window(edit_box);
    if (!win) return 0;
    std::unordered_map<int32_t, std::function<void()>>* actions = nullptr;
    alg_widget m = prepare_window_context_menu(app, win, actions);
    if (!m || !actions) return 0;

    if (wx < 0.0f || wy < 0.0f) {
        const alg_rect body = alg_widget_get_bounds(edit_box);
        alg_rect cr{};
        if (algui_edit_box_caret_rect(edit_box, &cr) != 0) {
            wx = body.x + cr.x;
            wy = body.y + cr.y + cr.h;
        } else {
            wx = body.x + 8.0f;
            wy = body.y + 20.0f;
        }
    }

    // 文本框右键菜单：更宽、条目更高、去掉空图标槽，快捷键统一右对齐
    alg_widget_set_font_size(m, 13.0f);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_WIDTH, 176.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_ITEM_H, 27.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_SEP_H, 9.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_LEFT_W, 10.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_PAD, 6.0f, ALG_STYLE_ANY_STATE);
    add_edit_box_standard_menu_items(m, *actions, edit_box, /*include_copy_all=*/true);
    return algui_menu_popup(m, wx, wy);
}


void attach_edit_box_context_menu(IdeApp& app, alg_widget edit_box) {
    if (!edit_box || alg_widget_kind_of(edit_box) != ALG_WIDGET_EDIT_BOX) return;
    alg_widget_set_style_number(edit_box, ALGUI_STYLE_SELECTION_KEEP_ON_BLUR, 1.0f, ALG_STYLE_ANY_STATE);
    algui_edit_box_on_context_menu(
        edit_box,
        [](alg_widget w, float wx, float wy, void* u) -> int32_t {
            return show_edit_box_context_menu(*static_cast<IdeApp*>(u), w, wx, wy);
        },
        &app);
}


void attach_edit_box_context_menus_recursive(IdeApp& app, alg_widget root) {
    if (!root) return;
    if (alg_widget_kind_of(root) == ALG_WIDGET_EDIT_BOX) {
        attach_edit_box_context_menu(app, root);
    }
    const int32_t n = alg_widget_child_count(root);
    for (int32_t i = 0; i < n; ++i) {
        attach_edit_box_context_menus_recursive(app, alg_widget_child_at(root, i));
    }
}


bool copy_prop_grid_row_value(IdeApp& app, int32_t row) {
    if (!app.window || !app.prop_grid) return false;
    PropRowCtxInfo info{};
    if (!resolve_prop_grid_row_info(app, row, info)) return false;
    if (alg_clipboard_set_text(app.window, info.value.c_str()) == 0) return false;
    sync_status_and_title(app, ("已复制属性「" + info.name + "」的值").c_str());
    return true;
}


int32_t show_prop_grid_context_menu(IdeApp& app, int32_t row, float wx, float wy) {
    if (!app.prop_grid || !app.window) return 0;
    PropRowCtxInfo info{};
    if (!resolve_prop_grid_row_info(app, row, info)) return 0;

    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    const int32_t editing_row = algui_prop_grid_editing_row(app.prop_grid);
    alg_widget ed = (editing_row >= 0 && editing_row == row)
        ? algui_prop_grid_edit_box(app.prop_grid)
        : 0;

    if (wx < 0.0f || wy < 0.0f) {
        alg_rect rr{};
        if (ed != 0) {
            const alg_rect eb = alg_widget_get_bounds(ed);
            alg_rect cr{};
            if (algui_edit_box_caret_rect(ed, &cr) != 0) {
                wx = eb.x + cr.x;
                wy = eb.y + cr.y + cr.h;
            } else {
                wx = eb.x + 8.0f;
                wy = eb.y + eb.h;
            }
        } else if (algui_prop_grid_row_rect(app.prop_grid, row, &rr) != 0) {
            wx = rr.x + algui_prop_grid_name_column_width(app.prop_grid) + 12.0f;
            wy = rr.y + rr.h;
        } else {
            const alg_rect gb = alg_widget_get_bounds(app.prop_grid);
            wx = gb.x + 48.0f;
            wy = gb.y + 24.0f;
        }
    }

    if (ed != 0) {
        // 正在行内编辑属性值：提供完整编辑框右键操作 + 整行属性快捷项
        add_edit_box_standard_menu_items(m, app.ctx_actions, ed, /*include_copy_all=*/false);
        algui_menu_add_separator(m, -1);

        const std::string copy_name = info.name;
        const std::string fallback_full = info.value;
        const bool is_long_prop = info.multiline_ellipsis;
        ctx_menu_add(app, -1, "复制属性值", "", 0, [&app, ed, copy_name, fallback_full, is_long_prop]() {
            std::string val;
            if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                const char* cur = alg_widget_get_text(ed);
                val = cur ? cur : "";
                // 若未修改且属于长文本属性，优先复制完整未截断值
                if (is_long_prop && !fallback_full.empty() &&
                    val == format_prop_single_line_preview(fallback_full)) {
                    val = fallback_full;
                }
            } else {
                val = fallback_full;
            }
            if (app.window) {
                (void)alg_clipboard_set_text(app.window, val.c_str());
                sync_status_and_title(app, ("已复制属性「" + copy_name + "」的值").c_str());
            }
            if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) algui_edit_box_focus(ed);
        });
        ctx_menu_add(app, -1, "复制属性名", "",
                     copy_name.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                     [&app, ed, copy_name]() {
                         if (app.window && !copy_name.empty()) {
                             (void)alg_clipboard_set_text(app.window, copy_name.c_str());
                             sync_status_and_title(app, ("已复制属性名「" + copy_name + "」").c_str());
                         }
                         if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) algui_edit_box_focus(ed);
                     });
        if (info.multiline_ellipsis && !info.read_only) {
            algui_menu_add_separator(m, -1);
            ctx_menu_add(app, -1, "编辑长文本 / 导入文本...", "", 0, [&app, row]() {
                if (app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
                handle_prop_grid_action(app, row);
            });
        }
        return algui_menu_popup(m, wx, wy);
    }

    // 非行内编辑态：提供属性值/属性名复制、粘贴属性值与打开编辑器
    const std::string copy_name = info.name;
    const std::string copy_val = info.value;
    const bool has_clip = alg_clipboard_get_text(app.window, nullptr, 0) > 0;

    ctx_menu_add(app, -1, "复制属性值", "Ctrl+C",
                 copy_val.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                 [&app, copy_name, copy_val]() {
                     if (app.window) {
                         (void)alg_clipboard_set_text(app.window, copy_val.c_str());
                         sync_status_and_title(app, ("已复制属性「" + copy_name + "」的值").c_str());
                     }
                 });
    ctx_menu_add(app, -1, "复制属性名", "",
                 copy_name.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                 [&app, copy_name]() {
                     if (app.window && !copy_name.empty()) {
                         (void)alg_clipboard_set_text(app.window, copy_name.c_str());
                         sync_status_and_title(app, ("已复制属性名「" + copy_name + "」").c_str());
                     }
                 });
    ctx_menu_add(app, -1, "粘贴属性值", "",
                 (info.can_paste_value && has_clip) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                 [&app, row, copy_name, is_multi = info.multiline_ellipsis]() {
                     std::string clip = read_window_clipboard_utf8(app.window);
                     if (clip.empty()) return;
                     if (is_multi) {
                         const bool win32_crlf = (active_designer(app).kind() == DesignerKind::Win32);
                         clip = normalize_prop_text_newlines(clip, win32_crlf);
                     } else {
                         const size_t nl = clip.find_first_of("\r\n");
                         if (nl != std::string::npos) clip.resize(nl);
                     }
                     if (apply_prop_grid_value_change(app, row, clip, ALGUI_PROP_COLOR_UNSET)) {
                         sync_status_and_title(app, ("已粘贴到属性「" + copy_name + "」").c_str());
                     }
                 });

    if (info.inline_editable || (info.has_action && !info.read_only)) {
        algui_menu_add_separator(m, -1);
    }
    if (info.inline_editable) {
        ctx_menu_add(app, -1, "编辑属性值", "F2", 0, [&app, row]() {
            if (app.prop_grid) (void)algui_prop_grid_begin_edit(app.prop_grid, row);
        });
    }
    if (info.has_action && !info.read_only) {
        const char* act_label = info.multiline_ellipsis ? "编辑长文本 / 导入文本..." : "打开属性设置...";
        ctx_menu_add(app, -1, act_label, "", 0, [&app, row]() {
            handle_prop_grid_action(app, row);
        });
    }

    return algui_menu_popup(m, wx, wy);
}

} // namespace easycore_ide
