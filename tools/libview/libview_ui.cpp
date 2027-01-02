#include "libview_ui_paint_common.hpp"
#include "win_assoc.hpp"

#include <algui/algui_animation.h>
#include <algui/algui_edit.h>
#include <algui/algui_extras.h>
#include <algui/algui_transfer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace libview::ui {
using namespace detail;

namespace {

// AlGUI Callbacks

void ALG_CALL on_theme_switch(alg_widget sw, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app) return;
    const bool night = algui_switch_is_on(sw) != 0;
    // Snap the page palette cleanly in a single frame (just like EasyLens IDE / macOS),
    // leaving 100% of frame budget to the Day/Night switch's celestial sun<->moon spring
    // and sparkle animation over its tiny 56x28 dirty rect (zero full-window BitBlt stall).
    alg_spring_snap(&app->night_t, night ? 1.0f : 0.0f);
    app->sync_edit_box_styles(night);
    if (app->window) {
        alg_window_set_background_color(app->window, make_palette(night ? 1.0f : 0.0f).bg);
    }
    if (app->canvas_w) {
        alg_widget_invalidate(app->canvas_w);
    }
}

void ALG_CALL on_tree_search_change(alg_widget ed, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app) return;
    const char* txt = alg_widget_get_text(ed);
    app->tree_query = txt ? txt : "";
    app->rebuild_tree();
    alg_widget_invalidate(app->canvas_w);
}

void ALG_CALL on_drawer_search_change(alg_widget ed, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app) return;
    const char* txt = alg_widget_get_text(ed);
    app->drawer_query = txt ? txt : "";
    app->rebuild_drawer_filter();
    alg_widget_invalidate(app->canvas_w);
}

void ALG_CALL on_window_resize(alg_window /*win*/, float width, float height, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app || !app->canvas_w) return;
    const alg_rect full{0.0f, 0.0f, width, height};
    alg_widget_set_bounds(app->canvas_w, &full);
    app->layout_chrome(full);
    alg_widget_notify_resize(app->canvas_w);
    alg_widget_invalidate(app->canvas_w);
}

void ALG_CALL on_drop_files(alg_window /*win*/, const char* const* paths_utf8,
                            int32_t count, float /*x*/, float /*y*/, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app || !paths_utf8 || count <= 0 || !paths_utf8[0]) return;
    const std::filesystem::path p = edk::pkg::utf8_to_path(paths_utf8[0]);
    if (app->open_target(p, /*force_sandbox=*/false, /*show_toast_msg=*/true)) {
        alg_spring_snap(&app->drop_flash, 1.0f);
        alg_spring_set_target(&app->drop_flash, 0.0f);
        app->wake_animation();
    }
}

int32_t ALG_CALL on_window_command(alg_window /*win*/, uint32_t cmd_id, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app) return 0;
    if (cmd_id == 10) {
        HitButton hb{{}, HIT_BTN_OPEN, {}};
        app->handle_hit_click(hb);
        return 1;
    }
    if (cmd_id == 11) {
        if (app->drawer_open && app->drawer_search) {
            algui_edit_box_focus(app->drawer_search);
        } else if (app->has_document() && app->tree_search) {
            algui_edit_box_focus(app->tree_search);
        }
        return 1;
    }
    if (cmd_id == 12) {
        app->set_drawer_open(!app->drawer_open);
        return 1;
    }
    if (cmd_id == 13) {
        if (app->drawer_open) {
            app->set_drawer_open(false);
            return 1;
        }
        if (!app->tree_query.empty()) {
            app->tree_query.clear();
            if (app->tree_search) alg_widget_set_text(app->tree_search, "");
            app->rebuild_tree();
            alg_widget_invalidate(app->canvas_w);
            return 1;
        }
        return 0;
    }
    return 0;
}

