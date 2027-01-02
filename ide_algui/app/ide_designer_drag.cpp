#include "ide_designer_provider.hpp"
#include "ide_designer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

size_t designer_hit_tray_chip(const DesignerCanvasCtx& ctx, float wx, float wy) {
    if (!ctx.tray.visible || !designer_pt_in_rect(wx, wy, ctx.tray.band)) return 0;
    for (const auto& chip : ctx.tray.chips) {
        if (designer_pt_in_rect(wx, wy, chip.rect)) return chip.unit_idx;
    }
    return 0;
}

bool designer_is_hosted_in_tray(const DesignerCanvasCtx& ctx, const FneLiveUnit& u) {
    return ctx.tray.visible && is_nonvisual_unit_type(ctx.app, u.data_type);
}

size_t designer_hit_child_unit(const DesignerCanvasCtx& ctx, float wx, float wy) {
    const auto& units = ctx.designer.units(ctx.app);
    const alg_rect& form_client = ctx.form_client;
    if (!designer_pt_in_rect(wx, wy, form_client) || units.size() <= 1) return 0;
    if (ctx.portable) {
        size_t best_idx = 0;
        int best_depth = -1;
        for (size_t i = units.size(); i-- > 1;) {
            const alg_rect ur = unit_rect_in_canvas_coord(units, i, form_client);
            const alg_rect clip = unit_parent_clip_in_canvas(units, i, form_client);
            const alg_rect vis = intersect_rects(ur, clip);
            if (vis.w > 0.0f && vis.h > 0.0f && designer_pt_in_rect(wx, wy, vis)) {
                const int d = unit_ancestor_depth(units, i);
                if (d > best_depth) {
                    best_depth = d;
                    best_idx = i;
                }
            }
        }
        return best_idx;
    }
    // Win32 Form Designer: traverse top-down along live Win32 Z-order
    // (smaller z_order = visually topmost sibling; tie-break by smaller index).
    const uint32_t root_id = units.front().id;
    std::unordered_map<uint32_t, size_t> id_to_idx;
    id_to_idx.reserve(units.size());
    for (size_t k = 1; k < units.size(); ++k) {
        if (units[k].id != 0u) id_to_idx.try_emplace(units[k].id, k);
    }
    auto effective_parent = [&](size_t idx) -> uint32_t {
        const uint32_t pid = units[idx].parent_id;
        if (pid == 0u || pid == root_id) return root_id;
        auto it = id_to_idx.find(pid);
        if (it != id_to_idx.end() && it->second != idx) return pid;
        return root_id;
    };
    auto fast_unit_rect = [&](size_t idx) -> alg_rect {
        float ox = 0.0f, oy = 0.0f;
        uint32_t pid = units[idx].parent_id;
        for (int hop = 0; hop < 16 && pid != 0u && pid != root_id; ++hop) {
            auto it = id_to_idx.find(pid);
            if (it == id_to_idx.end() || it->second == idx) break;
            const auto& pu = units[it->second];
            ox += static_cast<float>(pu.left);
            oy += static_cast<float>(pu.top);
            pid = pu.parent_id;
        }
        const auto& u = units[idx];
        return {form_client.x + ox + static_cast<float>(u.left),
                form_client.y + oy + static_cast<float>(u.top),
                static_cast<float>(u.width),
                static_cast<float>(u.height)};
    };
    auto fast_parent_clip = [&](size_t idx) -> alg_rect {
        const uint32_t pid = units[idx].parent_id;
        if (pid == 0u || pid == root_id) return form_client;
        auto it = id_to_idx.find(pid);
        if (it != id_to_idx.end() && it->second != idx) {
            return intersect_rects(form_client, fast_unit_rect(it->second));
        }
        return form_client;
    };
    uint32_t cur_parent = root_id;
    size_t hit_idx = 0;
    for (int depth = 0; depth < 16; ++depth) {
        size_t best_child = 0;
        uint32_t best_z = UINT32_MAX;
        for (size_t i = 1; i < units.size(); ++i) {
            if (designer_is_hosted_in_tray(ctx, units[i]) || !units[i].design_visible) continue;
            if (effective_parent(i) != cur_parent) continue;
            const alg_rect ur = fast_unit_rect(i);
            const alg_rect clip = fast_parent_clip(i);
            const alg_rect vis = intersect_rects(ur, clip);
            if (vis.w > 0.0f && vis.h > 0.0f && designer_pt_in_rect(wx, wy, vis)) {
                if (best_child == 0 || units[i].z_order < best_z) {
                    best_z = units[i].z_order;
                    best_child = i;
                }
            }
        }
        if (best_child == 0) break;
        hit_idx = best_child;
        cur_parent = units[best_child].id;
        if (cur_parent == 0u) break;
    }
    return hit_idx;
}

