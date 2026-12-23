#include "libview_ui.hpp"
#include "win_assoc.hpp"

#include <algui/algui_animation.h>
#include <algui/algui_edit.h>
#include <algui/algui_extras.h>
#include <algui/algui_transfer.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace libview::ui {

namespace {

constexpr int32_t kDefaultWinW = 1120;
constexpr int32_t kDefaultWinH = 720;
constexpr float   kHeaderH     = 54.0f;
constexpr float   kTreePaneW   = 274.0f;
constexpr float   kTreeRowH    = 33.0f;
constexpr float   kDrawerW     = 312.0f;
constexpr float   kDrawerRowH  = 52.0f;

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle_lower) {
    if (needle_lower.empty()) return true;
    if (haystack.empty()) return false;
    return to_lower_ascii(haystack).find(needle_lower) != std::string::npos;
}

bool write_text_file(const std::filesystem::path& path, std::string_view content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(out);
}

std::string format_lib_arg_type(const easy_libmeta::LibraryMeta& lib, const easy_libmeta::CommandArgMeta& a) {
    return decode_data_type_name(a.type, &lib);
}

#ifdef _WIN32
void set_native_window_title(alg_window win, std::string_view title_utf8) {
    if (!win) return;
    HWND hwnd = static_cast<HWND>(alg_window_native_handle(win));
    if (!hwnd) return;
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, title_utf8.data(), static_cast<int>(title_utf8.size()), nullptr, 0);
    if (n <= 0) return;
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, title_utf8.data(), static_cast<int>(title_utf8.size()), w.data(), n);
    ::SetWindowTextW(hwnd, w.c_str());
}
#else
void set_native_window_title(alg_window, std::string_view) {}
#endif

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

// Developer Code Formatters

std::string format_lib_cmd_call(const easy_libmeta::LibraryMeta& lib,
                                const easy_libmeta::CommandMeta& cmd,
                                bool with_arg_hints) {
    std::ostringstream oss;
    oss << cmd.name << " (";
    for (std::size_t i = 0; i < cmd.args.size(); ++i) {
        if (i > 0) oss << ", ";
        const auto& a = cmd.args[i];
        const std::string aname = a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name;
        const bool is_opt = (a.state & edk::abi::Raw(edk::abi::ArgState::HasDefaultValue)) != 0 ||
                            (a.state & edk::abi::Raw(edk::abi::ArgState::DefaultValueEmpty)) != 0;
        const bool is_ref = (a.state & edk::abi::Raw(edk::abi::ArgState::ReceiveVar)) != 0 ||
                            (a.state & edk::abi::Raw(edk::abi::ArgState::ReceiveVarOrArray)) != 0 ||
                            (a.state & edk::abi::Raw(edk::abi::ArgState::ReceiveVarArray)) != 0;
        if (with_arg_hints) {
            if (is_opt) oss << "[";
            oss << format_lib_arg_type(lib, a) << " " << aname;
            if (is_ref) oss << " 参考";
            if (is_opt) oss << "]";
        } else {
            oss << aname;
        }
    }
    oss << ")";
    return oss.str();
}

std::string format_lib_cmd_decl(const easy_libmeta::LibraryMeta& lib,
                                const easy_libmeta::CommandMeta& cmd) {
    std::ostringstream oss;
    const std::string ret = decode_data_type_name(cmd.return_type, &lib);
    oss << "调用格式: 〈" << (ret.empty() ? "无返回值" : ret)
        << "〉 " << format_lib_cmd_call(lib, cmd, true);
    if (!cmd.english.empty()) oss << "\n英文名称: " << cmd.english;
    if (!cmd.symbol.empty())  oss << "\nC 符号: " << cmd.symbol;
    if (!cmd.explain.empty()) oss << "\n说明: " << cmd.explain;
    for (std::size_t i = 0; i < cmd.args.size(); ++i) {
        const auto& a = cmd.args[i];
        const auto tags = decode_arg_state_tags(a.state);
        oss << "\n  参数<" << (i + 1) << "> " << (a.name.empty() ? "未命名" : a.name)
            << " (" << format_lib_arg_type(lib, a);
        for (const auto& tg : tags) oss << ", " << tg;
        oss << ")";
        if (!a.explain.empty()) oss << ": " << a.explain;
    }
    return oss.str();
}

std::string format_ec_sub_call(const EcSubroutine& sub, bool with_arg_hints) {
    std::ostringstream oss;
    if (sub.is_class_method && !sub.assembly_name.empty()) {
        oss << sub.assembly_name << ".";
    }
    oss << sub.name << " (";
    for (std::size_t i = 0; i < sub.args.size(); ++i) {
        if (i > 0) oss << ", ";
        const auto& a = sub.args[i];
        const std::string aname = a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name;
        if (with_arg_hints) {
            if (a.optional) oss << "[";
            oss << a.type_name << " " << aname;
            if (a.by_ref) oss << " 参考";
            if (a.is_array) oss << "[]";
            if (a.optional) oss << "]";
        } else {
            oss << aname;
        }
    }
    oss << ")";
    return oss.str();
}

std::string format_ec_sub_decl(const EcSubroutine& sub) {
    std::ostringstream oss;
    oss << ".子程序 " << sub.name << ", "
        << (sub.return_type == "无返回值" ? "" : sub.return_type) << ", "
        << (sub.is_public ? "公开" : "");
    if (!sub.remark.empty()) oss << ", " << sub.remark;
    for (const auto& a : sub.args) {
        oss << "\n.参数 " << a.name << ", " << a.type_name;
        std::string flags;
        if (a.by_ref)   flags += "参考 ";
        if (a.optional) flags += "可空 ";
        if (a.is_array) flags += "数组 ";
        while (!flags.empty() && flags.back() == ' ') flags.pop_back();
        if (!flags.empty() || !a.remark.empty()) {
            oss << ", " << flags;
            if (!a.remark.empty()) oss << ", " << a.remark;
        }
    }
    return oss.str();
}

std::string format_ec_dll_decl(const EcConstantItem& it) {
    std::ostringstream oss;
    oss << ".DLL命令 " << it.name << ", "
        << (it.type_label == "无返回值" ? "" : it.type_label) << ", "
        << "\"" << it.dll_library << "\", \"" << it.dll_api << "\", "
        << (it.is_public ? "公开" : "");
    if (!it.remark.empty()) oss << ", " << it.remark;
    for (const auto& a : it.dll_args) {
        oss << "\n    .参数 " << a.name << ", " << a.type_name;
        std::string flags;
        if (a.by_ref)   flags += "传址 ";
        if (a.is_array) flags += "数组 ";
        while (!flags.empty() && flags.back() == ' ') flags.pop_back();
        if (!flags.empty() || !a.remark.empty()) {
            oss << ", " << flags;
            if (!a.remark.empty()) oss << ", " << a.remark;
        }
    }
    return oss.str();
}

// LibViewApp Core Methods

const TreeNode* LibViewApp::find_selected_node() const noexcept {
    for (const auto& n : tree_nodes) {
        if (n.key == selected_key) return &n;
    }
    return tree_nodes.empty() ? nullptr : &tree_nodes.front();
}

int32_t LibViewApp::find_tree_row_by_key(std::string_view key) const noexcept {
    for (int32_t i = 0; i < static_cast<int32_t>(tree_nodes.size()); ++i) {
        if (tree_nodes[static_cast<size_t>(i)].key == key) return i;
    }
    return -1;
}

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

void LibViewApp::refresh_installed_catalog() {
    libs_root = discover_libs_root(exe_dir);
    installed = scan_installed_libraries(libs_root);
    rebuild_drawer_filter();
}