int32_t ALG_CALL main_canvas_proc(alg_widget self, int32_t event,
                                  const alg_widget_event_info* info, void* user) {
    auto* app = static_cast<LibViewApp*>(user);
    if (!app) return 0;

    switch (event) {
        case ALG_WE_RESIZE: {
            const alg_rect b = alg_widget_get_bounds(self);
            app->layout_chrome(b);
            alg_widget_invalidate(self);
            return 1;
        }

        case ALG_WE_TICK: {
            const float dt = clampf(info ? info->delta : 16.0f, 1.0f, 50.0f);
            app->time_s += dt * 0.001f;

            bool any = false;
            auto step_s = [&](alg_spring& sp) {
                if (alg_spring_step(&sp, dt) != 0) any = true;
            };

            step_s(app->night_t);
            step_s(app->view_enter);
            for (std::size_t i = 0; i < app->card_enter.size(); ++i) {
                if (app->card_delay_ms[i] > 0.0f) {
                    app->card_delay_ms[i] = std::max(0.0f, app->card_delay_ms[i] - dt);
                    any = true;
                } else {
                    step_s(app->card_enter[i]);
                }
            }
            step_s(app->ring_anim);
            step_s(app->tree_scroll);
            step_s(app->tree_sel_y);
            step_s(app->tree_hover_y);
            step_s(app->tree_hover_alpha);
            step_s(app->tree_expand_anim);
            step_s(app->detail_scroll);
            step_s(app->drawer_anim);
            step_s(app->drawer_scroll);
            step_s(app->hero_rx);
            step_s(app->hero_ry);
            step_s(app->hero_hover);
            step_s(app->assoc_glow);
            step_s(app->drop_flash);
            for (auto& s : app->metric_hover) step_s(s);
            for (auto& kv : app->chevron_springs) step_s(kv.second);

            if (app->drawer_search && (app->drawer_open || app->drawer_anim.value > 0.005f || alg_widget_is_visible(app->drawer_search))) {
                const bool show_ds = app->drawer_open && app->drawer_anim.value > 0.25f;
                const bool cur_vis = alg_widget_is_visible(app->drawer_search) != 0;
                if (show_ds != cur_vis) {
                    alg_widget_set_visible(app->drawer_search, show_ds ? 1 : 0);
                }
                if (show_ds) {
                    const float slide_x = lerpf(-kDrawerW, 0.0f, clampf(app->drawer_anim.value, 0.0f, 1.0f));
                    const alg_rect dsr{slide_x + 14.0f, kHeaderH + 44.0f, kDrawerW - 28.0f, 32.0f};
                    alg_widget_set_bounds(app->drawer_search, &dsr);
                }
            }

            const bool want_dark = app->night_t.value >= 0.5f;
            if (want_dark != app->edits_styled_dark) {
                app->sync_edit_box_styles(want_dark);
                if (app->window) {
                    alg_window_set_background_color(app->window, make_palette(want_dark ? 1.0f : 0.0f).bg);
                }
            }

            const bool was_running = app->anim_running;
            app->anim_running = any;
            if (any || was_running) {
                alg_widget_invalidate(self);
            }
            return any ? 1 : 0;
        }

        case ALG_WE_KEY_DOWN: {
            if (!info) return 0;
            app->handle_key_down(info->key);
            return 1;
        }

        case ALG_WE_WHEEL: {
            if (!info) return 0;
            const float px = info->x;
            const float py = info->y;
            const float step = info->delta * 112.0f;

            if (app->drawer_open && app->drawer_anim.value > 0.2f) {
                if (pt_in_rect(px, py, app->drawer_list_rect)) {
                    const float next = clampf(app->drawer_scroll.target - step, 0.0f, app->drawer_max_scroll);
                    alg_spring_set_target(&app->drawer_scroll, next);
                    app->wake_animation();
                    return 1;
                }
                return 1;
            }
            if (app->has_document() && pt_in_rect(px, py, app->tree_list_rect)) {
                const float next = clampf(app->tree_scroll.target - step, 0.0f, app->tree_max_scroll);
                alg_spring_set_target(&app->tree_scroll, next);
                app->wake_animation();
                return 1;
            }
            if (app->has_document() && pt_in_rect(px, py, app->detail_pane_rect)) {
                const float next = clampf(app->detail_scroll.target - step, 0.0f, app->detail_max_scroll);
                alg_spring_set_target(&app->detail_scroll, next);
                app->wake_animation();
                return 1;
            }
            return 0;
        }

        case ALG_WE_CURSOR_QUERY: {
            if (!info) return -1;
            const float px = info->x;
            const float py = info->y;
            for (auto it = app->hit_buttons.rbegin(); it != app->hit_buttons.rend(); ++it) {
                if (pt_in_rect(px, py, it->rect)) return ALG_CURSOR_HAND;
            }
            if (app->drawer_open && app->drawer_anim.value > 0.2f) {
                if (pt_in_rect(px, py, app->drawer_list_rect)) return ALG_CURSOR_HAND;
                return ALG_CURSOR_ARROW;
            }
            if (app->has_document() && pt_in_rect(px, py, app->tree_list_rect)) return ALG_CURSOR_HAND;
            return ALG_CURSOR_ARROW;
        }

        case ALG_WE_POINTER_MOVE: {
            const float px = info ? info->x : -1000.0f;
            const float py = info ? info->y : -1000.0f;
            app->pointer_x = px;
            app->pointer_y = py;

            const int32_t prev_hit = app->hover_hit_id;
            const int32_t prev_slot = app->hover_hit_slot;
            app->hover_hit_id = HIT_NONE;
            app->hover_hit_slot = -1;
            for (int32_t idx = static_cast<int32_t>(app->hit_buttons.size()) - 1; idx >= 0; --idx) {
                if (pt_in_rect(px, py, app->hit_buttons[static_cast<size_t>(idx)].rect)) {
                    app->hover_hit_id = app->hit_buttons[static_cast<size_t>(idx)].id;
                    app->hover_hit_slot = idx;
                    break;
                }
            }

            const int32_t prev_drow = app->hover_drawer_row;
            app->hover_drawer_row = -1;
            if (app->drawer_open && app->drawer_anim.value > 0.4f) {
                if (pt_in_rect(px, py, app->drawer_list_rect)) {
                    const int32_t row = static_cast<int32_t>(
                        std::floor((py - app->drawer_list_rect.y + app->drawer_scroll.value) / kDrawerRowH));
                    if (row >= 0 && row < static_cast<int32_t>(app->filtered_drawer.size())) {
                        app->hover_drawer_row = row;
                    }
                }
                alg_spring_set_target(&app->tree_hover_alpha, 0.0f);
                alg_spring_set_target(&app->hero_rx, 0.0f);
                alg_spring_set_target(&app->hero_ry, 0.0f);
                alg_spring_set_target(&app->hero_hover, 0.0f);
                if (prev_drow != app->hover_drawer_row || prev_hit != app->hover_hit_id) {
                    app->wake_animation();
                }
                return 1;
            }

            bool need_anim = false;
            const TreeNode* sel = app->find_selected_node();
            const bool on_info = sel && (sel->kind == TreeNodeKind::LibInfo ||
                                         sel->kind == TreeNodeKind::EcInfo ||
                                         sel->kind == TreeNodeKind::BinOverview);
            if (on_info && py > kHeaderH && pt_in_rect(px, py, app->hero_rect)) {
                const float nx = clampf((px - app->hero_rect.x) / std::max(1.0f, app->hero_rect.w), 0.0f, 1.0f);
                const float ny = clampf((py - app->hero_rect.y) / std::max(1.0f, app->hero_rect.h), 0.0f, 1.0f);
                app->hero_mx = nx;
                app->hero_my = ny;
                alg_spring_set_target(&app->hero_ry, (nx - 0.5f) * 6.0f);
                alg_spring_set_target(&app->hero_rx, (0.5f - ny) * 5.0f);
                alg_spring_set_target(&app->hero_hover, 1.0f);
                need_anim = true;
            } else if (app->hero_hover.target > 0.01f) {
                alg_spring_set_target(&app->hero_rx, 0.0f);
                alg_spring_set_target(&app->hero_ry, 0.0f);
                alg_spring_set_target(&app->hero_hover, 0.0f);
                need_anim = true;
            }

            int32_t hm = -1;
            if (app->hover_hit_id >= HIT_METRIC_CARD_BASE && app->hover_hit_id < HIT_METRIC_CARD_BASE + 4) {
                hm = app->hover_hit_id - HIT_METRIC_CARD_BASE;
            }
            if (hm != app->hover_metric_card) {
                app->hover_metric_card = hm;
                for (int i = 0; i < 4; ++i) {
                    alg_spring_set_target(&app->metric_hover[static_cast<size_t>(i)], (i == hm) ? 1.0f : 0.0f);
                }
                need_anim = true;
            }

            const int32_t prev_trow = app->hover_tree_row;
            app->hover_tree_row = -1;
            if (app->has_document() && pt_in_rect(px, py, app->tree_list_rect)) {
                const int32_t row = static_cast<int32_t>(
                    std::floor((py - app->tree_list_rect.y + app->tree_scroll.value) / kTreeRowH));
                if (row >= 0 && row < static_cast<int32_t>(app->tree_nodes.size())) {
                    app->hover_tree_row = row;
                    const float target_y = static_cast<float>(row) * kTreeRowH;
                    if (!app->tree_hover_initialized) {
                        alg_spring_snap(&app->tree_hover_y, target_y);
                        app->tree_hover_initialized = true;
                    } else {
                        alg_spring_set_target(&app->tree_hover_y, target_y);
                    }
                    alg_spring_set_target(&app->tree_hover_alpha, 1.0f);
                    if (prev_trow != row || app->tree_hover_alpha.value < 0.99f) need_anim = true;
                } else if (app->tree_hover_alpha.target > 0.01f) {
                    alg_spring_set_target(&app->tree_hover_alpha, 0.0f);
                    need_anim = true;
                }
            } else if (app->tree_hover_alpha.target > 0.01f) {
                alg_spring_set_target(&app->tree_hover_alpha, 0.0f);
                need_anim = true;
            }

            if (need_anim) {
                app->wake_animation();
            } else if (!app->anim_running && (prev_hit != app->hover_hit_id || prev_slot != app->hover_hit_slot)) {
                alg_widget_invalidate(self);
            }
            return 1;
        }

        case ALG_WE_POINTER_LEAVE: {
            app->hover_hit_id = HIT_NONE;
            app->hover_hit_slot = -1;
            app->hover_tree_row = -1;
            app->hover_drawer_row = -1;
            app->hover_metric_card = -1;
            alg_spring_set_target(&app->tree_hover_alpha, 0.0f);
            alg_spring_set_target(&app->hero_rx, 0.0f);
            alg_spring_set_target(&app->hero_ry, 0.0f);
            alg_spring_set_target(&app->hero_hover, 0.0f);
            for (auto& s : app->metric_hover) alg_spring_set_target(&s, 0.0f);
            app->wake_animation();
            return 1;
        }

        case ALG_WE_POINTER_DOWN: {
            if (!info) return 0;
            const float px = info->x;
            const float py = info->y;
            alg_widget_set_focus(self);

            for (auto it = app->hit_buttons.rbegin(); it != app->hit_buttons.rend(); ++it) {
                if (pt_in_rect(px, py, it->rect)) {
                    const HitButton clicked = *it;
                    app->handle_hit_click(clicked);
                    if (!app->anim_running) alg_widget_invalidate(self);
                    return 1;
                }
            }

            if (app->drawer_open && app->drawer_anim.value > 0.2f) {
                if (pt_in_rect(px, py, app->drawer_list_rect)) {
                    const int32_t row = static_cast<int32_t>(
                        std::floor((py - app->drawer_list_rect.y + app->drawer_scroll.value) / kDrawerRowH));
                    if (row >= 0 && row < static_cast<int32_t>(app->filtered_drawer.size())) {
                        const int32_t idx = app->filtered_drawer[static_cast<size_t>(row)];
                        const auto& ent = app->installed[static_cast<size_t>(idx)];
                        const std::filesystem::path target = !ent.meta_path.empty()
                                                                 ? ent.package_dir
                                                                 : (!ent.fne64_path.empty() ? ent.fne64_path : ent.fne32_path);
                        app->set_drawer_open(false);
                        (void)app->open_target(target, /*force_sandbox=*/false, /*show_toast_msg=*/false);
                        if (!app->anim_running) alg_widget_invalidate(self);
                        return 1;
                    }
                }
                if (py > kHeaderH && !pt_in_rect(px, py, app->drawer_panel_rect)) {
                    app->set_drawer_open(false);
                    if (!app->anim_running) alg_widget_invalidate(self);
                    return 1;
                }
                return 1;
            }

            if (app->has_document() && pt_in_rect(px, py, app->tree_list_rect)) {
                const int32_t row = static_cast<int32_t>(
                    std::floor((py - app->tree_list_rect.y + app->tree_scroll.value) / kTreeRowH));
                if (row >= 0 && row < static_cast<int32_t>(app->tree_nodes.size())) {
                    const TreeNode node = app->tree_nodes[static_cast<size_t>(row)];
                    const float chevron_right = app->tree_list_rect.x + 12.0f + static_cast<float>(node.depth) * 15.0f + 22.0f;
                    if (node.expandable && px <= chevron_right) {
                        app->toggle_tree_expand(node.key);
                    } else {
                        const bool already_sel = (app->selected_key == node.key);
                        app->select_tree_key(node.key, /*push_history=*/true, /*ensure_visible=*/false);
                        if (node.expandable) {
                            if (already_sel) {
                                app->toggle_tree_expand(node.key);
                            } else if (!node.expanded && app->tree_query.empty()) {
                                app->toggle_tree_expand(node.key);
                            }
                        }
                    }
                    if (!app->anim_running) alg_widget_invalidate(self);
                    return 1;
                }
            }
            return 0;
        }

        case ALG_WE_PAINT: {
            if (!info || !info->canvas) return 0;
            const alg_rect b = alg_widget_get_bounds(self);
            app->paint(info->canvas, b);
            return 1;
        }

        default:
            return 0;
    }
}

} // namespace