std::vector<size_t> designer_active_sel_list(const DesignerCanvasCtx& ctx) {
    const auto& units = ctx.designer.units(ctx.app);
    std::vector<size_t> res;
    for (size_t idx : ctx.app.selected_live_units) {
        if (idx > 0 && idx < units.size() &&
            std::find(res.begin(), res.end(), idx) == res.end()) {
            res.push_back(idx);
        }
    }
    if (res.empty() && ctx.app.selected_live_unit > 0 && ctx.app.selected_live_unit < units.size()) {
        res.push_back(ctx.app.selected_live_unit);
    }
    return res;
}

// 原版 0x51AEC0 HitTestSelection：倒序扫描选中组件手柄
int designer_hit_selected_unit_handle(const DesignerCanvasCtx& ctx,
                                      const std::vector<size_t>& sel_list,
                                      float wx, float wy, size_t& out_unit) {
    const auto& units = ctx.designer.units(ctx.app);
    for (size_t k = sel_list.size(); k-- > 0;) {
        const size_t uidx = sel_list[k];
        if (uidx == 0 || uidx >= units.size()) continue;
        if (designer_is_hosted_in_tray(ctx, units[uidx]) || !units[uidx].design_visible) continue;
        const alg_rect clip = unit_parent_clip_in_canvas(units, uidx, ctx.form_client);
        if (!designer_pt_in_rect(wx, wy, clip)) continue;
        const alg_rect ur = unit_rect_in_canvas_coord(units, uidx, ctx.form_client);
        alg_rect uh[8];
        unit_handle_rects(ur, uh);
        for (int i = 0; i < 8; ++i) {
            if (wx >= uh[i].x - 1.0f && wx <= uh[i].x + uh[i].w + 1.0f &&
                wy >= uh[i].y - 1.0f && wy <= uh[i].y + uh[i].h + 1.0f) {
                out_unit = uidx;
                return i;
            }
        }
    }
    return -1;
}

void designer_cancel_active_drag(const DesignerCanvasCtx& ctx) {
    DesignerCanvasState* st = ctx.st;
    st->drag_handle = -1;
    st->drag_active = false;
    st->drag_additive = false;
    st->drag_marquee_in_form = false;
    st->drag_unit_idx = 0;
    st->clicked_unit_idx = 0;
    st->clicked_in_multi = false;
    st->drag_group_start.clear();
    st->drag_preview_rects.clear();
    sync_status_and_title(ctx.app);
    alg_widget_invalidate(ctx.self);
}

int32_t designer_canvas_handle_cursor_query(const DesignerCanvasCtx& ctx,
                                            const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    if (is_debug_readonly(app) || is_project_windowless(app)) return ALG_CURSOR_ARROW;
    const float wx = ctx.b.x + info->x, wy = ctx.b.y + info->y;
    if (ctx.tray.visible && designer_pt_in_rect(wx, wy, ctx.tray.band)) {
        if (designer_pt_in_rect(wx, wy, ctx.tray.toggle_btn) || designer_hit_tray_chip(ctx, wx, wy) > 0) {
            return ALG_CURSOR_HAND;
        }
        if (ctx.tray.armed_nonvisual) return designer_cross_cursor();
        return ALG_CURSOR_ARROW;
    }
    // 0) 组件箱已选定待放置工具：原版 0x51D940 返回十字准星 IDC_CROSS
    if (!app.armed_tool_name.empty() && designer_pt_in_rect(wx, wy, ctx.form_client)) {
        return designer_cross_cursor();
    }
    const auto sel_list = designer_active_sel_list(ctx);
    // 1) 选中子组件时查全部选中组件的 8 个外贴边手柄（已锁定组件保持箭头光标）
    if (ctx.canvas_editable && !sel_list.empty()) {
        size_t h_unit = 0;
        const int h = designer_hit_selected_unit_handle(ctx, sel_list, wx, wy, h_unit);
        if (h >= 0 && !is_designer_unit_locked(app, h_unit)) {
            return designer_handle_cursor(h);
        }
    }
    // 2) 仅在选中基底窗体时查 E/SE/S 3 个有效手柄
    if (sel_list.empty()) {
        alg_rect handles[8];
        designer_handle_rects(ctx.b, app, handles, ctx.sx, ctx.sy);
        for (int i = 0; i < 8; ++i) {
            if ((kDesignerFormHandleMask & (1u << i)) == 0u) continue;
            if (wx >= handles[i].x - 2.0f && wx <= handles[i].x + handles[i].w + 2.0f &&
                wy >= handles[i].y - 2.0f && wy <= handles[i].y + handles[i].h + 2.0f) {
                return designer_handle_cursor(i);
            }
        }
    }
    return ALG_CURSOR_ARROW;
}