void LibViewApp::rebuild_drawer_filter() {
    filtered_drawer.clear();
    const std::string q = to_lower_ascii(drawer_query);
    for (int32_t i = 0; i < static_cast<int32_t>(installed.size()); ++i) {
        const auto& e = installed[static_cast<size_t>(i)];
        if (drawer_filter_mode == 1 && !(e.has_linux || e.has_android)) continue;
        if (drawer_filter_mode == 2 && !(e.has_ide_contributes || e.has_attr_schemas)) continue;
        if (!q.empty()) {
            if (!contains_ci(e.stem, q) && !contains_ci(e.display_name, q) && !contains_ci(e.guid, q)) {
                continue;
            }
        }
        filtered_drawer.push_back(i);
    }
    const float total_h = static_cast<float>(filtered_drawer.size()) * kDrawerRowH + 10.0f;
    drawer_max_scroll = std::max(0.0f, total_h - std::max(1.0f, drawer_list_rect.h));
    if (drawer_scroll.target > drawer_max_scroll) {
        alg_spring_set_target(&drawer_scroll, drawer_max_scroll);
    }
}

void LibViewApp::build_document_indices() {
    cmd_categories.clear();
    cmd_cat_items.clear();
    ec_assemblies.clear();
    ec_dll_groups.clear();

    if (doc_mode == DocMode::SupportLib && has_lib) {
        std::unordered_map<std::string, int32_t> cat_map;
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.commands.size()); ++i) {
            const auto& c = lib.meta.commands[static_cast<size_t>(i)];
            std::string cname;
            if (c.category > 0 && static_cast<size_t>(c.category) <= lib.meta.categories.size()) {
                cname = clean_category_name(lib.meta.categories[static_cast<size_t>(c.category - 1)]);
            }
            if (cname.empty()) {
                cname = (c.category == -1) ? "类型成员方法" : "其他命令";
            }
            auto it = cat_map.find(cname);
            int32_t ci = 0;
            if (it == cat_map.end()) {
                ci = static_cast<int32_t>(cmd_categories.size());
                cat_map.emplace(cname, ci);
                cmd_categories.push_back(cname);
                cmd_cat_items.emplace_back();
            } else {
                ci = it->second;
            }
            cmd_cat_items[static_cast<size_t>(ci)].push_back(i);
        }
    } else if (doc_mode == DocMode::EcModule && has_ec) {
        std::unordered_map<std::string, int32_t> asm_map;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.subroutines.size()); ++i) {
            const auto& s = ec_mod.subroutines[static_cast<size_t>(i)];
            if (s.is_class_method) continue;
            const std::string aname = s.assembly_name.empty() ? "全局子程序" : s.assembly_name;
            auto it = asm_map.find(aname);
            int32_t ai = 0;
            if (it == asm_map.end()) {
                ai = static_cast<int32_t>(ec_assemblies.size());
                asm_map.emplace(aname, ai);
                ec_assemblies.push_back(EcAssemblyGroup{aname, {}});
            } else {
                ai = it->second;
            }
            ec_assemblies[static_cast<size_t>(ai)].sub_indices.push_back(i);
        }

        // Group .ec DLL commands by normalized DLL/SO library filename
        std::unordered_map<std::string, int32_t> dll_map;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.consts_and_dlls.size()); ++i) {
            const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(i)];
            if (it.kind != EcConstantItem::Kind::DllCommand) continue;
            std::string raw = it.dll_library.empty() ? "(未指定库文件)" : it.dll_library;
            std::string key = to_lower_ascii(raw);
            auto dit = dll_map.find(key);
            int32_t gi = 0;
            if (dit == dll_map.end()) {
                gi = static_cast<int32_t>(ec_dll_groups.size());
                dll_map.emplace(key, gi);
                const bool is_so = (key.find(".so") != std::string::npos);
                ec_dll_groups.push_back(EcDllGroupEntry{raw, {}, is_so});
            } else {
                gi = dit->second;
            }
            ec_dll_groups[static_cast<size_t>(gi)].item_indices.push_back(i);
        }
        std::sort(ec_dll_groups.begin(), ec_dll_groups.end(),
                  [](const EcDllGroupEntry& a, const EcDllGroupEntry& b) {
                      if (a.item_indices.size() != b.item_indices.size()) {
                          return a.item_indices.size() > b.item_indices.size();
                      }
                      return to_lower_ascii(a.dll_name) < to_lower_ascii(b.dll_name);
                  });
    }
}