void LibViewApp::init_springs(bool light_mode) {
    alg_spring_init(&night_t, light_mode ? 0.0f : 1.0f, 0.35f, 0.88f);
    alg_spring_init(&view_enter, 1.0f, 0.36f, 0.88f);
    for (std::size_t i = 0; i < card_enter.size(); ++i) {
        alg_spring_init(&card_enter[i], 1.0f, 0.42f, 0.84f);
        card_delay_ms[i] = 0.0f;
    }
    alg_spring_init(&ring_anim, 0.0f, 0.68f, 0.82f);
    alg_spring_set_target(&ring_anim, 1.0f);
    alg_spring_init(&tree_scroll, 0.0f, 0.28f, 0.96f);
    alg_spring_init(&tree_sel_y, 0.0f, 0.30f, 0.80f);
    alg_spring_init(&tree_hover_y, 0.0f, 0.24f, 0.90f);
    alg_spring_init(&tree_hover_alpha, 0.0f, 0.22f, 0.94f);
    alg_spring_init(&tree_expand_anim, 1.0f, 0.32f, 0.86f);
    alg_spring_init(&detail_scroll, 0.0f, 0.28f, 0.96f);
    alg_spring_init(&drawer_anim, 0.0f, 0.36f, 0.86f);
    alg_spring_init(&drawer_scroll, 0.0f, 0.28f, 0.96f);
    alg_spring_init(&hero_rx, 0.0f, 0.32f, 0.86f);
    alg_spring_init(&hero_ry, 0.0f, 0.32f, 0.86f);
    alg_spring_init(&hero_hover, 0.0f, 0.30f, 0.88f);
    for (auto& s : metric_hover) alg_spring_init(&s, 0.0f, 0.28f, 0.82f);
    alg_spring_init(&assoc_glow, fne_associated ? 1.0f : 0.0f, 0.34f, 0.84f);
    alg_spring_init(&drop_flash, 0.0f, 0.46f, 0.86f);
}