int32_t designer_canvas_handle_pointer_down(const DesignerCanvasCtx& ctx,
                                            const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    DesignerCanvasState* st = ctx.st;
    if (is_project_windowless(app)) return 0;
    alg_widget_set_focus(ctx.self);
    const float wx = ctx.b.x + info->x, wy = ctx.b.y + info->y;
    const auto& units = ctx.designer.units(app);
    const auto sel_list = designer_active_sel_list(ctx);

    if (ctx.tray.visible && designer_pt_in_rect(wx, wy, ctx.tray.band)) {
        if (designer_pt_in_rect(wx, wy, ctx.tray.toggle_btn)) {
            toggle_nonvisual_tray_cmd(app);
            return 1;
        }
        if (ctx.tray.armed_nonvisual && ctx.canvas_editable && app.fne_host.core_loaded() && !units.empty()) {
            const int32_t idx_n = static_cast<int32_t>(ctx.tray.total_count);
            const int32_t px = 16 + (idx_n % 8) * 36;
            const int32_t py = 16 + (idx_n / 8) * 36;
            const std::string tname = app.armed_tool_name;
            const uint32_t ttype = app.armed_tool_data_type;
            place_component_at_rect(app, tname.c_str(), ttype, px, py, 32, 32, true);
            if (info->shift == 0) disarm_toolbox_tool(app, /*quiet=*/true);
            sync_designer_scrollbars(ctx.self);
            alg_widget_invalidate(ctx.self);
            return 1;
        }
        const size_t hit_chip = designer_hit_tray_chip(ctx, wx, wy);
        if (hit_chip > 0) {
            if (info->ctrl != 0 || info->shift != 0) {
                std::vector<size_t> sel = sel_list;
                auto it = std::find(sel.begin(), sel.end(), hit_chip);
                if (it != sel.end()) sel.erase(it);
                else sel.push_back(hit_chip);
                select_designer_units(app, std::move(sel), 0);
            } else {
                select_designer_units(app, {hit_chip}, hit_chip);
            }
        } else {
            select_designer_units(app, {}, 0);
        }
        alg_widget_invalidate(ctx.self);
        return 1;
    }

    // 0) 组件箱放置模式（原版 ⑨ m_placing）：窗体客户区内按下起虚线放置框
    if (!is_debug_readonly(app) && !app.armed_tool_name.empty() && ctx.canvas_editable &&
        app.fne_host.core_loaded() && !units.empty() && designer_pt_in_rect(wx, wy, ctx.form_client)) {
        st->drag_handle = 300;
        st->drag_active = false;
        st->drag_x0 = info->x; st->drag_y0 = info->y;
        st->cur_x = info->x;   st->cur_y = info->y;
        alg_widget_invalidate(ctx.self);
        return 1;
    }

    // 1) 命中选中集中任意子组件的 8 个缩放手柄（倒序优先，原版 0x51AEC0）
    if (ctx.canvas_editable && !sel_list.empty()) {
        size_t h_unit = 0;
        const int h = designer_hit_selected_unit_handle(ctx, sel_list, wx, wy, h_unit);
        if (h >= 0 && h_unit > 0 && h_unit < units.size()) {
            if (is_designer_unit_locked(app, h_unit)) {
                select_designer_units(app, {h_unit}, h_unit);
                sync_status_and_title(app, "组件已锁定，请先右键解除锁定后再调整大小");
                alg_widget_invalidate(ctx.self);
                return 1;
            }
            const auto& u = units[h_unit];
            app.selected_live_unit = h_unit;
            st->drag_handle = 110 + h;
            st->drag_unit_idx = h_unit;
            st->drag_active = false;
            st->drag_x0 = info->x; st->drag_y0 = info->y;
            st->cur_x = info->x;   st->cur_y = info->y;
            st->start_x = u.left; st->start_y = u.top;
            st->start_w = u.width; st->start_h = u.height;
            st->drag_preview_rects.clear();
            return 1;
        }
    }

    // 2) 选中基底窗体时，命中右/下/右下 3 个有效手柄（启动窗体虚线缩放预览）
    if (!is_debug_readonly(app) && sel_list.empty()) {
        alg_rect handles[8];
        designer_handle_rects(ctx.b, app, handles, ctx.sx, ctx.sy);
        for (int i = 0; i < 8; ++i) {
            if ((kDesignerFormHandleMask & (1u << i)) == 0u) continue;
            if (wx >= handles[i].x - 2.0f && wx <= handles[i].x + handles[i].w + 2.0f &&
                wy >= handles[i].y - 2.0f && wy <= handles[i].y + handles[i].h + 2.0f) {
                st->drag_handle = i;
                st->drag_active = false;
                st->drag_x0 = info->x; st->drag_y0 = info->y;
                st->cur_x = info->x;   st->cur_y = info->y;
                st->start_x = app.form_x; st->start_y = app.form_y;
                st->start_w = app.form_w; st->start_h = app.form_h;
                st->preview_form_w = app.form_w;
                st->preview_form_h = app.form_h;
                return 1;
            }
        }
    }

    // 2b) 若点击落在设计窗体非客户区菜单栏带内（标题栏下 20px），弹出对应顶层菜单预览并支持跳事件/打开菜单编辑器
    if (ctx.canvas_editable && app.fne_host.core_loaded() && !units.empty() &&
        app.armed_tool_name.empty() && ctx.cli_off_y >= 24.0f) {
        const alg_rect menu_bar_rc{ctx.form_client.x, ctx.form_client.y - 20.0f, ctx.form_client.w, 20.0f};
        if (designer_pt_in_rect(wx, wy, menu_bar_rc) &&
            handle_design_form_menubar_click(app, wx, ctx.form_client.x, ctx.form_client.y, false)) {
            return 1;
        }
    }

    // 3) 桥接模式下点选 / 选择夹表头切页 / Ctrl+Shift 切换多选 / 虚线组拖动 / 虚线框选
    if (ctx.canvas_editable && app.fne_host.core_loaded() && !units.empty()) {
        const size_t hit_idx = designer_hit_child_unit(ctx, wx, wy);
        if (hit_idx > 0) {
            if (!ctx.portable && !is_debug_readonly(app) && info->ctrl == 0 && info->shift == 0 &&
                hit_idx < units.size() && app.fne_host.is_unit_type_tab(units[hit_idx].data_type)) {
                const alg_rect ur = unit_rect_in_canvas_coord(units, hit_idx, ctx.form_client);
                const int32_t lx = static_cast<int32_t>(std::lround(wx - ur.x));
                const int32_t ly = static_cast<int32_t>(std::lround(wy - ur.y));
                bool hit_header = false;
                bool switched = false;
                int32_t new_tab = -1;
                if (app.fne_host.click_tab_header(hit_idx, lx, ly, hit_header, switched, &new_tab) &&
                    hit_header && switched) {
                    select_designer_units(app, {hit_idx}, hit_idx);
                    refresh_designer_frame(app);
                    const auto& live_after = ctx.designer.units(app);
                    if (hit_idx < live_after.size()) {
                        const std::string msg = "已切换 [" + live_after[hit_idx].name + "] 到子夹 " +
                                                std::to_string(std::max<int32_t>(0, new_tab));
                        sync_status_and_title(app, msg.c_str());
                    }
                    alg_widget_invalidate(ctx.self);
                    return 1;
                }
            }
            std::vector<size_t> sel = sel_list;
            if (info->ctrl != 0 || info->shift != 0) {
                auto it = std::find(sel.begin(), sel.end(), hit_idx);
                if (it != sel.end()) sel.erase(it);
                else sel.push_back(hit_idx);
                select_designer_units(app, std::move(sel), 0);
                alg_widget_invalidate(ctx.self);
                return 1;
            }
            const bool was_in_sel = (std::find(sel.begin(), sel.end(), hit_idx) != sel.end());
            if (!was_in_sel) {
                sel = {hit_idx};
                select_designer_units(app, sel, hit_idx);
            }
            // 检查选中集是否含已锁定组件（原版 SelectionHasLocked：仅选中，不起拖）
            bool any_locked = false;
            for (size_t uidx : sel) {
                if (is_designer_unit_locked(app, uidx)) { any_locked = true; break; }
            }
            if (any_locked) {
                if (was_in_sel && sel.size() > 1) select_designer_units(app, {hit_idx}, hit_idx);
                sync_status_and_title(app, "所选组件包含已锁定项，仅选中不可拖动");
                alg_widget_invalidate(ctx.self);
                return 1;
            }
            st->drag_handle = 100;
            st->drag_active = false;
            st->clicked_unit_idx = hit_idx;
            st->clicked_in_multi = (was_in_sel && sel.size() > 1);
            st->drag_x0 = info->x; st->drag_y0 = info->y;
            st->cur_x = info->x;   st->cur_y = info->y;
            st->drag_group_start.clear();
            st->drag_preview_rects.clear();
            for (size_t uidx : sel) {
                if (uidx > 0 && uidx < units.size() &&
                    !unit_has_ancestor_in_selection(units, uidx, sel)) {
                    st->drag_group_start.push_back({uidx, {units[uidx].left, units[uidx].top,
                                                           units[uidx].width, units[uidx].height}});
                }
            }
            alg_widget_invalidate(ctx.self);
            return 1;
        }

        // 点在窗体/画布空白区域：启动虚线框选（<8×8 的单击在松开时落回选中主窗体 0）
        st->drag_handle = 200;
        st->drag_active = false;
        st->drag_additive = (info->shift != 0 || info->ctrl != 0);
        st->drag_marquee_in_form = designer_pt_in_rect(wx, wy, ctx.form_client);
        st->drag_x0 = info->x; st->drag_y0 = info->y;
        st->cur_x = info->x;   st->cur_y = info->y;
        if (!st->drag_additive) {
            select_designer_units(app, {}, 0);
        }
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    return 0;
}

int32_t designer_canvas_handle_double_click(const DesignerCanvasCtx& ctx,
                                            const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    if (ctx.st->drag_handle >= 0) designer_cancel_active_drag(ctx);
    if (!app.armed_tool_name.empty()) { disarm_toolbox_tool(app); return 1; }
    if (!ctx.designer.is_ready(app)) return 0;
    const float wx = ctx.b.x + info->x, wy = ctx.b.y + info->y;
    if (ctx.tray.visible && designer_pt_in_rect(wx, wy, ctx.tray.band)) {
        const size_t hit_chip = designer_hit_tray_chip(ctx, wx, wy);
        if (hit_chip > 0) {
            select_designer_units(app, {hit_chip}, hit_chip);
            return open_default_unit_event(app, hit_chip) ? 1 : 0;
        }
        return 1;
    }
    if (ctx.canvas_editable && ctx.cli_off_y >= 24.0f) {
        const alg_rect menu_bar_rc{ctx.form_client.x, ctx.form_client.y - 20.0f, ctx.form_client.w, 20.0f};
        if (designer_pt_in_rect(wx, wy, menu_bar_rc) &&
            handle_design_form_menubar_click(app, wx, ctx.form_client.x, ctx.form_client.y, true)) {
            return 1;
        }
    }
    const size_t hit_idx = designer_hit_child_unit(ctx, wx, wy);
    if (hit_idx > 0) {
        select_designer_units(app, {hit_idx}, hit_idx);
        return open_default_unit_event(app, hit_idx) ? 1 : 0;
    }
    if (designer_pt_in_rect(wx, wy, ctx.form_dst)) {
        select_designer_units(app, {}, 0);
        return open_default_unit_event(app, 0) ? 1 : 0;
    }
    return 0;
}

int32_t designer_canvas_handle_pointer_move(const DesignerCanvasCtx& ctx,
                                            const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    DesignerCanvasState* st = ctx.st;
    if (st->drag_handle < 0) {
        if (ctx.tray.visible) {
            const float wx = ctx.b.x + info->x, wy = ctx.b.y + info->y;
            const bool next_tog = designer_pt_in_rect(wx, wy, ctx.tray.toggle_btn);
            const size_t next_chip = next_tog ? 0u : designer_hit_tray_chip(ctx, wx, wy);
            if (next_tog != st->tray_hover_toggle || next_chip != st->tray_hover_unit) {
                st->tray_hover_toggle = next_tog;
                st->tray_hover_unit = next_chip;
                alg_widget_invalidate(ctx.self);
            }
        } else if (st->tray_hover_toggle || st->tray_hover_unit != 0) {
            st->tray_hover_toggle = false;
            st->tray_hover_unit = 0;
        }
        return 0;
    }
    st->cur_x = info->x;
    st->cur_y = info->y;
    const int32_t dx = static_cast<int32_t>(std::round(info->x - st->drag_x0));
    const int32_t dy = static_cast<int32_t>(std::round(info->y - st->drag_y0));
    const int32_t gx = std::clamp(app.general_settings.grid_width, 2, 64);
    const int32_t gy = std::clamp(app.general_settings.grid_height, 2, 64);
    const bool snap = app.general_settings.snap_to_grid && (info->alt == 0);

    if (st->drag_handle == 300) {
        if (!st->drag_active && std::abs(dx) < 4 && std::abs(dy) < 4) return 1;
        st->drag_active = true;
        const float rx0 = ctx.b.x + std::min(st->drag_x0, st->cur_x) - ctx.form_client.x;
        const float ry0 = ctx.b.y + std::min(st->drag_y0, st->cur_y) - ctx.form_client.y;
        const int32_t px = std::max<int32_t>(0, static_cast<int32_t>(std::round(rx0)));
        const int32_t py = std::max<int32_t>(0, static_cast<int32_t>(std::round(ry0)));
        const int32_t pw = std::max<int32_t>(1, static_cast<int32_t>(std::round(std::fabs(st->cur_x - st->drag_x0))));
        const int32_t ph = std::max<int32_t>(1, static_cast<int32_t>(std::round(std::fabs(st->cur_y - st->drag_y0))));
        std::string sb = "放置 [" + app.armed_tool_name + "]: (" + std::to_string(px) + ", " +
                         std::to_string(py) + ")  " + std::to_string(pw) + "×" + std::to_string(ph) +
                         "  |  松开创建 · Esc 取消";
        sync_statusbar_drag_preview(app, sb.c_str(), nullptr);
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    if (st->drag_handle == 200) {
        if (!st->drag_active && std::abs(dx) < 4 && std::abs(dy) < 4) return 1;
        st->drag_active = true;
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    if (st->drag_handle == 100 && ctx.canvas_editable && !st->drag_group_start.empty()) {
        // 3px 拖拽防抖阈值：避免单击或双击打开事件时误拖歪控件
        if (!st->drag_active && std::abs(dx) < 3 && std::abs(dy) < 3) return 1;
        st->drag_active = true;
        const auto& primary_sr = st->drag_group_start.front().second;
        int32_t target_x0 = std::max<int32_t>(0, primary_sr.left + dx);
        int32_t target_y0 = std::max<int32_t>(0, primary_sr.top + dy);
        if (snap) {
            target_x0 = std::max<int32_t>(0, snap_designer_grid(target_x0, gx));
            target_y0 = std::max<int32_t>(0, snap_designer_grid(target_y0, gy));
        }
        const int32_t eff_dx = target_x0 - primary_sr.left;
        const int32_t eff_dy = target_y0 - primary_sr.top;
        st->drag_preview_rects.clear();
        st->drag_preview_rects.reserve(st->drag_group_start.size());
        for (const auto& [uidx, sr] : st->drag_group_start) {
            core::DesignerRect pr = sr;
            pr.left = std::max<int32_t>(0, sr.left + eff_dx);
            pr.top  = std::max<int32_t>(0, sr.top + eff_dy);
            st->drag_preview_rects.push_back({uidx, pr});
        }
        const auto& p0 = st->drag_preview_rects.front().second;
        const std::string ctx_str = "(" + std::to_string(p0.left) + ", " + std::to_string(p0.top) +
                                    ")  " + std::to_string(p0.width) + "×" + std::to_string(p0.height);
        std::string sb = "移动: (" + std::to_string(p0.left) + ", " + std::to_string(p0.top) +
                         ")  尺寸: " + std::to_string(p0.width) + "×" + std::to_string(p0.height) +
                         (snap ? "  |  按住 Alt 取消网格吸附 · Esc 取消" : "  |  1px 精调中 · Esc 取消");
        sync_statusbar_drag_preview(app, sb.c_str(), ctx_str.c_str());
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    if (st->drag_handle >= 110 && st->drag_handle <= 117 &&
        ctx.canvas_editable && st->drag_unit_idx > 0) {
        if (!st->drag_active && std::abs(dx) < 2 && std::abs(dy) < 2) return 1;
        st->drag_active = true;
        const int h = st->drag_handle - 110;
        int32_t nl = st->start_x, nt = st->start_y, nw = st->start_w, nh = st->start_h;
        const int32_t right0  = st->start_x + st->start_w;
        const int32_t bottom0 = st->start_y + st->start_h;
        if (h == 2 || h == 3 || h == 4) {
            int32_t nr = right0 + dx;
            if (snap) nr = snap_designer_grid(nr, gx);
            nw = std::max<int32_t>(12, nr - nl);
        }
        if (h == 4 || h == 5 || h == 6) {
            int32_t nb = bottom0 + dy;
            if (snap) nb = snap_designer_grid(nb, gy);
            nh = std::max<int32_t>(12, nb - nt);
        }
        if (h == 0 || h == 6 || h == 7) {
            int32_t cand_l = st->start_x + dx;
            if (snap) cand_l = snap_designer_grid(cand_l, gx);
            nl = std::clamp(cand_l, 0, right0 - 12);
            nw = right0 - nl;
        }
        if (h == 0 || h == 1 || h == 2) {
            int32_t cand_t = st->start_y + dy;
            if (snap) cand_t = snap_designer_grid(cand_t, gy);
            nt = std::clamp(cand_t, 0, bottom0 - 12);
            nh = bottom0 - nt;
        }
        st->drag_preview_rects.assign(1, {st->drag_unit_idx, {nl, nt, nw, nh}});
        const std::string ctx_str = "(" + std::to_string(nl) + ", " + std::to_string(nt) +
                                    ")  " + std::to_string(nw) + "×" + std::to_string(nh);
        std::string sb = "调整大小: (" + std::to_string(nl) + ", " + std::to_string(nt) +
                         ")  " + std::to_string(nw) + "×" + std::to_string(nh) +
                         (snap ? "  |  按住 Alt 取消网格吸附 · Esc 取消" : "  |  1px 精调中 · Esc 取消");
        sync_statusbar_drag_preview(app, sb.c_str(), ctx_str.c_str());
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    if (st->drag_handle >= 0 && st->drag_handle < 8) {
        if (!st->drag_active && std::abs(dx) < 2 && std::abs(dy) < 2) return 1;
        st->drag_active = true;
        int32_t pw = st->start_w;
        int32_t ph = st->start_h;
        const int32_t max_w = 4096;
        const int32_t max_h = 4096;
        if (st->drag_handle == 3 || st->drag_handle == 4) {
            int32_t cand = st->start_w + dx;
            if (snap) cand = snap_designer_grid(cand, gx);
            pw = std::clamp(cand, 180, max_w);
        }
        if (st->drag_handle == 4 || st->drag_handle == 5) {
            int32_t cand = st->start_h + dy;
            if (snap) cand = snap_designer_grid(cand, gy);
            ph = std::clamp(cand, 120, max_h);
        }
        st->preview_form_w = pw;
        st->preview_form_h = ph;
        const std::string ctx_str = app.form_title + "  " + std::to_string(pw) + "×" + std::to_string(ph);
        std::string sb = "调整窗体大小: " + std::to_string(pw) + "×" + std::to_string(ph) +
                         "  |  松开确认 · Esc 取消";
        sync_statusbar_drag_preview(app, sb.c_str(), ctx_str.c_str());
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    return 1;
}

int32_t designer_canvas_handle_pointer_up(const DesignerCanvasCtx& ctx,
                                          const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    DesignerCanvasState* st = ctx.st;
    if (st->drag_handle < 0) return 0;

    const int32_t prev = st->drag_handle;
    const bool was_active = st->drag_active;
    const bool additive = st->drag_additive;
    const size_t clicked_u = st->clicked_unit_idx;
    const bool clicked_multi = st->clicked_in_multi;
    auto committed_rects = std::move(st->drag_preview_rects);
    const int32_t next_fw = st->preview_form_w;
    const int32_t next_fh = st->preview_form_h;
    st->drag_handle = -1;
    st->drag_active = false;
    st->drag_additive = false;
    st->drag_marquee_in_form = false;
    st->drag_unit_idx = 0;
    st->clicked_unit_idx = 0;
    st->clicked_in_multi = false;
    st->drag_group_start.clear();
    st->drag_preview_rects.clear();

    if (is_debug_readonly(app) && prev != 200) {
        alg_widget_invalidate(ctx.self);
        return 1;
    }
    if (prev == 300) {
        // 组件箱虚线放置松手（原版 0x51B235：<8×8 放默认尺寸，否则按虚线框；无 Shift 弹回指针）
        const float rx0 = ctx.b.x + std::min(st->drag_x0, st->cur_x);
        const float ry0 = ctx.b.y + std::min(st->drag_y0, st->cur_y);
        const float rx1 = ctx.b.x + std::max(st->drag_x0, st->cur_x);
        const float ry1 = ctx.b.y + std::max(st->drag_y0, st->cur_y);
        const bool use_default = (!was_active || (rx1 - rx0) < 8.0f || (ry1 - ry0) < 8.0f);
        const int32_t gx = std::clamp(app.general_settings.grid_width, 2, 64);
        const int32_t gy = std::clamp(app.general_settings.grid_height, 2, 64);
        const bool snap = app.general_settings.snap_to_grid && (info->alt == 0);
        int32_t px = std::max<int32_t>(0, static_cast<int32_t>(std::round(rx0 - ctx.form_client.x)));
        int32_t py = std::max<int32_t>(0, static_cast<int32_t>(std::round(ry0 - ctx.form_client.y)));
        int32_t pw = std::max<int32_t>(16, static_cast<int32_t>(std::round(rx1 - rx0)));
        int32_t ph = std::max<int32_t>(16, static_cast<int32_t>(std::round(ry1 - ry0)));
        if (snap) {
            px = std::max<int32_t>(0, snap_designer_grid(px, gx));
            py = std::max<int32_t>(0, snap_designer_grid(py, gy));
            if (!use_default) {
                pw = std::max<int32_t>(16, snap_designer_grid(pw, gx));
                ph = std::max<int32_t>(16, snap_designer_grid(ph, gy));
            }
        }
        const std::string tname = app.armed_tool_name;
        const uint32_t ttype = app.armed_tool_data_type;
        if (!tname.empty()) {
            place_component_at_rect(app, tname.c_str(), ttype, px, py, pw, ph, use_default);
        }
        if (info->shift == 0) {
            disarm_toolbox_tool(app, /*quiet=*/true);
        }
        alg_widget_invalidate(ctx.self);
    } else if (prev == 200) {
        const float rx0 = ctx.b.x + std::min(st->drag_x0, st->cur_x);
        const float ry0 = ctx.b.y + std::min(st->drag_y0, st->cur_y);
        const float rx1 = ctx.b.x + std::max(st->drag_x0, st->cur_x);
        const float ry1 = ctx.b.y + std::max(st->drag_y0, st->cur_y);
        // 原版 0x51B165：小于 8×8 的框不算框选，落回选中基窗口
        if (was_active && (rx1 - rx0) >= 8.0f && (ry1 - ry0) >= 8.0f) {
            const auto& units = ctx.designer.units(app);
            std::vector<size_t> boxed = additive ? designer_active_sel_list(ctx) : std::vector<size_t>{};
            for (size_t i = 1; i < units.size(); ++i) {
                if (designer_is_hosted_in_tray(ctx, units[i]) || !units[i].design_visible) continue;
                const alg_rect ur = unit_rect_in_canvas_coord(units, i, ctx.form_client);
                if (ur.x + ur.w >= rx0 && ur.x <= rx1 && ur.y + ur.h >= ry0 && ur.y <= ry1) {
                    auto it = std::find(boxed.begin(), boxed.end(), i);
                    if (additive && it != boxed.end()) boxed.erase(it);
                    else if (it == boxed.end()) boxed.push_back(i);
                }
            }
            if (!boxed.empty()) {
                select_designer_units(app, std::move(boxed), 0);
            } else if (!additive) {
                select_designer_units(app, {}, 0);
            }
        } else if (!additive) {
            select_designer_units(app, {}, 0);
        }
        sync_status_and_title(app);
        alg_widget_invalidate(ctx.self);
    } else if (prev == 100 || (prev >= 110 && prev <= 117)) {
        if (was_active && !committed_rects.empty()) {
            core::DesignerFormState before_st;
            const bool has_before = capture_current_designer_state(
                app, prev == 100 ? "移动组件" : "调整组件大小", before_st);
            std::vector<IDesignerProvider::UnitMoveReq> batch;
            batch.reserve(committed_rects.size());
            for (const auto& [uidx, pr] : committed_rects) {
                batch.push_back(IDesignerProvider::UnitMoveReq{uidx, pr.left, pr.top, pr.width, pr.height});
            }
            const bool moved_any = ctx.designer.move_units_batch(app, batch);
            if (moved_any) {
                if (has_before) push_captured_designer_undo(app, std::move(before_st));
                mark_active_form_tab_unsaved(app);
                refresh_designer_frame(app);
                refresh_fne_property_grid_geometry(app);
            }
        } else if (prev == 100 && !was_active && clicked_multi && clicked_u > 0) {
            // 多选状态下原地单击其中某一个已选组件（未拖动）：聚焦并单选它，刷新属性栏
            select_designer_units(app, {clicked_u}, clicked_u);
        }
        sync_status_and_title(app);
        alg_widget_invalidate(ctx.self);
    } else if (prev >= 0 && prev < 8) {
        if (was_active && next_fw > 0 && next_fh > 0 &&
            (next_fw != app.form_w || next_fh != app.form_h)) {
            push_designer_undo_snapshot(app, "调整窗体大小");
            ctx.designer.resize_form(app, next_fw, next_fh);
            mark_active_form_tab_unsaved(app);
            sync_native_form(app);
            if (app.fne_host.core_loaded()) populate_fne_property_grid(app, 0);
            else sync_props_from_form(app);
            log_out(app, ALG_CONSOLE_INFO,
                    "设计窗体尺寸更新: " + std::to_string(app.form_w) + "×" + std::to_string(app.form_h));
        }
        sync_status_and_title(app);
        alg_widget_invalidate(ctx.self);
    }
    return 1;
}

int32_t designer_canvas_handle_pointer_down_right(const DesignerCanvasCtx& ctx,
                                                  const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    alg_widget_set_focus(ctx.self);
    const float wx = ctx.b.x + info->x;
    const float wy = ctx.b.y + info->y;
    if (ctx.canvas_editable && ctx.designer.is_ready(app)) {
        const size_t hit_idx = (ctx.tray.visible && designer_pt_in_rect(wx, wy, ctx.tray.band))
                                   ? designer_hit_tray_chip(ctx, wx, wy)
                                   : designer_hit_child_unit(ctx, wx, wy);
        const auto cur_sel = designer_active_sel_list(ctx);
        if (hit_idx > 0) {
            if (std::find(cur_sel.begin(), cur_sel.end(), hit_idx) == cur_sel.end()) {
                select_designer_units(app, {hit_idx}, hit_idx);
            }
        } else {
            select_designer_units(app, {}, 0);
        }
        alg_widget_invalidate(ctx.self);
    }
    show_designer_context_menu(app, wx, wy);
    return 1;
}

} // namespace easycore_ide
