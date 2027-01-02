#include "ide_universal_designer_internal.hpp"
#include "ide_core/ide_completion.hpp"

#include <eobjparse/universal_controls.hpp>
#include <algui/algui_scroll.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ranges>
#include <string>
#include <unordered_map>
#include <utility>

namespace easycore_ide {
namespace universal {
namespace detail {

namespace {

void ALG_CALL ripple_timer_cb(alg_engine, alg_timer, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) return;
    auto& u = app->universal;
    u.ripple_radius += 3.2f;
    u.ripple_alpha -= 0.11f;
    if (u.ripple_alpha <= 0.02f) {
        u.ripple_alpha = 0.0f;
        if (u.ripple_timer != 0 && app->engine != 0) {
            alg_timer_cancel(app->engine, u.ripple_timer);
            u.ripple_timer = 0;
        }
    }
    if (app->universal.canvas) alg_widget_invalidate(app->universal.canvas);
}

void trigger_touch_ripple(IdeApp& app, float x, float y) {
    auto& u = app.universal;
    u.ripple_x = x;
    u.ripple_y = y;
    u.ripple_radius = 8.0f;
    u.ripple_alpha = 0.72f;
    if (u.ripple_timer == 0 && app.engine != 0) {
        u.ripple_timer = alg_timer_start(app.engine, 16, 16, ripple_timer_cb, &app);
    }
    if (app.universal.canvas) alg_widget_invalidate(app.universal.canvas);
}

void fill_circle(alg_canvas* c, float cx, float cy, float r, alg_color color) {
    const alg_rect box{cx - r, cy - r, r * 2.f, r * 2.f};
    alg_canvas_fill_ellipse(c, &box, color);
}

void stroke_circle(alg_canvas* c, float cx, float cy, float r, alg_color color, float w) {
    const alg_rect box{cx - r, cy - r, r * 2.f, r * 2.f};
    alg_canvas_stroke_round_rect(c, &box, r, color, w);
}

void preview_event_feedback(IdeApp& app, alg_widget widget, const char* ev_zh) {
    auto& u = app.universal;
    if (!u.preview) return;
    const auto iter = std::ranges::find(u.units, widget, &FneLiveUnit::widget);
    if (iter == u.units.end()) return;
    const size_t idx = static_cast<size_t>(iter - u.units.begin());
    const auto hname = core::event_handler_name(iter->name, ev_zh);
    const bool exists = core::source_has_subprogram(active_form_assembly_source_utf8(app), hname);
    const std::string mode = u.touch_sim ? "触屏预览  " : "交互预览  ";
    sync_status_and_title(app, (mode + u.units[idx].name + " [" + ev_zh + "] → " +
        (exists ? hname : "尚未创建处理子程序") + "   ·   不执行工程代码").c_str());
}

void shift_widget_subtree(alg_widget w, float dx, float dy) {
    if (!w) return;
    alg_rect r = alg_widget_get_bounds(w);
    r.x += dx;
    r.y += dy;
    alg_widget_set_bounds(w, &r);
    const int32_t n = alg_widget_child_count(w);
    for (int32_t i = 0; i < n; ++i) {
        shift_widget_subtree(alg_widget_child_at(w, i), dx, dy);
    }
}

} // namespace

int32_t ALG_CALL draw_page_proc(alg_widget w, int32_t event, const alg_widget_event_info* e, void*) {
    if (!e || event != ALG_WE_PAINT || !e->canvas) return 0;
    const auto b = alg_widget_get_bounds(w);
    const alg_color bg = alg_widget_style_color(w, ALG_STYLE_BACKGROUND, paper, ALG_STATE_NORMAL);
    alg_canvas_fill_rect(e->canvas, &b, bg);
    alg_canvas_stroke_rect(e->canvas, &b, {196, 208, 223, 255}, 1);
    return 1;
}

// 非交互装饰层（flags=0，不拦截点击）：绘制设备边框与触屏反馈
int32_t ALG_CALL draw_chrome_proc(alg_widget self, int32_t event,
                                  const alg_widget_event_info* e, void*) {
    auto* ref = static_cast<UniversalWidgetRef*>(alg_widget_user_data(self));
    if (!ref || !ref->app || !e || event != ALG_WE_PAINT || !e->canvas) return 0;
    IdeApp& app = *ref->app;
    auto& u = app.universal;
    if (!u.view) return 0;
    const auto clip_b = alg_widget_get_bounds(self);
    alg_canvas_push_clip_rect(e->canvas, &clip_b);
    struct ClipGuard { alg_canvas* c; ~ClipGuard() { alg_canvas_pop_clip(c); } } clip_guard{e->canvas};
    const auto view_b = alg_widget_get_bounds(u.view);

    if (!u.preview) {
        Layout tree(u.json);
        const std::string mode = tree.valid() ? layout_mode_of(tree.window, true) : "free";
        if (mode != "free") {
            const alg_rect pill{view_b.x + view_b.w - 76.f, view_b.y + 6.f, 70.f, 20.f};
            alg_canvas_fill_round_rect(e->canvas, &pill, 10.f, alg_color{39, 101, 193, 215});
            alg_canvas_draw_text(e->canvas, self, layout_mode_to_zh(mode), &pill,
                                 alg_color{255, 255, 255, 255}, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        }
        return 1;
    }

    const bool dark_ui = !app.light_theme;
    const alg_rect scr = view_b;

    if (u.device == 1) {
        const float tb_h = 30.f;
        const alg_rect win{scr.x - 1.f, scr.y - tb_h, scr.w + 2.f, scr.h + tb_h + 1.f};
        for (int s = 3; s >= 1; --s) {
            const float pad = float(s) * 2.5f;
            const alg_rect halo{win.x - pad, win.y - pad * 0.5f, win.w + pad * 2.f, win.h + pad * 1.8f};
            alg_canvas_stroke_round_rect(e->canvas, &halo, 8.f + pad,
                dark_ui ? alg_color{0, 0, 0, static_cast<uint8_t>(48 / s)}
                        : alg_color{15, 23, 42, static_cast<uint8_t>(22 / s)}, 2.5f);
        }
        const alg_rect tb{win.x, win.y, win.w, tb_h};
        alg_canvas_fill_round_rect(e->canvas, &tb, 8.f,
            dark_ui ? alg_color{45, 48, 56, 255} : alg_color{236, 240, 247, 255});
        const alg_rect tb_fix{win.x, win.y + tb_h - 8.f, win.w, 8.f};
        alg_canvas_fill_rect(e->canvas, &tb_fix,
            dark_ui ? alg_color{45, 48, 56, 255} : alg_color{236, 240, 247, 255});
        alg_canvas_stroke_round_rect(e->canvas, &win, 8.f,
            dark_ui ? alg_color{82, 88, 102, 255} : alg_color{190, 202, 220, 255}, 1.f);
        Layout tree(u.json);
        const std::string title = tree.valid() && !prop(tree.window, "title").empty()
            ? prop(tree.window, "title") : app.form_title;
        const alg_rect tr{win.x + 12.f, win.y, win.w - 86.f, tb_h};
        alg_canvas_draw_text(e->canvas, self, title.c_str(), &tr,
            dark_ui ? alg_color{226, 232, 240, 255} : alg_color{30, 41, 59, 255},
            ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        const alg_color dots[3] = {{239, 68, 68, 220}, {245, 158, 11, 220}, {34, 197, 94, 220}};
        for (int i = 0; i < 3; ++i) {
            fill_circle(e->canvas, win.x + win.w - 16.f - float(i) * 16.f, win.y + tb_h * 0.5f, 4.5f, dots[i]);
        }
    } else if (u.device == 2 || u.device == 3 || u.device == 4) {
        const bool landscape = (u.device == 3);
        const bool tablet = (u.device == 4);
        const float pad_x = landscape ? 34.f : (tablet ? 16.f : 11.f);
        const float pad_top = landscape ? 11.f : (tablet ? 24.f : 30.f);
        const float pad_bot = landscape ? 16.f : (tablet ? 18.f : 20.f);
        const float outer_r = tablet ? 18.f : 24.f;
        const alg_rect chassis{scr.x - pad_x, scr.y - pad_top, scr.w + pad_x * 2.f, scr.h + pad_top + pad_bot};
        for (int s = 4; s >= 1; --s) {
            const float pad = float(s) * 2.2f;
            const alg_rect halo{chassis.x - pad, chassis.y - pad * 0.4f, chassis.w + pad * 2.f, chassis.h + pad * 1.8f};
            alg_canvas_stroke_round_rect(e->canvas, &halo, outer_r + pad,
                dark_ui ? alg_color{0, 0, 0, static_cast<uint8_t>(64 / s)}
                        : alg_color{15, 23, 42, static_cast<uint8_t>(26 / s)}, 2.5f);
        }
        const alg_color bezel{24, 26, 32, 255};
        const alg_color rim{76, 82, 96, 255};
        const alg_rect top_bar{chassis.x, chassis.y, chassis.w, pad_top};
        const alg_rect bot_bar{chassis.x, scr.y + scr.h, chassis.w, pad_bot};
        const alg_rect left_bar{chassis.x, scr.y, pad_x, scr.h};
        const alg_rect right_bar{scr.x + scr.w, scr.y, pad_x, scr.h};
        alg_canvas_fill_round_rect(e->canvas, &top_bar, outer_r * 0.5f, bezel);
        alg_canvas_fill_rect(e->canvas, &left_bar, bezel);
        alg_canvas_fill_rect(e->canvas, &right_bar, bezel);
        alg_canvas_fill_round_rect(e->canvas, &bot_bar, outer_r * 0.5f, bezel);
        const alg_rect top_join{chassis.x, scr.y - 10.f, chassis.w, 10.f};
        const alg_rect bot_join{chassis.x, scr.y + scr.h, chassis.w, 10.f};
        alg_canvas_fill_rect(e->canvas, &top_join, bezel);
        alg_canvas_fill_rect(e->canvas, &bot_join, bezel);
        alg_canvas_stroke_round_rect(e->canvas, &chassis, outer_r, rim, 2.f);
        alg_canvas_stroke_rect(e->canvas, &scr, alg_color{55, 62, 76, 220}, 1.f);

        if (!landscape) {
            const alg_rect time_r{scr.x + 12.f, chassis.y + 6.f, 52.f, pad_top - 8.f};
            alg_canvas_draw_text(e->canvas, self, "9:41", &time_r,
                alg_color{236, 240, 248, 235}, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            if (!tablet) {
                const alg_rect cutout{chassis.x + (chassis.w - 72.f) * 0.5f, chassis.y + 9.f, 72.f, 16.f};
                alg_canvas_fill_round_rect(e->canvas, &cutout, 8.f, alg_color{8, 10, 14, 255});
                fill_circle(e->canvas, cutout.x + cutout.w - 11.f, cutout.y + 8.f, 3.5f, alg_color{36, 54, 92, 255});
            } else {
                fill_circle(e->canvas, chassis.x + chassis.w * 0.5f, chassis.y + pad_top * 0.5f, 3.5f, alg_color{52, 62, 82, 255});
            }
            const alg_rect bat{scr.x + scr.w - 30.f, chassis.y + 12.f, 18.f, 9.f};
            alg_canvas_stroke_round_rect(e->canvas, &bat, 2.f, alg_color{220, 226, 236, 220}, 1.f);
            const alg_rect bat_fill{bat.x + 2.f, bat.y + 2.f, 12.f, 5.f};
            alg_canvas_fill_rect(e->canvas, &bat_fill, alg_color{74, 222, 128, 240});
        } else {
            const alg_rect cutout{chassis.x + 10.f, chassis.y + (chassis.h - 68.f) * 0.5f, 14.f, 68.f};
            alg_canvas_fill_round_rect(e->canvas, &cutout, 7.f, alg_color{8, 10, 14, 255});
            fill_circle(e->canvas, cutout.x + 7.f, cutout.y + 12.f, 3.f, alg_color{36, 54, 92, 255});
        }

        const float bar_w = std::min(120.f, scr.w * 0.34f);
        const alg_rect home_bar{scr.x + (scr.w - bar_w) * 0.5f, scr.y + scr.h + (pad_bot - 4.f) * 0.5f, bar_w, 4.f};
        alg_canvas_fill_round_rect(e->canvas, &home_bar, 2.f, alg_color{180, 190, 206, 200});
    }

    if (u.touch_sim) {
        if (u.ripple_alpha > 0.02f) {
            const uint8_t a = static_cast<uint8_t>(std::clamp(u.ripple_alpha * 255.f, 0.f, 255.f));
            stroke_circle(e->canvas, u.ripple_x, u.ripple_y, u.ripple_radius,
                          alg_color{59, 130, 246, a}, 2.0f);
            fill_circle(e->canvas, u.ripple_x, u.ripple_y, u.ripple_radius * 0.45f,
                        alg_color{59, 130, 246, static_cast<uint8_t>(a / 3)});
        }
        if (u.touch_hover) {
            const float r = u.touch_down ? 12.5f : 14.5f;
            fill_circle(e->canvas, u.touch_x, u.touch_y, r,
                        u.touch_down ? alg_color{37, 99, 235, 92} : alg_color{37, 99, 235, 42});
            stroke_circle(e->canvas, u.touch_x, u.touch_y, r,
                          u.touch_down ? alg_color{37, 99, 235, 220} : alg_color{59, 130, 246, 165}, 1.5f);
        }
    }
    return 1;
}

// 触屏事件转译层：仅在 preview && touch_sim 时启用，将鼠标操作转译为 ALG_POINTER_TOUCH 注入底层控件
int32_t ALG_CALL touch_capture_proc(alg_widget self, int32_t event,
                                    const alg_widget_event_info* info, void*) {
    auto* ref = static_cast<UniversalWidgetRef*>(alg_widget_user_data(self));
    if (!ref || !ref->app || !info) return 0;
    IdeApp& app = *ref->app;
    auto& u = app.universal;
    if (!u.preview || !u.touch_sim) return 0;

    const alg_rect b = alg_widget_get_bounds(self);
    const float wx = b.x + info->x;
    const float wy = b.y + info->y;

    auto forward_touch = [&](int32_t phase) {
        alg_pointer_event pe{};
        pe.struct_size = sizeof(pe);
        pe.device = ALG_POINTER_TOUCH;
        pe.phase = phase;
        pe.pointer_id = 1u;
        pe.x = wx;
        pe.y = wy;
        pe.pressure = (phase == ALG_POINTER_UP || phase == ALG_POINTER_CANCEL) ? 0.0f : 1.0f;
        pe.buttons = (phase == ALG_POINTER_UP || phase == ALG_POINTER_CANCEL) ? 0u : ALG_MOUSE_BUTTON_LEFT;
        alg_widget_set_visible(self, 0);
        (void)alg_window_inject_pointer(app.window, &pe);
        if (u.preview && u.touch_sim && u.touch_layer == self) {
            alg_widget_set_visible(self, 1);
        }
    };

    switch (event) {
    case ALG_WE_POINTER_MOVE:
        u.touch_hover = true;
        u.touch_x = wx;
        u.touch_y = wy;
        if (u.touch_down) {
            const float dy = wy - u.touch_pan_start_y;
            if (!u.touch_panning && std::fabs(dy) > 10.f && u.surface) {
                const float max_scroll = std::max(0.f, algui_scroll_view_content_height(u.surface) - alg_widget_get_bounds(u.surface).h);
                if (max_scroll > 4.f) u.touch_panning = true;
            }
            if (u.touch_panning && u.surface) {
                algui_scroll_view_set_offset(u.surface, std::max(0.f, u.touch_scroll_start - dy));
            }
            forward_touch(ALG_POINTER_MOVE);
        }
        alg_widget_invalidate(app.universal.canvas);
        return 1;
    case ALG_WE_POINTER_LEAVE:
        u.touch_hover = false;
        alg_widget_invalidate(app.universal.canvas);
        return 1;
    case ALG_WE_POINTER_DOWN:
        u.touch_hover = true;
        u.touch_down = true;
        u.touch_panning = false;
        u.touch_x = wx;
        u.touch_y = wy;
        u.touch_pan_start_y = wy;
        u.touch_scroll_start = u.surface ? algui_scroll_view_offset(u.surface) : 0.f;
        trigger_touch_ripple(app, wx, wy);
        forward_touch(ALG_POINTER_DOWN);
        return 1;
    case ALG_WE_POINTER_UP:
        u.touch_x = wx;
        u.touch_y = wy;
        if (u.touch_down) {
            u.touch_down = false;
            u.touch_panning = false;
            forward_touch(ALG_POINTER_UP);
        }
        alg_widget_invalidate(app.universal.canvas);
        return 1;
    default:
        return 0;
    }
}

bool render_form(IdeApp& app, std::string json, std::string css, bool force) {
    auto& u = app.universal;
    const auto* model = active_form(app);
    if (u.updating || !u.surface || !model || model->units.empty()) return false;
    sync_universal_plugins(app);
    auto b = alg_widget_get_bounds(app.universal.canvas);
    if (!force && !u.units.empty() && u.units.front().name == model->name &&
        u.last_light == app.light_theme && u.json == json && u.css == css && u.doc &&
        b.x == u.bounds.x && b.y == u.bounds.y && b.w == u.bounds.w && b.h == u.bounds.h) return true;
    Layout tree(json);
    if (!tree.valid()) return fail(app, tree.error);
    const bool page = eobjparse::universal::is_page(*model);
    if (page && !prop(tree.window, "initialPage").empty())
        return fail(app, "请在窗口或页面容器上设置初始页面");
    const auto graph = page && json.contains("initialPage") ? initial_pages(app) : eobjparse::universal::InitialPages{};
    const auto types = core::universal_types(app.sdk_meta);
    for (const auto& node : tree.nodes()) {
        const auto tag = prop(node.object, "type");
        bool ambiguous = false;
        const auto id = types.resolve(tag, &ambiguous);
        if (ambiguous) return fail(app, "全平台组件类型重复，请检查支持库：" + tag);
        const auto* type = app.sdk_meta.find_type_by_id(id);
        if (page && (tag == "page_host" || (type && type->english == "page_host"))) {
            const auto error = graph.cycle(model->name, prop(node.object, "initialPage"));
            if (!error.empty()) return fail(app, error);
        }
        if (type && !type->english.empty() && type->english != tag && eobjparse::universal::canonical_tag(tag) == tag)
            tree.set(node.object, "type", type->english);
        if (yyjson_mut_obj_get(node.object, "events") || yyjson_mut_obj_get(node.object, "onClick"))
            return fail(app, node.id + " 请在窗口程序集中编写事件子程序");
    }
    u.updating = true;
    struct Guard { bool& updating; ~Guard() { updating = false; } } guard{u.updating};

    auto dimension = [&](const char* key, int fallback) {
        auto n = yyjson_mut_get_int(yyjson_mut_obj_get(tree.window, key));
        return n > 0 ? std::clamp(n, 80, 8192) : fallback;
    };
    const int w = dimension("width", 400), h = dimension("height", 280);
    const auto work = layout_panel(app, b);
    app.form_w = w;
    app.form_h = h;
    alg_widget_set_bounds(u.overlay, &work);

    float view_w = float(w), view_h = float(h);
    float sx = 0.0f, sy = 0.0f;
    alg_rect surf_rect = work;
    if (!u.preview) {
        sync_designer_scrollbars(u.overlay);
        designer_scroll_offset(u.overlay, sx, sy);
        if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(u.overlay))) {
            if (st->view_w > 1.0f) surf_rect.w = std::min(st->view_w, work.w);
            if (st->view_h > 1.0f) surf_rect.h = std::min(st->view_h, work.h);
        }
    }
    float ox = work.x + float(app.form_x) - sx, oy = work.y + float(app.form_y) - sy;
    float content_h = u.preview ? work.h : 1.0f;

    if (u.preview) {
        if (u.device == 1) {
            view_w = float(w);
            view_h = float(h);
            ox = work.x + std::max(20.f, std::round((work.w - view_w) * 0.5f));
            oy = work.y + 44.f;
            content_h = std::max(work.h, view_h + 76.f);
        } else if (u.device == 2) {
            view_h = std::clamp(std::round(work.h - 74.f), 320.f, 560.f);
            view_w = std::clamp(std::round(view_h * 0.62f), 250.f, 340.f);
            ox = work.x + std::max(24.f, std::round((work.w - view_w) * 0.5f));
            oy = work.y + std::max(38.f, std::round((work.h - view_h - 16.f) * 0.5f));
            content_h = std::max(work.h, view_h + 76.f);
        } else if (u.device == 3) {
            view_w = std::clamp(std::round(work.w - 92.f), 420.f, 620.f);
            view_h = std::clamp(std::round(work.h - 56.f), 260.f, 330.f);
            ox = work.x + std::max(42.f, std::round((work.w - view_w) * 0.5f));
            oy = work.y + std::max(24.f, std::round((work.h - view_h) * 0.5f));
            content_h = std::max(work.h, view_h + 56.f);
        } else if (u.device == 4) {
            view_h = std::clamp(std::round(work.h - 68.f), 300.f, 440.f);
            view_w = std::clamp(std::round(std::min(work.w - 56.f, view_h * 1.28f)), 340.f, 560.f);
            ox = work.x + std::max(28.f, std::round((work.w - view_w) * 0.5f));
            oy = work.y + std::max(34.f, std::round((work.h - view_h) * 0.5f));
            content_h = std::max(work.h, view_h + 68.f);
        }
    }
    const alg_rect box{ox, oy, view_w, view_h};
    u.screen_rect = box;

    alg_widget_set_bounds(u.surface, &surf_rect);
    alg_widget_set_style_number(u.surface, ALGUI_STYLE_CONTENT_HEIGHT, content_h, ALG_STYLE_ANY_STATE);
    algui_scroll_view_set_offset(u.surface, 0);

    const std::string root_mode = layout_mode_of(tree.window, true);
    auto offset = [&](auto&& self, Val* array, const std::string& parent_mode,
                      eobjparse::universal::LayoutOrigin origin) -> void {
        size_t i, n;
        Val* item;
        yyjson_mut_arr_foreach(array, i, n, item) {
            if (prop(item, "id").empty() && !prop(item, "name").empty()) tree.set(item, "id", prop(item, "name"));
            const std::string cur_mode = layout_mode_of(item, false);
            self(self, yyjson_mut_obj_get(item, "children"), cur_mode, origin.place(item, parent_mode));
        }
    };
    offset(offset, tree.children, root_mode, {box.x, box.y});

    auto view = alg_widget_create_ex(u.surface, surface_class, &box);
    if (!view) return fail(app, "无法创建设计画布");
    alg_widget_set_clip_children(view, 1);
    alg_widget_set_style_color_all(view, ALG_STYLE_BACKGROUND, paper);
    auto* doc = alg_decl_build(app.engine, view, tree.serialize().c_str());
    if (!doc || !alg_decl_ok(doc) || (!css.empty() && alg_decl_reapply_css(doc, css.c_str()) < 0)) {
        const auto* detail_msg = doc ? alg_decl_diagnostics(doc) : nullptr;
        std::string why = detail_msg && *detail_msg ? detail_msg : "无法刷新窗口，请检查布局和样式";
        if (doc) alg_decl_destroy(doc);
        alg_widget_destroy(view);
        return fail(app, why);
    }

    if (u.doc) alg_decl_destroy(u.doc);
    if (u.view) alg_widget_destroy(u.view);
    u.doc = doc;
    u.view = view;
    u.json = std::move(json);
    u.css = std::move(css);
    u.bounds = b;
    app.form_w = w;
    app.form_h = h;
    u.units.clear();
    u.ids.clear();
    u.tags.clear();

    FneLiveUnit form{};
    form.id = model->units.front().id;
    form.name = model->name;
    form.widget = view;
    form.type_name = page ? "页面" : "窗口";
    form.width = w;
    form.height = h;
    u.units.push_back(form);
    u.ids.emplace_back();
    u.tags.emplace_back("window");

    std::unordered_map<std::string_view, uint32_t> ids;
    for (size_t i = 1; i < model->units.size(); ++i)
        ids.emplace(model->units[i].name, model->units[i].id);
    const size_t total_nodes = tree.nodes().size();
    for (size_t ni = 0; ni < total_nodes; ++ni) {
        const auto& node = tree.nodes()[ni];
        const auto tag = prop(node.object, "type");
        const auto* type = app.sdk_meta.find_type_by_id(types.resolve(tag));
        const auto control = alg_decl_find(doc, node.id.c_str());
        if (!control) continue;
        const auto r = alg_widget_get_bounds(control);
        FneLiveUnit unit{};
        unit.widget = control;
        unit.z_order = static_cast<uint32_t>(total_nodes - ni);
        unit.parent_id = (node.parent_node_index >= 0 && static_cast<size_t>(node.parent_node_index + 1) < u.units.size())
            ? u.units[static_cast<size_t>(node.parent_node_index + 1)].id : 0u;
        unit.name = prop(node.object, "name");
        if (unit.name.empty()) unit.name = node.id;
        if (auto it = ids.find(unit.name); it != ids.end()) unit.id = it->second;
        unit.data_type = type ? type->type_id : 0;
        unit.type_name = type ? type->name : tag;
        float ref_x = box.x, ref_y = box.y;
        if (unit.parent_id != 0u && static_cast<size_t>(node.parent_node_index + 1) < u.units.size()) {
            const auto pr = alg_widget_get_bounds(u.units[static_cast<size_t>(node.parent_node_index + 1)].widget);
            ref_x = pr.x;
            ref_y = pr.y;
        }
        unit.left = std::lround(r.x - ref_x);
        unit.top = std::lround(r.y - ref_y);
        unit.width = std::lround(r.w);
        unit.height = std::lround(r.h);
        u.units.push_back(std::move(unit));
        u.ids.push_back(node.id);
        u.tags.push_back(tag);
    }

    if (u.preview) {
        auto reflect_preview_cb = [](alg_widget w0, const char* ev_key, void* u0) {
            auto& a = *static_cast<IdeApp*>(u0);
            const char* cls = alg_widget_class_name_of(w0);
            alg_widget_class_meta m{};
            std::string label = ev_key ? ev_key : "";
            if (cls && lookup_widget_meta(a, cls, m) && m.events) {
                for (int32_t e = 0; e < m.event_count; ++e) {
                    if (m.events[e].key_utf8 && ev_key && std::strcmp(m.events[e].key_utf8, ev_key) == 0 &&
                        m.events[e].label_utf8) {
                        label = m.events[e].label_utf8;
                        break;
                    }
                }
            }
            preview_event_feedback(a, w0, label.c_str());
        };
        for (size_t i = 1; i < u.units.size(); ++i) {
            const auto wctl = u.units[i].widget;
            const auto& tg = u.tags[i];
            alg_widget_class_meta m{};
            if (lookup_widget_meta(app, tg, m) && m.events) {
                for (int32_t e = 0; e < m.event_count; ++e) {
                    if (m.events[e].key_utf8) {
                        alg_widget_bind_event(wctl, m.events[e].key_utf8, reflect_preview_cb, &app);
                    }
                }
            }
        }
    }

    alg_widget_set_style_number(u.surface, ALGUI_STYLE_CONTENT_HEIGHT, content_h, ALG_STYLE_ANY_STATE);
    alg_widget_set_visible(u.overlay, !u.preview);
    if (u.chrome) alg_widget_set_bounds(u.chrome, &surf_rect);
    if (u.touch_layer) {
        alg_widget_set_bounds(u.touch_layer, &box);
        alg_widget_set_visible(u.touch_layer, u.preview && u.touch_sim ? 1 : 0);
    }

    refresh_source(app);
    alg_widget_invalidate(app.universal.canvas);
    return true;
}

} // namespace detail

void apply_design_scroll(IdeApp& app, float scroll_x, float scroll_y, float view_w, float view_h) {
    auto& u = app.universal;
    if (u.updating || u.preview || !u.overlay || !u.surface || !u.view) return;
    const alg_rect work = alg_widget_get_bounds(u.overlay);
    const float vw = (view_w > 1.0f) ? std::min(view_w, work.w) : work.w;
    const float vh = (view_h > 1.0f) ? std::min(view_h, work.h) : work.h;
    const alg_rect vp{work.x, work.y, std::max(1.0f, vw), std::max(1.0f, vh)};
    alg_widget_set_bounds(u.surface, &vp);
    alg_widget_set_style_number(u.surface, ALGUI_STYLE_CONTENT_HEIGHT, 1.0f, ALG_STYLE_ANY_STATE);
    algui_scroll_view_set_offset(u.surface, 0.0f);
    if (u.chrome) alg_widget_set_bounds(u.chrome, &vp);

    const float want_x = work.x + static_cast<float>(app.form_x) - scroll_x;
    const float want_y = work.y + static_cast<float>(app.form_y) - scroll_y;
    const alg_rect cur = alg_widget_get_bounds(u.view);
    const float dx = want_x - cur.x;
    const float dy = want_y - cur.y;
    if (std::fabs(dx) > 0.01f || std::fabs(dy) > 0.01f) {
        detail::shift_widget_subtree(u.view, dx, dy);
    }
    u.screen_rect.x = want_x;
    u.screen_rect.y = want_y;
    if (u.canvas) alg_widget_invalidate(u.canvas);
}

void toggle_touch_sim(IdeApp& app) {
    if (!using_universal(app)) { show_ide_toast(app, "请先打开全平台程序"); return; }
    auto& u = app.universal;
    if (!u.preview) {
        u.touch_sim = true;
        preview(app, 2);
        return;
    }
    u.touch_sim = !u.touch_sim;
    u.touch_hover = false;
    u.touch_down = false;
    if (u.touch_layer) alg_widget_set_visible(u.touch_layer, u.touch_sim ? 1 : 0);
    layout_panel(app, alg_widget_get_bounds(app.universal.canvas));
    refresh_source(app);
    alg_widget_invalidate(app.universal.canvas);
    show_ide_toast(app, u.touch_sim ? "已开启触屏模拟（真实触摸点注入 + 涟漪 + 滑动滚动）" : "已关闭触屏模拟");
}

void preview(IdeApp& app, int device) {
    if (!using_universal(app)) { show_ide_toast(app, "请先打开全平台程序"); return; }
    if (!apply_source(app, false)) return;
    open_or_focus_form_tab(app, active_form(app) ? static_cast<size_t>(app.active_form_index) : 0u);
    auto& u = app.universal;
    u.device = device;
    u.preview = (device != 0);
    u.touch_sim = (device >= 2);
    u.touch_hover = false;
    u.touch_down = false;
    disarm_toolbox_tool(app, true);
    if (u.surface) detail::render_form(app, u.json, u.css, true);
    refresh_prop_target_combo(app, app.selected_live_unit);
    if (!u.preview && u.overlay) alg_widget_set_focus(u.overlay);
    sync_toolbar_state(app);
    const auto design = app.form_title + "设计";
    const char* hint = design.c_str();
    if (device == 1) hint = "桌面交互预览 · 点「设计」返回编辑";
    else if (device == 2) hint = "手机竖屏触屏预览 (340×620) · 支持真实触点与滑动";
    else if (device == 3) hint = "手机横屏触屏预览 (620×330) · 支持真实触点与滑动";
    else if (device == 4) hint = "平板触屏预览 (560×440) · 支持真实触点与滑动";
    sync_status_and_title(app, hint);
}

} // namespace universal

void open_universal_designer(IdeApp& app) { universal::preview(app, 0); }

} // namespace easycore_ide