void LibViewApp::wake_animation() {
    if (!canvas_w) return;
    if (!anim_running) {
        anim_running = true;
        alg_widget_request_frame(canvas_w, 0.0f);
    }
}

void LibViewApp::trigger_view_entrance() {
    alg_spring_snap(&view_enter, 0.0f);
    alg_spring_set_target(&view_enter, 1.0f);
    for (std::size_t i = 0; i < card_enter.size(); ++i) {
        alg_spring_snap(&card_enter[i], 0.0f);
        alg_spring_set_target(&card_enter[i], 1.0f);
        card_delay_ms[i] = static_cast<float>(i) * 28.0f;
    }
    wake_animation();
}

float LibViewApp::card_enter_offset(int slot) const noexcept {
    const int idx = std::clamp(slot, 0, static_cast<int>(card_enter.size()) - 1);
    const float t = clampf(card_enter[static_cast<size_t>(idx)].value, 0.0f, 1.15f);
    return (1.0f - t) * 16.0f;
}

void LibViewApp::layout_chrome(const alg_rect& bounds) {
    header_rect = alg_rect{0.0f, 0.0f, bounds.w, kHeaderH};
    const float body_h = std::max(0.0f, bounds.h - kHeaderH);

    tree_pane_rect = alg_rect{0.0f, kHeaderH, kTreePaneW, body_h};
    tree_list_rect = alg_rect{0.0f, kHeaderH + 84.0f, kTreePaneW, std::max(0.0f, body_h - 84.0f - 28.0f)};
    detail_pane_rect = alg_rect{kTreePaneW, kHeaderH, std::max(0.0f, bounds.w - kTreePaneW), body_h};

    drawer_panel_rect = alg_rect{0.0f, kHeaderH, kDrawerW, body_h};
    drawer_list_rect = alg_rect{0.0f, kHeaderH + 110.0f, kDrawerW, std::max(0.0f, body_h - 110.0f - 8.0f)};

    if (window) {
        const float drag_w = std::max(240.0f, bounds.w - 494.0f);
        const alg_rect drag_r{0.0f, 0.0f, drag_w, kHeaderH};
        alg_window_set_drag_band(window, &drag_r);
    }

    if (theme_switch) {
        const alg_rect sw_r{bounds.w - 174.0f, 13.0f, 56.0f, 28.0f};
        alg_widget_set_bounds(theme_switch, &sw_r);
    }

    if (tree_search) {
        alg_widget_set_visible(tree_search, has_document() ? 1 : 0);
        if (has_document()) {
            const alg_rect tr{12.0f, kHeaderH + 10.0f, kTreePaneW - 24.0f, 32.0f};
            alg_widget_set_bounds(tree_search, &tr);
            algui_edit_box_set_placeholder(
                tree_search,
                doc_mode == DocMode::EcModule ? "搜索子程序、类、DLL、函数..."
                : doc_mode == DocMode::BinaryFile ? "搜索导入库或函数名..."
                                                  : "搜索命令、类型、导入DLL...");
        }
    }

    if (drawer_search && !drawer_open) {
        alg_widget_set_visible(drawer_search, 0);
    }

    const float total_th = static_cast<float>(tree_nodes.size()) * kTreeRowH + 14.0f;
    tree_max_scroll = std::max(0.0f, total_th - std::max(1.0f, tree_list_rect.h));
    const float total_dh = static_cast<float>(filtered_drawer.size()) * kDrawerRowH + 12.0f;
    drawer_max_scroll = std::max(0.0f, total_dh - std::max(1.0f, drawer_list_rect.h));
}