void LibViewApp::rebuild_tree() {
    tree_nodes.clear();
    tree_match_leaves = 0;
    const std::string q = to_lower_ascii(tree_query);
    const bool searching = !q.empty();

    auto is_exp = [&](const std::string& key) -> bool {
        return searching || expanded_keys.count(key) > 0;
    };

    auto sync_chevron = [&](const std::string& key, bool exp) {
        auto it = chevron_springs.find(key);
        if (it == chevron_springs.end()) {
            alg_spring sp{};
            alg_spring_init(&sp, exp ? 1.0f : 0.0f, 0.30f, 0.78f);
            chevron_springs.emplace(key, sp);
        } else {
            alg_spring_set_target(&it->second, exp ? 1.0f : 0.0f);
        }
    };

    if (doc_mode == DocMode::SupportLib && has_lib) {
        // 1. 支持库信息
        tree_nodes.push_back(TreeNode{
            "lib:info", "", TreeNodeKind::LibInfo, "支持库信息", "", 0, -1, -1, false, false, 0
        });

        // 2. 支持库命令 (grouped by category)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_cats;
        int32_t total_matched_cmds = 0;
        for (int32_t ci = 0; ci < static_cast<int32_t>(cmd_categories.size()); ++ci) {
            std::vector<int32_t> hits;
            const bool cat_hit = searching && contains_ci(cmd_categories[static_cast<size_t>(ci)], q);
            for (int32_t idx : cmd_cat_items[static_cast<size_t>(ci)]) {
                const auto& c = lib.meta.commands[static_cast<size_t>(idx)];
                if (!searching || cat_hit || contains_ci(c.name, q) ||
                    contains_ci(c.english, q) || contains_ci(c.symbol, q) ||
                    contains_ci(c.explain, q)) {
                    hits.push_back(idx);
                }
            }
            if (!hits.empty()) {
                total_matched_cmds += static_cast<int32_t>(hits.size());
                matched_cats.emplace_back(ci, std::move(hits));
            }
        }
        if (!searching || total_matched_cmds > 0) {
            const bool exp_root = is_exp("lib:cmds") && !matched_cats.empty();
            sync_chevron("lib:cmds", exp_root);
            tree_nodes.push_back(TreeNode{
                "lib:cmds", "", TreeNodeKind::LibCmdGroup, "支持库命令",
                std::to_string(total_matched_cmds), 0, -1, -1, !matched_cats.empty(), exp_root, 0
            });
            if (exp_root) {
                for (const auto& [ci, items] : matched_cats) {
                    const std::string ckey = "lib:cat:" + std::to_string(ci);
                    const bool exp_cat = is_exp(ckey);
                    sync_chevron(ckey, exp_cat);
                    tree_nodes.push_back(TreeNode{
                        ckey, "lib:cmds", TreeNodeKind::LibCmdCategory,
                        cmd_categories[static_cast<size_t>(ci)],
                        std::to_string(items.size()), 1, ci, -1, true, exp_cat, 2
                    });
                    if (exp_cat) {
                        for (int32_t idx : items) {
                            const auto& c = lib.meta.commands[static_cast<size_t>(idx)];
                            const std::string ret_s = decode_data_type_name(c.return_type, &lib.meta);
                            tree_nodes.push_back(TreeNode{
                                "lib:cmd:" + std::to_string(idx), ckey, TreeNodeKind::LibCmdItem,
                                c.name, ret_s == "无返回值" ? "" : ret_s,
                                2, idx, -1, false, false, 0
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 3. 数据类型与组件
        std::vector<int32_t> matched_types;
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.types.size()); ++i) {
            const auto& t = lib.meta.types[static_cast<size_t>(i)];
            bool hit = !searching || contains_ci(t.name, q) || contains_ci(t.english, q) ||
                       contains_ci(t.explain, q);
            if (!hit && searching) {
                for (const auto& pr : t.properties) {
                    if (contains_ci(pr.name, q)) { hit = true; break; }
                }
            }
            if (!hit && searching) {
                for (const auto& ev : t.events) {
                    if (contains_ci(ev.name, q)) { hit = true; break; }
                }
            }
            if (hit) matched_types.push_back(i);
        }
        if (!searching || !matched_types.empty()) {
            const bool exp_t = is_exp("lib:types") && !matched_types.empty();
            sync_chevron("lib:types", exp_t);
            tree_nodes.push_back(TreeNode{
                "lib:types", "", TreeNodeKind::LibTypeGroup, "数据类型与组件",
                std::to_string(matched_types.size()), 0, -1, -1, !matched_types.empty(), exp_t, 4
            });
            if (exp_t) {
                for (int32_t ti : matched_types) {
                    const auto& t = lib.meta.types[static_cast<size_t>(ti)];
                    const std::string tkey = "lib:type:" + std::to_string(ti);
                    const bool has_methods = !t.method_cmd_ids.empty();
                    const bool exp_methods = has_methods && expanded_keys.count(tkey) > 0;
                    if (has_methods) sync_chevron(tkey, exp_methods);
                    const bool is_unit = (t.state & edk::abi::Raw(edk::abi::DataTypeState::WindowUnit)) != 0 ||
                                         (t.state & edk::abi::Raw(edk::abi::DataTypeState::UniversalUnit)) != 0;
                    const bool is_enum = (t.state & edk::abi::Raw(edk::abi::DataTypeState::Enum)) != 0;
                    const std::string badge = is_unit ? "组件" : (is_enum ? "枚举" : (has_methods ? std::to_string(t.method_cmd_ids.size()) : ""));
                    tree_nodes.push_back(TreeNode{
                        tkey, "lib:types", TreeNodeKind::LibTypeItem,
                        t.name, badge, 1, ti, -1, has_methods, exp_methods, 4
                    });
                    ++tree_match_leaves;
                    if (exp_methods) {
                        for (int32_t cid : t.method_cmd_ids) {
                            if (cid < 0 || static_cast<size_t>(cid) >= lib.meta.commands.size()) continue;
                            const auto& mc = lib.meta.commands[static_cast<size_t>(cid)];
                            tree_nodes.push_back(TreeNode{
                                "lib:cmd:" + std::to_string(cid), tkey, TreeNodeKind::LibCmdItem,
                                mc.name, "", 2, cid, -1, false, false, 2
                            });
                        }
                    }
                }
            }
        }

        // 4. 支持库常量
        std::vector<int32_t> matched_consts;
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.constants.size()); ++i) {
            const auto& k = lib.meta.constants[static_cast<size_t>(i)];
            if (!searching || contains_ci(k.name, q) || contains_ci(k.english, q) ||
                contains_ci(k.explain, q) || contains_ci(k.text_value, q)) {
                matched_consts.push_back(i);
            }
        }
        if ((!searching && !lib.meta.constants.empty()) || !matched_consts.empty()) {
            const bool exp_c = is_exp("lib:consts") && !matched_consts.empty();
            sync_chevron("lib:consts", exp_c);
            tree_nodes.push_back(TreeNode{
                "lib:consts", "", TreeNodeKind::LibConstGroup, "支持库常量",
                std::to_string(matched_consts.size()), 0, -1, -1, !matched_consts.empty(), exp_c, 3
            });
            if (exp_c) {
                for (int32_t ci : matched_consts) {
                    const auto& k = lib.meta.constants[static_cast<size_t>(ci)];
                    tree_nodes.push_back(TreeNode{
                        "lib:const:" + std::to_string(ci), "lib:consts", TreeNodeKind::LibConstItem,
                        k.name, "", 1, ci, -1, false, false, 3
                    });
                    ++tree_match_leaves;
                }
            }
        }

        // 5. 依赖与导入表 (PE/ELF DLL & SO imports + exports + declared depend_files)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_bins;
        for (int32_t bi = 0; bi < static_cast<int32_t>(lib.binary_deps.size()); ++bi) {
            const auto& b = lib.binary_deps[static_cast<size_t>(bi)];
            const bool bin_hit = !searching || contains_ci(b.target_label, q) || contains_ci(b.filename, q);
            std::vector<int32_t> ihits;
            for (int32_t ii = 0; ii < static_cast<int32_t>(b.imports.size()); ++ii) {
                const auto& il = b.imports[static_cast<size_t>(ii)];
                bool hit = bin_hit || contains_ci(il.name, q);
                if (!hit && searching) {
                    for (const auto& fn : il.functions) {
                        if (contains_ci(fn.name, q)) { hit = true; break; }
                    }
                }
                if (hit) ihits.push_back(ii);
            }
            if (bin_hit || !ihits.empty()) {
                matched_bins.emplace_back(bi, std::move(ihits));
            }
        }
        const bool has_any_deps = !lib.binary_deps.empty() || !lib.meta.depend_files.empty() ||
                                  !lib.meta.static_link.dependent_libs.empty();
        if ((!searching && has_any_deps) || (searching && !matched_bins.empty())) {
            const bool exp_d = is_exp("lib:deps") && !matched_bins.empty();
            sync_chevron("lib:deps", exp_d);
            tree_nodes.push_back(TreeNode{
                "lib:deps", "", TreeNodeKind::LibDepsGroup, "依赖与导入表",
                !lib.binary_deps.empty() ? std::to_string(lib.binary_deps.size()) : "",
                0, -1, -1, !matched_bins.empty(), exp_d, 5
            });
            if (exp_d) {
                for (const auto& [bi, ihits] : matched_bins) {
                    const auto& b = lib.binary_deps[static_cast<size_t>(bi)];
                    const std::string bkey = "lib:bin:" + std::to_string(bi);
                    const bool exp_b = is_exp(bkey) && (!ihits.empty() || !b.exports.empty());
                    sync_chevron(bkey, exp_b);
                    tree_nodes.push_back(TreeNode{
                        bkey, "lib:deps", TreeNodeKind::LibBinaryBranch,
                        b.target_label, std::to_string(b.imports.size()),
                        1, bi, -1, (!ihits.empty() || !b.exports.empty()), exp_b, 2
                    });
                    if (exp_b) {
                        for (int32_t ii : ihits) {
                            const auto& il = b.imports[static_cast<size_t>(ii)];
                            tree_nodes.push_back(TreeNode{
                                "lib:binimp:" + std::to_string(bi) + ":" + std::to_string(ii),
                                bkey, TreeNodeKind::LibBinaryImportLib,
                                il.name, il.functions.empty() ? "SO" : std::to_string(il.functions.size()),
                                2, bi, ii, false, false, 5
                            });
                            ++tree_match_leaves;
                        }
                        if (!b.exports.empty() && !searching) {
                            tree_nodes.push_back(TreeNode{
                                "lib:binexp:" + std::to_string(bi), bkey, TreeNodeKind::LibBinaryExports,
                                "导出符号表", std::to_string(b.exports.size()),
                                2, bi, -1, false, false, 1
                            });
                        }
                    }
                }
            }
        }

        // 6. 扩展与元数据 JSON
        if (!searching) {
            const int32_t ext_n = static_cast<int32_t>(
                lib.meta.ide_contributes.insert_items.size() +
                lib.meta.ide_contributes.tools.size() +
                lib.meta.ide_contributes.custom_editors.size() +
                lib.meta.attr_schemas.size());
            tree_nodes.push_back(TreeNode{
                "lib:ext", "", TreeNodeKind::LibExtJson, "扩展与元数据 JSON",
                ext_n > 0 ? std::to_string(ext_n) : "", 0, -1, -1, false, false, 1
            });
        }
    } else if (doc_mode == DocMode::EcModule && has_ec) {
        // 1. 模块信息
        tree_nodes.push_back(TreeNode{
            "ec:info", "", TreeNodeKind::EcInfo, "模块信息", "", 0, -1, -1, false, false, 1
        });

        // 2. 依赖项总览 (支持库 + 外部 DLL/SO + 嵌套模块)
        if (!searching) {
            const int32_t dep_cnt = static_cast<int32_t>(ec_mod.required_libs.size() + ec_dll_groups.size());
            tree_nodes.push_back(TreeNode{
                "ec:deps", "", TreeNodeKind::EcDepsOverview, "依赖项总览",
                dep_cnt > 0 ? std::to_string(dep_cnt) : "", 0, -1, -1, false, false, 2
            });
        }

        // 3. 类模块
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_classes;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
            const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(i)];
            if (tc.kind != EcTypeOrClass::Kind::Class) continue;
            if (ec_public_only && !tc.is_public) continue;
            const bool class_hit = !searching || contains_ci(tc.name, q) || contains_ci(tc.remark, q);
            std::vector<int32_t> mhits;
            for (int32_t sid : tc.method_indices) {
                if (sid < 0 || static_cast<size_t>(sid) >= ec_mod.subroutines.size()) continue;
                const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                if (ec_public_only && !sub.is_public) continue;
                if (!searching || class_hit || contains_ci(sub.name, q) || contains_ci(sub.remark, q)) {
                    mhits.push_back(sid);
                }
            }
            if (class_hit || !mhits.empty()) {
                matched_classes.emplace_back(i, std::move(mhits));
            }
        }
        if (!matched_classes.empty()) {
            const bool exp_cls = is_exp("ec:classes");
            sync_chevron("ec:classes", exp_cls);
            tree_nodes.push_back(TreeNode{
                "ec:classes", "", TreeNodeKind::EcClassGroup, "类模块",
                std::to_string(matched_classes.size()), 0, -1, -1, true, exp_cls, 4
            });
            if (exp_cls) {
                for (const auto& [ti, mhits] : matched_classes) {
                    const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                    const std::string tkey = "ec:type:" + std::to_string(ti);
                    const bool has_m = !mhits.empty();
                    const bool exp_m = has_m && (searching ? (!contains_ci(tc.name, q) && !mhits.empty()) : expanded_keys.count(tkey) > 0);
                    if (has_m) sync_chevron(tkey, exp_m);
                    tree_nodes.push_back(TreeNode{
                        tkey, "ec:classes", TreeNodeKind::EcTypeItem,
                        tc.name, has_m ? std::to_string(mhits.size()) : "",
                        1, ti, -1, has_m, exp_m, 4
                    });
                    ++tree_match_leaves;
                    if (exp_m) {
                        for (int32_t sid : mhits) {
                            const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                            tree_nodes.push_back(TreeNode{
                                "ec:sub:" + std::to_string(sid), tkey, TreeNodeKind::EcSubItem,
                                sub.name, sub.return_type == "无返回值" ? "" : sub.return_type,
                                2, sid, -1, false, false, 1
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 4. 公开子程序 (grouped by assembly_name)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_asms;
        int32_t total_subs = 0;
        for (int32_t ai = 0; ai < static_cast<int32_t>(ec_assemblies.size()); ++ai) {
            const auto& ag = ec_assemblies[static_cast<size_t>(ai)];
            const bool asm_hit = searching && contains_ci(ag.name, q);
            std::vector<int32_t> hits;
            for (int32_t sid : ag.sub_indices) {
                const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                if (ec_public_only && !sub.is_public) continue;
                if (!searching || asm_hit || contains_ci(sub.name, q) ||
                    contains_ci(sub.remark, q) || contains_ci(sub.signature, q)) {
                    hits.push_back(sid);
                }
            }
            if (!hits.empty()) {
                total_subs += static_cast<int32_t>(hits.size());
                matched_asms.emplace_back(ai, std::move(hits));
            }
        }
        if (!searching || total_subs > 0) {
            const bool exp_s = is_exp("ec:subs") && !matched_asms.empty();
            sync_chevron("ec:subs", exp_s);
            tree_nodes.push_back(TreeNode{
                "ec:subs", "", TreeNodeKind::EcSubGroup,
                ec_public_only ? "公开子程序" : "全部子程序",
                std::to_string(total_subs), 0, -1, -1, !matched_asms.empty(), exp_s, 1
            });
            if (exp_s) {
                for (const auto& [ai, hits] : matched_asms) {
                    const std::string akey = "ec:asm:" + std::to_string(ai);
                    const bool exp_a = is_exp(akey);
                    sync_chevron(akey, exp_a);
                    tree_nodes.push_back(TreeNode{
                        akey, "ec:subs", TreeNodeKind::EcAssemblyBranch,
                        ec_assemblies[static_cast<size_t>(ai)].name,
                        std::to_string(hits.size()), 1, ai, -1, true, exp_a, 2
                    });
                    if (exp_a) {
                        for (int32_t sid : hits) {
                            const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                            tree_nodes.push_back(TreeNode{
                                "ec:sub:" + std::to_string(sid), akey, TreeNodeKind::EcSubItem,
                                sub.name, sub.return_type == "无返回值" ? "" : sub.return_type,
                                2, sid, -1, false, false, 1
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 5. 自定义数据类型与窗口
        std::vector<int32_t> matched_dts;
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
            const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(i)];
            if (tc.kind == EcTypeOrClass::Kind::Class) continue;
            if (ec_public_only && tc.kind == EcTypeOrClass::Kind::DataType && !tc.is_public) continue;
            if (!searching || contains_ci(tc.name, q) || contains_ci(tc.remark, q)) {
                matched_dts.push_back(i);
            }
        }
        if (!matched_dts.empty()) {
            const bool exp_dt = is_exp("ec:datatypes");
            sync_chevron("ec:datatypes", exp_dt);
            tree_nodes.push_back(TreeNode{
                "ec:datatypes", "", TreeNodeKind::EcDatatypeGroup, "自定义数据类型",
                std::to_string(matched_dts.size()), 0, -1, -1, true, exp_dt, 2
            });
            if (exp_dt) {
                for (int32_t ti : matched_dts) {
                    const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                    tree_nodes.push_back(TreeNode{
                        "ec:type:" + std::to_string(ti), "ec:datatypes", TreeNodeKind::EcTypeItem,
                        tc.name, tc.kind == EcTypeOrClass::Kind::Form ? "窗口" : std::to_string(tc.members.size()),
                        1, ti, -1, false, false, 2
                    });
                    ++tree_match_leaves;
                }
            }
        }

        // 6. 导入 DLL 与函数 (grouped by DLL library filename!)
        std::vector<std::pair<int32_t, std::vector<int32_t>>> matched_dlls;
        int32_t total_dll_fns = 0;
        for (int32_t gi = 0; gi < static_cast<int32_t>(ec_dll_groups.size()); ++gi) {
            const auto& dg = ec_dll_groups[static_cast<size_t>(gi)];
            const bool lib_hit = searching && contains_ci(dg.dll_name, q);
            std::vector<int32_t> hits;
            for (int32_t idx : dg.item_indices) {
                const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
                if (ec_public_only && !it.is_public) continue;
                if (!searching || lib_hit || contains_ci(it.name, q) || contains_ci(it.dll_api, q) ||
                    contains_ci(it.remark, q)) {
                    hits.push_back(idx);
                }
            }
            if (!hits.empty()) {
                total_dll_fns += static_cast<int32_t>(hits.size());
                matched_dlls.emplace_back(gi, std::move(hits));
            }
        }
        if (!matched_dlls.empty()) {
            const bool exp_d = is_exp("ec:dlls");
            sync_chevron("ec:dlls", exp_d);
            tree_nodes.push_back(TreeNode{
                "ec:dlls", "", TreeNodeKind::EcDllGroup, "导入 DLL 与函数",
                std::to_string(total_dll_fns), 0, -1, -1, true, exp_d, 5
            });
            if (exp_d) {
                for (const auto& [gi, hits] : matched_dlls) {
                    const std::string dkey = "ec:dll:" + std::to_string(gi);
                    const bool exp_g = is_exp(dkey);
                    sync_chevron(dkey, exp_g);
                    tree_nodes.push_back(TreeNode{
                        dkey, "ec:dlls", TreeNodeKind::EcDllLibBranch,
                        ec_dll_groups[static_cast<size_t>(gi)].dll_name,
                        std::to_string(hits.size()), 1, gi, -1, true, exp_g, 5
                    });
                    if (exp_g) {
                        for (int32_t idx : hits) {
                            const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
                            tree_nodes.push_back(TreeNode{
                                "ec:const:" + std::to_string(idx), dkey, TreeNodeKind::EcConstItem,
                                it.name, it.dll_api, 2, idx, -1, false, false, 5
                            });
                            ++tree_match_leaves;
                        }
                    }
                }
            }
        }

        // 7-9. 常量 / 全局变量 / 资源
        auto add_const_group = [&](const char* key, TreeNodeKind gkind, const char* title,
                                   uint8_t accent, auto pred) {
            std::vector<int32_t> hits;
            for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.consts_and_dlls.size()); ++i) {
                const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(i)];
                if (!pred(it)) continue;
                if (ec_public_only && !it.is_public &&
                    it.kind != EcConstantItem::Kind::Picture && it.kind != EcConstantItem::Kind::Sound) {
                    continue;
                }
                if (!searching || contains_ci(it.name, q) || contains_ci(it.value_or_sig, q) ||
                    contains_ci(it.remark, q)) {
                    hits.push_back(i);
                }
            }
            if (hits.empty()) return;
            const bool exp = is_exp(key);
            sync_chevron(key, exp);
            tree_nodes.push_back(TreeNode{
                key, "", gkind, title, std::to_string(hits.size()), 0, -1, -1, true, exp, accent
            });
            if (exp) {
                for (int32_t idx : hits) {
                    const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
                    tree_nodes.push_back(TreeNode{
                        "ec:const:" + std::to_string(idx), key, TreeNodeKind::EcConstItem,
                        it.name, it.type_label, 1, idx, -1, false, false, accent
                    });
                    ++tree_match_leaves;
                }
            }
        };

        add_const_group("ec:consts", TreeNodeKind::EcConstGroup, "常量", 3,
                        [](const EcConstantItem& it) { return it.kind == EcConstantItem::Kind::Constant; });
        add_const_group("ec:globals", TreeNodeKind::EcGlobalGroup, "全局变量", 0,
                        [](const EcConstantItem& it) { return it.kind == EcConstantItem::Kind::Global; });
        add_const_group("ec:res", TreeNodeKind::EcResourceGroup, "图片与声音资源", 4,
                        [](const EcConstantItem& it) {
                            return it.kind == EcConstantItem::Kind::Picture || it.kind == EcConstantItem::Kind::Sound;
                        });

        // 10. 归档段与 JSON
        if (!searching) {
            tree_nodes.push_back(TreeNode{
                "ec:sections", "", TreeNodeKind::EcSectionsJson, "归档段与 JSON",
                std::to_string(ec_mod.sections.size()), 0, -1, -1, false, false, 0
            });
        }
    } else if (doc_mode == DocMode::BinaryFile && has_bin) {
        tree_nodes.push_back(TreeNode{
            "bin:info", "", TreeNodeKind::BinOverview, "二进制信息与依赖", "", 0, -1, -1, false, false, 2
        });
        for (int32_t i = 0; i < static_cast<int32_t>(bin_file.imports.size()); ++i) {
            const auto& il = bin_file.imports[static_cast<size_t>(i)];
            bool hit = !searching || contains_ci(il.name, q);
            if (!hit && searching) {
                for (const auto& fn : il.functions) {
                    if (contains_ci(fn.name, q)) { hit = true; break; }
                }
            }
            if (!hit) continue;
            tree_nodes.push_back(TreeNode{
                "bin:imp:" + std::to_string(i), "bin:info", TreeNodeKind::BinImportLib,
                il.name, il.functions.empty() ? "SO" : std::to_string(il.functions.size()),
                0, i, -1, false, false, 5
            });
            ++tree_match_leaves;
        }
        if (!bin_file.exports.empty() && !searching) {
            tree_nodes.push_back(TreeNode{
                "bin:exports", "", TreeNodeKind::BinExports, "导出符号表",
                std::to_string(bin_file.exports.size()), 0, -1, -1, false, false, 1
            });
        }
    }

    const float total_h = static_cast<float>(tree_nodes.size()) * kTreeRowH + 12.0f;
    tree_max_scroll = std::max(0.0f, total_h - std::max(1.0f, tree_list_rect.h));
    if (tree_scroll.target > tree_max_scroll) {
        alg_spring_set_target(&tree_scroll, tree_max_scroll);
    }

    const int32_t sel_row = find_tree_row_by_key(selected_key);
    if (sel_row >= 0) {
        const float ty = static_cast<float>(sel_row) * kTreeRowH;
        if (!tree_sel_initialized) {
            alg_spring_snap(&tree_sel_y, ty);
            tree_sel_initialized = true;
        } else {
            alg_spring_set_target(&tree_sel_y, ty);
        }
    }
}

void LibViewApp::scroll_tree_row_into_view(int32_t row) {
    if (row < 0 || tree_list_rect.h <= 10.0f) return;
    const float row_top = static_cast<float>(row) * kTreeRowH;
    const float row_bot = row_top + kTreeRowH;
    const float cur = tree_scroll.target;
    if (row_top < cur + 6.0f) {
        alg_spring_set_target(&tree_scroll, clampf(row_top - 6.0f, 0.0f, tree_max_scroll));
        wake_animation();
    } else if (row_bot > cur + tree_list_rect.h - 8.0f) {
        alg_spring_set_target(&tree_scroll, clampf(row_bot - tree_list_rect.h + 8.0f, 0.0f, tree_max_scroll));
        wake_animation();
    }
}

void LibViewApp::select_tree_key(const std::string& key, bool push_history, bool ensure_visible) {
    if (key.empty()) return;
    if (push_history && !selected_key.empty() && selected_key != key) {
        nav_history.push_back(selected_key);
        if (nav_history.size() > 32) nav_history.erase(nav_history.begin());
    }

    if (ensure_visible && find_tree_row_by_key(key) < 0) {
        if (key.rfind("lib:cmd:", 0) == 0) {
            expanded_keys.insert("lib:cmds");
            const int32_t cid = std::atoi(key.c_str() + 8);
            for (int32_t ci = 0; ci < static_cast<int32_t>(cmd_cat_items.size()); ++ci) {
                const auto& v = cmd_cat_items[static_cast<size_t>(ci)];
                if (std::find(v.begin(), v.end(), cid) != v.end()) {
                    expanded_keys.insert("lib:cat:" + std::to_string(ci));
                    break;
                }
            }
            rebuild_tree();
        } else if (key.rfind("lib:cat:", 0) == 0) {
            expanded_keys.insert("lib:cmds");
            rebuild_tree();
        } else if (key.rfind("lib:type:", 0) == 0) {
            expanded_keys.insert("lib:types");
            rebuild_tree();
        } else if (key.rfind("lib:const:", 0) == 0) {
            expanded_keys.insert("lib:consts");
            rebuild_tree();
        } else if (key.rfind("lib:bin:", 0) == 0) {
            expanded_keys.insert("lib:deps");
            rebuild_tree();
        } else if (key.rfind("lib:binimp:", 0) == 0 || key.rfind("lib:binexp:", 0) == 0) {
            expanded_keys.insert("lib:deps");
            const int32_t bi = std::atoi(key.c_str() + 11);
            expanded_keys.insert("lib:bin:" + std::to_string(bi));
            rebuild_tree();
        } else if (key.rfind("ec:sub:", 0) == 0) {
            const int32_t sid = std::atoi(key.c_str() + 7);
            if (sid >= 0 && static_cast<size_t>(sid) < ec_mod.subroutines.size()) {
                const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
                if (!sub.is_public && ec_public_only) ec_public_only = false;
                if (sub.is_class_method) {
                    expanded_keys.insert("ec:classes");
                    for (int32_t ti = 0; ti < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++ti) {
                        const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                        if (std::find(tc.method_indices.begin(), tc.method_indices.end(), sid) != tc.method_indices.end()) {
                            expanded_keys.insert("ec:type:" + std::to_string(ti));
                            break;
                        }
                    }
                } else {
                    expanded_keys.insert("ec:subs");
                    for (int32_t ai = 0; ai < static_cast<int32_t>(ec_assemblies.size()); ++ai) {
                        const auto& v = ec_assemblies[static_cast<size_t>(ai)].sub_indices;
                        if (std::find(v.begin(), v.end(), sid) != v.end()) {
                            expanded_keys.insert("ec:asm:" + std::to_string(ai));
                            break;
                        }
                    }
                }
            }
            rebuild_tree();
        } else if (key.rfind("ec:asm:", 0) == 0) {
            expanded_keys.insert("ec:subs");
            rebuild_tree();
        } else if (key.rfind("ec:dll:", 0) == 0) {
            expanded_keys.insert("ec:dlls");
            rebuild_tree();
        } else if (key.rfind("ec:type:", 0) == 0) {
            const int32_t ti = std::atoi(key.c_str() + 8);
            if (ti >= 0 && static_cast<size_t>(ti) < ec_mod.types_and_classes.size()) {
                const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
                if (!tc.is_public && ec_public_only) ec_public_only = false;
                expanded_keys.insert(tc.kind == EcTypeOrClass::Kind::Class ? "ec:classes" : "ec:datatypes");
            }
            rebuild_tree();
        } else if (key.rfind("ec:const:", 0) == 0) {
            const int32_t ci = std::atoi(key.c_str() + 9);
            if (ci >= 0 && static_cast<size_t>(ci) < ec_mod.consts_and_dlls.size()) {
                const auto& item = ec_mod.consts_and_dlls[static_cast<size_t>(ci)];
                if (!item.is_public && ec_public_only) ec_public_only = false;
                if (item.kind == EcConstantItem::Kind::Constant) expanded_keys.insert("ec:consts");
                else if (item.kind == EcConstantItem::Kind::Global) expanded_keys.insert("ec:globals");
                else if (item.kind == EcConstantItem::Kind::DllCommand) {
                    expanded_keys.insert("ec:dlls");
                    for (int32_t gi = 0; gi < static_cast<int32_t>(ec_dll_groups.size()); ++gi) {
                        const auto& v = ec_dll_groups[static_cast<size_t>(gi)].item_indices;
                        if (std::find(v.begin(), v.end(), ci) != v.end()) {
                            expanded_keys.insert("ec:dll:" + std::to_string(gi));
                            break;
                        }
                    }
                } else {
                    expanded_keys.insert("ec:res");
                }
            }
            rebuild_tree();
        }
    }

    selected_key = key;

    if (key.rfind("lib:type:", 0) == 0 && has_lib) {
        const int32_t ti = std::atoi(key.c_str() + 9);
        if (ti >= 0 && static_cast<size_t>(ti) < lib.meta.types.size()) {
            const auto& tm = lib.meta.types[static_cast<size_t>(ti)];
            if (!tm.properties.empty())          type_subtab = 0;
            else if (!tm.elements.empty())       type_subtab = 1;
            else if (!tm.events.empty())         type_subtab = 2;
            else if (!tm.method_cmd_ids.empty()) type_subtab = 3;
            else                                 type_subtab = 0;
        }
    } else if (key.rfind("ec:type:", 0) == 0 && has_ec) {
        const int32_t ti = std::atoi(key.c_str() + 8);
        if (ti >= 0 && static_cast<size_t>(ti) < ec_mod.types_and_classes.size()) {
            const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
            // For classes: subtab 0 = 类方法 (default), subtab 1 = 内部成员变量.
            ec_type_subtab = (tc.kind == EcTypeOrClass::Kind::Class && tc.method_indices.empty() && !tc.members.empty())
                                 ? 1 : 0;
        }
    }

    alg_spring_snap(&detail_scroll, 0.0f);
    trigger_view_entrance();
    if (key == "lib:info" || key == "ec:info" || key == "bin:info") {
        alg_spring_snap(&ring_anim, 0.0f);
        alg_spring_set_target(&ring_anim, 1.0f);
    }

    const int32_t row = find_tree_row_by_key(selected_key);
    if (row >= 0) {
        const float ty = static_cast<float>(row) * kTreeRowH;
        if (!tree_sel_initialized) {
            alg_spring_snap(&tree_sel_y, ty);
            tree_sel_initialized = true;
        } else {
            alg_spring_set_target(&tree_sel_y, ty);
        }
        if (ensure_visible) scroll_tree_row_into_view(row);
    }
    wake_animation();
}

void LibViewApp::toggle_tree_expand(const std::string& key) {
    if (expanded_keys.count(key) > 0) {
        expanded_keys.erase(key);
    } else {
        expanded_keys.insert(key);
    }
    alg_spring_snap(&tree_expand_anim, 0.0f);
    alg_spring_set_target(&tree_expand_anim, 1.0f);
    rebuild_tree();
    wake_animation();
}

void LibViewApp::expand_or_collapse_all(bool expand) {
    expanded_keys.clear();
    if (expand) {
        if (doc_mode == DocMode::SupportLib && has_lib) {
            expanded_keys.insert("lib:cmds");
            for (int32_t ci = 0; ci < static_cast<int32_t>(cmd_categories.size()); ++ci) {
                expanded_keys.insert("lib:cat:" + std::to_string(ci));
            }
            expanded_keys.insert("lib:types");
            expanded_keys.insert("lib:consts");
            expanded_keys.insert("lib:deps");
            for (int32_t bi = 0; bi < static_cast<int32_t>(lib.binary_deps.size()); ++bi) {
                expanded_keys.insert("lib:bin:" + std::to_string(bi));
            }
        } else if (doc_mode == DocMode::EcModule && has_ec) {
            expanded_keys.insert("ec:classes");
            expanded_keys.insert("ec:subs");
            for (int32_t ai = 0; ai < static_cast<int32_t>(ec_assemblies.size()); ++ai) {
                expanded_keys.insert("ec:asm:" + std::to_string(ai));
            }
            expanded_keys.insert("ec:datatypes");
            expanded_keys.insert("ec:dlls");
            for (int32_t gi = 0; gi < static_cast<int32_t>(ec_dll_groups.size()); ++gi) {
                expanded_keys.insert("ec:dll:" + std::to_string(gi));
            }
            expanded_keys.insert("ec:consts");
            expanded_keys.insert("ec:globals");
            expanded_keys.insert("ec:res");
        }
    }
    alg_spring_snap(&tree_expand_anim, 0.0f);
    alg_spring_set_target(&tree_expand_anim, 1.0f);
    rebuild_tree();
    wake_animation();
}

void LibViewApp::set_drawer_open(bool open) {
    drawer_open = open;
    alg_spring_set_target(&drawer_anim, open ? 1.0f : 0.0f);
    if (open) {
        rebuild_drawer_filter();
    } else if (drawer_search) {
        alg_widget_set_visible(drawer_search, 0);
    }
    wake_animation();
}

void LibViewApp::select_initial_tab_compat(int32_t tab_idx) {
    if (!has_document()) return;
    if (doc_mode == DocMode::SupportLib && has_lib) {
        if (tab_idx == 1 && !lib.meta.commands.empty()) {
            select_tree_key("lib:cmd:0", false, true);
        } else if (tab_idx == 2 && !lib.meta.types.empty()) {
            select_tree_key("lib:type:0", false, true);
        } else if (tab_idx == 3 && !lib.meta.constants.empty()) {
            select_tree_key("lib:const:0", false, true);
        } else if (tab_idx == 4) {
            select_tree_key("lib:ext", false, true);
        } else if (tab_idx == 5) {
            if (!lib.binary_deps.empty() && !lib.binary_deps[0].imports.empty()) {
                select_tree_key("lib:binimp:0:0", false, true);
            } else {
                select_tree_key("lib:deps", false, true);
            }
        } else {
            select_tree_key("lib:info", false, true);
        }
    } else if (doc_mode == DocMode::EcModule && has_ec) {
        if (tab_idx == 1) {
            int32_t pick = -1;
            for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.subroutines.size()); ++i) {
                if (ec_mod.subroutines[static_cast<size_t>(i)].is_public &&
                    !ec_mod.subroutines[static_cast<size_t>(i)].is_class_method) {
                    pick = i;
                    break;
                }
            }
            if (pick >= 0) select_tree_key("ec:sub:" + std::to_string(pick), false, true);
            else select_tree_key("ec:subs", false, true);
        } else if (tab_idx == 2) {
            int32_t pick = -1;
            for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
                if (ec_mod.types_and_classes[static_cast<size_t>(i)].kind == EcTypeOrClass::Kind::Class &&
                    ec_mod.types_and_classes[static_cast<size_t>(i)].is_public) {
                    pick = i;
                    break;
                }
            }
            if (pick >= 0) select_tree_key("ec:type:" + std::to_string(pick), false, true);
            else select_tree_key("ec:classes", false, true);
        } else if (tab_idx == 3) {
            select_tree_key(ec_dll_groups.empty() ? "ec:deps" : "ec:dll:0", false, true);
        } else if (tab_idx == 4) {
            select_tree_key("ec:sections", false, true);
        } else if (tab_idx == 5) {
            select_tree_key("ec:deps", false, true);
        } else {
            select_tree_key("ec:info", false, true);
        }
    } else if (doc_mode == DocMode::BinaryFile && has_bin) {
        if (tab_idx == 1 && !bin_file.imports.empty()) select_tree_key("bin:imp:0", false, true);
        else if (tab_idx == 2 && !bin_file.exports.empty()) select_tree_key("bin:exports", false, true);
        else select_tree_key("bin:info", false, true);
    }
}

bool LibViewApp::open_target(const std::filesystem::path& path, bool force_sandbox, bool show_toast_msg) {
    const std::string ext = edk::pkg::lower_ascii(edk::pkg::path_to_utf8(path.extension()));

    tree_query.clear();
    if (tree_search) alg_widget_set_text(tree_search, "");
    expanded_keys.clear();
    chevron_springs.clear();
    nav_history.clear();
    tree_sel_initialized = false;
    alg_spring_snap(&tree_scroll, 0.0f);
    alg_spring_snap(&detail_scroll, 0.0f);

    if (ext == ".dll" || ext == ".so") {
        BinaryDepsInfo binfo = inspect_binary_dependencies(path);
        if (!binfo.ok) {
            last_error = binfo.error;
            if (show_toast_msg) show_toast("解析二进制失败: " + binfo.error, 3);
            return false;
        }
        bin_file = std::move(binfo);
        has_bin = true;
        has_lib = false;
        has_ec = false;
        doc_mode = DocMode::BinaryFile;
        last_error.clear();
        build_document_indices();
        rebuild_tree();
        select_tree_key("bin:info", false, true);
        if (window) {
            set_native_window_title(window, bin_file.filename + " · EasyLibView");
            layout_chrome(alg_widget_get_bounds(canvas_w));
        }
        if (show_toast_msg) {
            show_toast("已分析二进制: " + bin_file.filename + " (" + std::to_string(bin_file.imports.size()) + " 个导入库)", 1);
        }
        return true;
    }

    if (ext == ".ec") {
        LoadedEcModule loaded_ec{};
        std::string err;
        if (!load_ec_module_file(path, libs_root, loaded_ec, err)) {
            last_error = err;
            if (show_toast_msg) show_toast("加载 .ec 模块失败: " + err, 3);
            return false;
        }
        ec_mod = std::move(loaded_ec);
        has_ec = true;
        has_lib = false;
        has_bin = false;
        doc_mode = DocMode::EcModule;
        last_error.clear();
        ec_public_only = true;
        build_document_indices();
        rebuild_tree();
        select_tree_key("ec:info", false, true);

        if (window) {
            const std::string title = (ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name) + " · EasyLibView";
            set_native_window_title(window, title);
            layout_chrome(alg_widget_get_bounds(canvas_w));
        }
        if (show_toast_msg) {
            const std::string title = ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name;
            show_toast("已打开模块: " + title + " (" + std::to_string(ec_mod.public_sub_count) + " 公开子程序)", 1);
        }
        return true;
    }

    LoadOptions lopts{};
    lopts.exe_dir = exe_dir;
    lopts.force_sandbox_probe = force_sandbox;

    LoadedLibrary loaded{};
    std::string err;
    if (!load_library_target(path, lopts, loaded, err)) {
        last_error = err;
        if (show_toast_msg) show_toast("加载失败: " + err, 3);
        return false;
    }

    lib = std::move(loaded);
    has_lib = true;
    has_ec = false;
    has_bin = false;
    doc_mode = DocMode::SupportLib;
    last_error.clear();
    build_document_indices();
    rebuild_tree();
    select_tree_key("lib:info", false, true);

    if (window) {
        const std::string title = (lib.meta.name.empty() ? lib.meta.file_stem : lib.meta.name) + " · EasyLibView";
        set_native_window_title(window, title);
        layout_chrome(alg_widget_get_bounds(canvas_w));
    }
    if (show_toast_msg) {
        const std::string title = lib.meta.name.empty() ? lib.meta.file_stem : lib.meta.name;
        const std::string msg = lib.sandbox_isolated
                                    ? ("沙盒探针已读取: " + title + " (" + std::to_string(lib.pe_bitness) + "-bit)")
                                    : ("已打开支持库: " + title);
        show_toast(msg, 1);
    }
    return true;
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

void LibViewApp::handle_key_down(uint32_t vk) {
    if (!has_document() || drawer_open || tree_nodes.empty()) return;
#ifdef _WIN32
    const int32_t cur = find_tree_row_by_key(selected_key);
    if (vk == VK_DOWN) {
        const int32_t next = (cur < 0) ? 0 : std::min(static_cast<int32_t>(tree_nodes.size()) - 1, cur + 1);
        select_tree_key(tree_nodes[static_cast<size_t>(next)].key, false, true);
    } else if (vk == VK_UP) {
        const int32_t prev = (cur <= 0) ? 0 : (cur - 1);
        select_tree_key(tree_nodes[static_cast<size_t>(prev)].key, false, true);
    } else if (vk == VK_RIGHT && cur >= 0) {
        const auto& n = tree_nodes[static_cast<size_t>(cur)];
        if (n.expandable && !n.expanded) toggle_tree_expand(n.key);
    } else if (vk == VK_LEFT && cur >= 0) {
        const auto& n = tree_nodes[static_cast<size_t>(cur)];
        if (n.expandable && n.expanded) {
            toggle_tree_expand(n.key);
        } else if (!n.parent_key.empty()) {
            select_tree_key(n.parent_key, false, true);
        }
    }
#else
    (void)vk;
#endif
}

void LibViewApp::handle_hit_click(const HitButton& hb) {
    if (hb.id >= HIT_DRAWER_FILTER_BASE && hb.id < HIT_DRAWER_FILTER_BASE + 3) {
        drawer_filter_mode = hb.id - HIT_DRAWER_FILTER_BASE;
        rebuild_drawer_filter();
        return;
    }
    if (hb.id >= HIT_METRIC_CARD_BASE && hb.id < HIT_METRIC_CARD_BASE + 4) {
        const int idx = hb.id - HIT_METRIC_CARD_BASE;
        if (doc_mode == DocMode::SupportLib) {
            const char* targets[4] = {"lib:cmds", "lib:types", "lib:consts", "lib:deps"};
            select_tree_key(targets[idx], true, true);
            expanded_keys.insert(targets[idx]);
            rebuild_tree();
        } else if (doc_mode == DocMode::EcModule) {
            const char* targets[4] = {"ec:subs", "ec:classes", "ec:dlls", "ec:deps"};
            select_tree_key(targets[idx], true, true);
            if (idx < 3) { expanded_keys.insert(targets[idx]); rebuild_tree(); }
        }
        return;
    }
    if (hb.id >= HIT_TYPE_SUBTAB_BASE && hb.id < HIT_TYPE_SUBTAB_BASE + 4) {
        type_subtab = hb.id - HIT_TYPE_SUBTAB_BASE;
        alg_spring_snap(&detail_scroll, 0.0f);
        trigger_view_entrance();
        return;
    }
    if (hb.id >= HIT_EC_TYPE_SUBTAB_BASE && hb.id < HIT_EC_TYPE_SUBTAB_BASE + 2) {
        ec_type_subtab = hb.id - HIT_EC_TYPE_SUBTAB_BASE;
        alg_spring_snap(&detail_scroll, 0.0f);
        trigger_view_entrance();
        return;
    }

    switch (hb.id) {
        case HIT_WIN_MIN:
            if (window) alg_window_minimize(window);
            break;
        case HIT_WIN_MAX:
            if (window) alg_window_toggle_maximize(window);
            break;
        case HIT_WIN_CLOSE:
            if (window) alg_window_request_close(window);
            break;

        case HIT_BTN_OPEN: {
            void* hwnd = window ? alg_window_native_handle(window) : nullptr;
            const auto chosen = show_open_library_dialog(hwnd);
            if (!chosen.empty()) {
                set_drawer_open(false);
                (void)open_target(chosen, /*force_sandbox=*/false, /*show_toast_msg=*/true);
            }
            break;
        }

        case HIT_BTN_DRAWER:
            set_drawer_open(!drawer_open);
            break;

        case HIT_DRAWER_CLOSE:
            set_drawer_open(false);
            break;

        case HIT_BTN_ASSOC: {
            std::string err;
            if (fne_associated) {
                if (unregister_viewer_associations(&err)) {
                    fne_associated = false;
                    alg_spring_set_target(&assoc_glow, 0.0f);
                    wake_animation();
                    show_toast("已解除 .fne / .fnl / .ec 文件关联", 0);
                } else {
                    show_toast("解除关联失败: " + err, 3);
                }
            } else {
                if (register_viewer_associations(&err)) {
                    fne_associated = true;
                    alg_spring_set_target(&assoc_glow, 1.0f);
                    wake_animation();
                    show_toast("已关联 .fne / .fnl / .ec，双击即可打开", 1);
                } else {
                    show_toast("关联失败: " + err, 3);
                }
            }
            break;
        }

        case HIT_BTN_EXPORT:
        case HIT_JSON_SAVE: {
            const bool is_ec = (doc_mode == DocMode::EcModule && has_ec);
            const std::string& payload = is_ec ? ec_mod.summary_json : lib.raw_json;
            if (!has_document() || payload.empty()) {
                show_toast("当前文档无 JSON 元数据可导出", 2);
                break;
            }
            void* hwnd = window ? alg_window_native_handle(window) : nullptr;
            const std::string def_name = is_ec
                                             ? ((ec_mod.file_stem.empty() ? "module" : ec_mod.file_stem) + ".ec.json")
                                             : ((lib.meta.file_stem.empty() ? "lib" : lib.meta.file_stem) + ".meta.json");
            const auto dest = show_save_json_dialog(hwnd, def_name);
            if (!dest.empty()) {
                if (write_text_file(dest, payload)) {
                    show_toast("已导出 JSON: " + edk::pkg::path_to_utf8(dest.filename()), 1);
                } else {
                    show_toast("写入文件失败", 3);
                }
            }
            break;
        }

        case HIT_JSON_COPY: {
            const bool is_ec = (doc_mode == DocMode::EcModule && has_ec);
            copy_to_clipboard(is_ec ? ec_mod.summary_json : lib.raw_json,
                              is_ec ? "已复制易模块摘要 JSON" : "已复制支持库 EDK v2 JSON");
            break;
        }

        case HIT_TREE_EXPAND_ALL:
            expand_or_collapse_all(true);
            break;

        case HIT_TREE_COLLAPSE_ALL:
            expand_or_collapse_all(false);
            break;

        case HIT_TREE_PUBLIC_TOGGLE:
            ec_public_only = !ec_public_only;
            rebuild_tree();
            show_toast(ec_public_only ? "已切换为仅显示公开项" : "已切换为显示全部项（含私有）", 0);
            break;

        case HIT_NAV_BACK:
            if (!nav_history.empty()) {
                const std::string prev = nav_history.back();
                nav_history.pop_back();
                select_tree_key(prev, /*push_history=*/false, /*ensure_visible=*/true);
            }
            break;

        case HIT_SELECT_TREE_KEY:
            if (!hb.payload.empty()) {
                select_tree_key(hb.payload, /*push_history=*/true, /*ensure_visible=*/true);
            }
            break;

        case HIT_COPY_TEXT: {
            const std::size_t sep = hb.payload.find('\n');
            if (sep != std::string::npos) {
                copy_to_clipboard(hb.payload.substr(sep + 1), hb.payload.substr(0, sep));
            } else {
                copy_to_clipboard(hb.payload, "已复制到剪贴板");
            }
            break;
        }

        case HIT_HERO_COPY_GUID:
            copy_to_clipboard(hb.payload, doc_mode == DocMode::EcModule ? "已复制模块 SHA-256" : "已复制支持库 GUID");
            break;

        case HIT_HERO_PROBE_64:
        case HIT_HERO_PROBE_32:
        case HIT_PKG_FNE_PROBE:
            if (!hb.payload.empty()) {
                (void)open_target(edk::pkg::utf8_to_path(hb.payload), /*force_sandbox=*/true, /*show_toast_msg=*/true);
            }
            break;

        case HIT_EC_OPEN_LIB:
            if (!hb.payload.empty()) {
                (void)open_target(edk::pkg::utf8_to_path(hb.payload), /*force_sandbox=*/false, /*show_toast_msg=*/true);
            }
            break;

        default:
            break;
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