void LibViewApp::sync_edit_box_styles(bool dark) {
    edits_styled_dark = dark;
    auto style_one = [&](alg_widget ed) {
        if (!ed) return;
        alg_widget_set_font_size(ed, 12.5f);
        alg_widget_set_style_number(ed, ALGUI_STYLE_SEARCH_MODE, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 7.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND,
                                       dark ? rgba(0x19, 0x1D, 0x24) : rgba(0xFF, 0xFF, 0xFF));
        alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR,
                                       dark ? rgba(0x2B, 0x31, 0x3C) : rgba(0xDC, 0xE0, 0xE6));
        alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                                   dark ? rgba(0x5E, 0x81, 0xF4) : rgba(0x3B, 0x5B, 0xDB),
                                   ALG_STATE_FOCUSED);
        alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR,
                                       dark ? rgba(0xED, 0xF0, 0xF5) : rgba(0x11, 0x18, 0x27));
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_PLACEHOLDER_COLOR,
                                       dark ? rgba(0x69, 0x73, 0x84) : rgba(0x9C, 0xA3, 0xAF));
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                       dark ? rgba(0x5E, 0x81, 0xF4) : rgba(0x3B, 0x5B, 0xDB));
        alg_widget_invalidate(ed);
    };
    style_one(tree_search);
    style_one(drawer_search);
}

void LibViewApp::show_toast(const std::string& text, int32_t kind) {
    if (!window || text.empty()) return;
    alg_widget root = alg_window_root(window);
    if (!root) return;
    alg_widget t = algui_toast_show(root, text.c_str(), kind);
    if (!t) return;
    alg_widget_set_focusable(t, 0);
    alg_widget_set_font_size(t, 12.4f);
    const bool dark = night_t.value >= 0.5f;
    const alg_color accent_border = (kind == 1) ? rgba(0x2A, 0xB5, 0x80)
                                    : (kind == 3) ? rgba(0xE0, 0x5D, 0x6A)
                                                  : rgba(0x5E, 0x81, 0xF4);
    alg_widget_set_style_color_all(t, ALG_STYLE_BACKGROUND,
                                   dark ? rgba(0x1D, 0x22, 0x2B, 248) : rgba(0xFF, 0xFF, 0xFF, 250));
    alg_widget_set_style_color_all(t, ALG_STYLE_BORDER_COLOR, accent_border);
    alg_widget_set_style_color_all(t, ALG_STYLE_TEXT_COLOR,
                                   dark ? rgba(0xED, 0xF0, 0xF5) : rgba(0x11, 0x18, 0x27));
    alg_widget_set_style_number(t, ALG_STYLE_BORDER_RADIUS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(t, ALGUI_STYLE_TOAST_DURATION, 2200.0f, ALG_STYLE_ANY_STATE);

    const alg_rect body = alg_widget_get_bounds(root);
    const float tw = std::clamp(std::ceil(estimate_utf8_text_width(text, 12.4f) + 38.0f),
                                190.0f, 430.0f);
    const alg_rect r{std::max(12.0f, body.w - tw - 16.0f), std::max(60.0f, body.h - 52.0f), tw, 36.0f};
    alg_widget_set_bounds(t, &r);
    alg_widget_request_frame(t, 16.0f);
}

void LibViewApp::copy_to_clipboard(const std::string& text, const std::string& toast_msg) {
    if (!window || text.empty()) return;
    if (alg_clipboard_set_text(window, text.c_str()) != 0) {
        show_toast(toast_msg, 1);
    } else {
        show_toast("复制到剪贴板失败", 3);
    }
}

// GUI Application Entry Point

int run_gui_app(const GuiLaunchOptions& opts) {
    alg_engine_desc ed{};
    ed.struct_size = sizeof(ed);
#ifdef _WIN32
    ed.default_font_utf8 = "Microsoft YaHei UI";
#else
    ed.default_font_utf8 = "Noto Sans CJK SC";
#endif
    ed.default_font_size = 13.0f;

    const alg_engine engine = alg_engine_create(&ed);
    if (!engine) return 1;
    algui_extras_register(engine);

    LibViewApp app{};
    app.engine = engine;
    const auto self_exe = current_executable_path();
    app.exe_dir = self_exe.empty() ? std::filesystem::current_path() : self_exe.parent_path();
    app.fne_associated = is_viewer_associated_to_self();
    app.init_springs(opts.light_mode);

    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = "easylibview.main_canvas";
    cls.user_data_size = 0;
    cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE | ALG_WCF_EXPLICIT_CURSOR;
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = main_canvas_proc;
    cls.user = &app;
    alg_widget_class_register(engine, &cls);

    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.title_utf8 = "EasyLibView · 支持库与易模块查看器";
    wd.width = kDefaultWinW;
    wd.height = kDefaultWinH;
    wd.flags = ALG_WINDOW_RESIZABLE | ALG_WINDOW_FRAMELESS;

    const alg_window win = alg_window_create(engine, &wd);
    if (!win) {
        alg_engine_destroy(engine);
        return 1;
    }
    app.window = win;
    alg_window_set_resize_border(win, 6);
    alg_window_set_background_color(win, make_palette(opts.light_mode ? 0.0f : 1.0f).bg);

    const alg_widget root = alg_window_root(win);
    const alg_rect full_r{0.0f, 0.0f, static_cast<float>(kDefaultWinW), static_cast<float>(kDefaultWinH)};
    app.canvas_w = alg_widget_create_ex(root, "easylibview.main_canvas", &full_r);

    const alg_rect sw_r{static_cast<float>(kDefaultWinW) - 174.0f, 13.0f, 56.0f, 28.0f};
    app.theme_switch = alg_widget_create_ex(app.canvas_w, ALGUI_CLASS_SWITCH, &sw_r);
    alg_widget_set_focusable(app.theme_switch, 0);
    algui_switch_set_variant(app.theme_switch, ALGUI_SWITCH_DAY_NIGHT);
    algui_switch_snap_on(app.theme_switch, opts.light_mode ? 0 : 1);
    alg_widget_on_click(app.theme_switch, on_theme_switch, &app);

    const alg_rect tsr{12.0f, kHeaderH + 10.0f, kTreePaneW - 24.0f, 32.0f};
    app.tree_search = alg_widget_create_ex(app.canvas_w, ALGUI_CLASS_EDIT_BOX, &tsr);
    algui_edit_box_on_change(app.tree_search, on_tree_search_change, &app);
    alg_widget_set_visible(app.tree_search, 0);

    const alg_rect dsr{14.0f, kHeaderH + 44.0f, kDrawerW - 28.0f, 32.0f};
    app.drawer_search = alg_widget_create_ex(app.canvas_w, ALGUI_CLASS_EDIT_BOX, &dsr);
    algui_edit_box_set_placeholder(app.drawer_search, "筛选本机已安装支持库...");
    algui_edit_box_on_change(app.drawer_search, on_drawer_search_change, &app);
    alg_widget_set_visible(app.drawer_search, 0);

    app.sync_edit_box_styles(!opts.light_mode);

    alg_window_on_resize(win, on_window_resize, &app);
    alg_window_set_drop_files_handler(win, on_drop_files, &app);

    const alg_accel_entry accels[] = {
        {10, ALG_KEY_NONE,   'O', ALG_ACCEL_CTRL},
        {11, ALG_KEY_NONE,   'F', ALG_ACCEL_CTRL},
        {12, ALG_KEY_NONE,   'L', ALG_ACCEL_CTRL},
        {13, ALG_KEY_ESCAPE,  0,  0},
    };
    alg_window_set_accelerators(win, accels, static_cast<int32_t>(std::size(accels)));
    alg_window_on_command(win, on_window_command, &app);

    app.refresh_installed_catalog();
    app.layout_chrome(full_r);

    if (!opts.initial_path.empty()) {
        (void)app.open_target(opts.initial_path, opts.force_probe, /*show_toast_msg=*/false);
        if (opts.initial_tab > 0) {
            app.select_initial_tab_compat(opts.initial_tab);
        }
    }

    app.wake_animation();

    int rc = 0;
    if (!opts.shot_path.empty()) {
        for (int t = 0; t < 76; ++t) {
            alg_window_inject_tick(win, 16.0f);
        }
        if (alg_window_render_to_png(win, opts.shot_path.c_str(), 0, 0) != 1) {
            std::fprintf(stderr, "[EasyLibView] Failed to write screenshot: %s\n", opts.shot_path.c_str());
            rc = 1;
        } else {
            std::printf("[EasyLibView] Screenshot written: %s\n", opts.shot_path.c_str());
        }
    } else {
        alg_window_show(win);
        rc = alg_run(engine);
    }

    alg_window_destroy(win);
    alg_engine_destroy(engine);
    return rc;
}

} // namespace libview::ui
