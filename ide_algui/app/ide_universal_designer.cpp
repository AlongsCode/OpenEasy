#include <edk/lib_package.hpp>
#include <eobjparse/universal_controls.hpp>
#include <eobjparse/universal_layout.hpp>
#include <eobjparse/universal_events.hpp>
#include "ide_universal_document.hpp"
#include "ide_core/ide_completion.hpp"
#include "platform/ec_os_platform.h"
#include <algui/algui_buttons.h>
#include <algui/algui_color.h>
#include <algui/algui_edit.h>
#include <algui/algui_fields.h>
#include <algui/algui_host_api.h>
#include <algui/algui_popup.h>
#include <algui/algui_scroll.h>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <unordered_map>

namespace easycore_ide {

bool using_universal(const IdeApp& app) {
    return !app.empty_workspace && app.has_loaded_project && app.project_doc.loaded &&
        app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
}

const std::vector<FneLiveUnit>& designer_units(const IdeApp& app) {
    if (using_mobile_native(app)) return mobile_designer::live_units(app);
    return using_universal(app) ? app.universal.units : app.fne_host.live_units();
}

namespace universal {
constexpr auto surface_class = "easy.ide.universal.surface";
constexpr auto chrome_class  = "easy.ide.universal.chrome";
constexpr auto touch_class   = "easy.ide.universal.touch";
constexpr alg_color paper{247, 249, 252, 255};

struct UniversalWidgetRef { IdeApp* app = nullptr; };

// 工具：颜色、枚举与样式值在 JSON/CSS 与属性网格之间双向转换

static bool parse_css_color_rgb(std::string_view s, uint32_t& out_rgb) {
    if (s.empty()) return false;
    alg_color c{};
    std::string copy(s);
    if (!algui_color_parse(copy.c_str(), &c)) return false;
    out_rgb = (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | uint32_t(c.b);
    return true;
}

static std::string format_rgb_hex(uint32_t rgb) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
        unsigned((rgb >> 16) & 0xFFu), unsigned((rgb >> 8) & 0xFFu), unsigned(rgb & 0xFFu));
    return buf;
}

static const alg_prop_meta* find_reflected_prop(const IdeApp& app, std::string_view tag, std::string_view key) {
    alg_widget_class_meta m{};
    const std::string_view lookup_tag = (tag == "window" || tag.empty()) ? std::string_view("container") : tag;
    if (!lookup_widget_meta(app, lookup_tag, m) || !m.props || m.prop_count <= 0) return nullptr;
    for (int32_t i = 0; i < m.prop_count; ++i) {
        if (m.props[i].key_utf8 && key == m.props[i].key_utf8) return &m.props[i];
    }
    return nullptr;
}

static std::string choice_to_label(const IdeApp& app, std::string_view tag,
                                   std::string_view key, std::string_view raw) {
    if (key == "layout") return layout_mode_to_zh(raw);
    const alg_prop_meta* pm = find_reflected_prop(app, tag, key);
    if (!pm || !pm->choices_utf8 || !*pm->choices_utf8) return std::string(raw);
    std::string effective(raw);
    if (effective.empty()) {
        if (pm->default_utf8 && *pm->default_utf8) {
            effective = pm->default_utf8;
        } else {
            // 取首项作为未设置时的默认显示标签
            std::string_view ch(pm->choices_utf8);
            const size_t bar = ch.find('|');
            const std::string_view first = ch.substr(0, bar);
            const size_t eq = first.find('=');
            return std::string(eq == std::string_view::npos ? first : first.substr(0, eq));
        }
    }
    char buf[128] = {};
    const int32_t n = alg_prop_choice_to_label(pm->choices_utf8, effective.c_str(), buf, static_cast<int32_t>(sizeof(buf)));
    return n > 0 ? std::string(buf, static_cast<size_t>(std::min<int32_t>(n, 127))) : effective;
}

static std::string choice_to_value(const IdeApp& app, std::string_view tag,
                                   std::string_view key, std::string_view label) {
    if (key == "layout") return layout_zh_to_mode(label);
    const alg_prop_meta* pm = find_reflected_prop(app, tag, key);
    if (!pm || !pm->choices_utf8 || !*pm->choices_utf8) return std::string(label);
    std::string copy(label);
    char buf[128] = {};
    const int32_t n = alg_prop_choice_to_value(pm->choices_utf8, copy.c_str(), buf, static_cast<int32_t>(sizeof(buf)));
    return n > 0 ? std::string(buf, static_cast<size_t>(std::min<int32_t>(n, 127))) : copy;
}

// 画布底板、拟真多终端设备框（桌面/手机竖屏/手机横屏/平板）与触屏涟漪层

static int32_t ALG_CALL draw_page(alg_widget w, int32_t event, const alg_widget_event_info* e, void*) {
    if (!e || event != ALG_WE_PAINT || !e->canvas) return 0;
    const auto b = alg_widget_get_bounds(w);
    const alg_color bg = alg_widget_style_color(w, ALG_STYLE_BACKGROUND, paper, ALG_STATE_NORMAL);
    alg_canvas_fill_rect(e->canvas, &b, bg);
    alg_canvas_stroke_rect(e->canvas, &b, {196, 208, 223, 255}, 1);
    return 1;
}

static void ALG_CALL ripple_timer_cb(alg_engine, alg_timer, void* user) {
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

static void trigger_touch_ripple(IdeApp& app, float x, float y) {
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

static void fill_circle(alg_canvas* c, float cx, float cy, float r, alg_color color) {
    const alg_rect box{cx - r, cy - r, r * 2.f, r * 2.f};
    alg_canvas_fill_ellipse(c, &box, color);
}

static void stroke_circle(alg_canvas* c, float cx, float cy, float r, alg_color color, float w) {
    const alg_rect box{cx - r, cy - r, r * 2.f, r * 2.f};
    alg_canvas_stroke_round_rect(c, &box, r, color, w);
}

// 非交互装饰层（flags=0 穿透点击）：绘制设备边框与触屏反馈
static int32_t ALG_CALL draw_chrome_proc(alg_widget self, int32_t event,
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

    // 设计模式：在主界面右上角画一枚轻量布局模式徽章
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
        // 桌面窗口框装饰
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
        // 右上角三点控制装饰
        const alg_color dots[3] = {{239, 68, 68, 220}, {245, 158, 11, 220}, {34, 197, 94, 220}};
        for (int i = 0; i < 3; ++i) {
            fill_circle(e->canvas, win.x + win.w - 16.f - float(i) * 16.f, win.y + tb_h * 0.5f, 4.5f, dots[i]);
        }
    } else if (u.device == 2 || u.device == 3 || u.device == 4) {
        // 手机/平板机身外框装饰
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
        // 顶部/底部/左右机身边框条（不盖住中间真实交互屏 scr！）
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
        // 补齐四角直角衔接
        const alg_rect top_join{chassis.x, scr.y - 10.f, chassis.w, 10.f};
        const alg_rect bot_join{chassis.x, scr.y + scr.h, chassis.w, 10.f};
        alg_canvas_fill_rect(e->canvas, &top_join, bezel);
        alg_canvas_fill_rect(e->canvas, &bot_join, bezel);
        alg_canvas_stroke_round_rect(e->canvas, &chassis, outer_r, rim, 2.f);
        alg_canvas_stroke_rect(e->canvas, &scr, alg_color{55, 62, 76, 220}, 1.f);

        // 状态栏时间 & 灵动岛/摄像头
        if (!landscape) {
            const alg_rect time_r{scr.x + 12.f, chassis.y + 6.f, 52.f, pad_top - 8.f};
            alg_canvas_draw_text(e->canvas, self, "9:41", &time_r,
                alg_color{236, 240, 248, 235}, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            if (!tablet) {
                const alg_rect island{chassis.x + (chassis.w - 72.f) * 0.5f, chassis.y + 9.f, 72.f, 16.f};
                alg_canvas_fill_round_rect(e->canvas, &island, 8.f, alg_color{8, 10, 14, 255});
                fill_circle(e->canvas, island.x + island.w - 11.f, island.y + 8.f, 3.5f, alg_color{36, 54, 92, 255});
            } else {
                fill_circle(e->canvas, chassis.x + chassis.w * 0.5f, chassis.y + pad_top * 0.5f, 3.5f, alg_color{52, 62, 82, 255});
            }
            // 右侧电量图标
            const alg_rect bat{scr.x + scr.w - 30.f, chassis.y + 12.f, 18.f, 9.f};
            alg_canvas_stroke_round_rect(e->canvas, &bat, 2.f, alg_color{220, 226, 236, 220}, 1.f);
            const alg_rect bat_fill{bat.x + 2.f, bat.y + 2.f, 12.f, 5.f};
            alg_canvas_fill_rect(e->canvas, &bat_fill, alg_color{74, 222, 128, 240});
        } else {
            // 横屏左侧灵动岛
            const alg_rect island{chassis.x + 10.f, chassis.y + (chassis.h - 68.f) * 0.5f, 14.f, 68.f};
            alg_canvas_fill_round_rect(e->canvas, &island, 7.f, alg_color{8, 10, 14, 255});
            fill_circle(e->canvas, island.x + 7.f, island.y + 12.f, 3.f, alg_color{36, 54, 92, 255});
        }

        // 底部 Home 手势指示条
        const float bar_w = std::min(120.f, scr.w * 0.34f);
        const alg_rect home_bar{scr.x + (scr.w - bar_w) * 0.5f, scr.y + scr.h + (pad_bot - 4.f) * 0.5f, bar_w, 4.f};
        alg_canvas_fill_round_rect(e->canvas, &home_bar, 2.f, alg_color{180, 190, 206, 200});
    }

    // 触屏模拟视觉层：指尖半透明圆环 + 点击扩散涟漪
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

// 触屏事件转译层：仅在 preview && touch_sim 时启用，把鼠标操作转译为真实的 ALG_POINTER_TOUCH 注入到底层真实控件！
static int32_t ALG_CALL touch_capture_proc(alg_widget self, int32_t event,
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

// 生命周期与事件解析（支持全组件多事件）

void reset(IdeApp& app) {
    auto& u = app.universal;
    u.updating = true;
    if (u.sync_timer != 0 && app.engine != 0) alg_timer_cancel(app.engine, u.sync_timer);
    if (u.ripple_timer != 0 && app.engine != 0) alg_timer_cancel(app.engine, u.ripple_timer);
    if (u.doc) alg_decl_destroy(u.doc);
    if (u.tools) alg_widget_destroy(u.tools);
    if (u.inspector) alg_widget_destroy(u.inspector);
    if (u.touch_layer) alg_widget_destroy(u.touch_layer);
    if (u.chrome) alg_widget_destroy(u.chrome);
    if (u.overlay) alg_widget_destroy(u.overlay);
    if (u.surface) alg_widget_destroy(u.surface);
    u = {};
}

static bool editable(const IdeApp& app) {
    return using_universal(app) && !app.safe_view_only && !app.debug_readonly && !app.universal.preview;
}

static bool fail(IdeApp& app, const std::string& reason) {
    log_out(app, ALG_CONSOLE_WARN, reason);
    sync_status_and_title(app, reason.c_str());
    return false;
}

std::vector<core::UnitEventOption> unit_events(IdeApp& app, size_t index) {
    const auto& units = app.universal.units;
    if (index >= units.size()) return {};
    const auto source = active_form_assembly_source_utf8(app);
    const auto& unit = units[index];
    if (index != 0) {
        if (!unit.data_type) return {};
        return core::collect_unit_events(app.sdk_meta, unit.data_type, unit.name, source);
    }
    const auto* form = active_form(app);
    if (!form) return {};
    const bool page = eobjparse::universal::is_page(*form);
    std::vector<core::UnitEventOption> options;
    for (const auto& ev : eobjparse::universal::form_events(page)) {
        auto& option = options.emplace_back();
        option.name = ev.name;
        option.event_index = static_cast<int32_t>(options.size() - 1);
        if (ev.veto) {
            option.return_type = edk::abi::sdt_bool;
            option.explain = page ? "返回假可阻止本次页面切换" : "返回假可取消关闭窗口";
        } else if (ev.key == "ready") {
            option.explain = page ? "创建页面组件后触发" : "窗口创建并显示完成后自动触发";
        } else if (ev.key == "will-show") option.explain = "进入或返回此页面前触发";
        else if (ev.key == "did-show") option.explain = "此页面显示完成后触发";
        else if (ev.key == "will-destroy") option.explain = "销毁页面组件前触发";
        option.handled = core::source_has_subprogram(source, core::event_handler_name(unit.name, option.name));
    }
    return options;
}

static void preview_event_feedback(IdeApp& app, alg_widget widget, const char* ev_zh) {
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

static const core::SdkTypeMeta* component(const IdeApp& app, std::string_view tag) {
    return app.sdk_meta.find_type_by_id(core::universal_types(app.sdk_meta).resolve(tag));
}

static void ALG_CALL release_universal_module(void* module) {
    ec_dynlib_close(static_cast<ec_dynlib*>(module));
}

// 宿主位宽的模块与项目元数据必须对应同一个库。模块至少存活至该引擎的全部控件销毁。
static void sync_universal_plugins(IdeApp& app) {
    if (!app.engine) return;
    namespace fs = std::filesystem;
    std::unordered_set<uint16_t> universal_slots;
    for (const auto& t : app.sdk_meta.types()) {
        if (t.is_window_unit && edk::runtime::is_universal_unit(t.state) && !t.hidden && !t.ui_unavailable) {
            universal_slots.insert(t.library_slot);
        }
    }
    if (universal_slots.empty()) return;

    char exe_buf[4096]{};
    const size_t exe_n = ec_executable_dir(exe_buf, sizeof(exe_buf));
    const fs::path exe_dir = exe_n > 0 ? fs::path(std::u8string(reinterpret_cast<const char8_t*>(exe_buf), exe_n)) : fs::path{};

    auto resolve_host_plugin = [&](const core::SdkLibraryInfo& li) -> std::string {
        std::vector<fs::path> cands;
        bool defer_original_p = false;
        fs::path original_p;
        if (!li.file_path.empty()) {
            original_p = edk::pkg::utf8_to_path(li.file_path);
#ifdef _WIN32
            if constexpr (sizeof(void*) == 8) {
                const auto parent = original_p.parent_path();
                if (edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(parent.filename()), "win32")) {
                    const fs::path sibling_win64 = parent.parent_path() / "win64";
                    cands.push_back(sibling_win64 / original_p.filename());
                    const std::string stem = !li.file_stem.empty()
                        ? li.file_stem
                        : edk::pkg::strip_lib_extension(edk::pkg::path_to_utf8(original_p.filename()));
                    if (auto alt = edk::pkg::probe_fne_in_flat_dir(sibling_win64, stem); !alt.empty()) {
                        cands.push_back(std::move(alt));
                    }
                    defer_original_p = true;
                }
            }
#endif
            if (!defer_original_p) {
                cands.push_back(original_p);
            }
        }
        if (!li.file_stem.empty() && !exe_dir.empty()) {
#ifdef _WIN32
            const char* arch = (sizeof(void*) == 8) ? "win64" : "win32";
            if (auto found = edk::pkg::find_fne_in_root(exe_dir, li.file_stem, arch, /*include_posix_so=*/false);
                !found.empty()) {
                cands.push_back(std::move(found));
            }
#else
            if (auto found = edk::pkg::find_fne_in_root(exe_dir, li.file_stem, "linux-x64-glibc", /*include_posix_so=*/true);
                !found.empty()) {
                cands.push_back(std::move(found));
            }
            if (auto found = edk::pkg::find_fne_in_root(exe_dir, li.file_stem, "linux-x64", /*include_posix_so=*/true);
                !found.empty()) {
                cands.push_back(std::move(found));
            }
#endif
        }
        if (defer_original_p && !original_p.empty()) {
            cands.push_back(original_p);
        }
        std::error_code ec;
        for (const auto& c : cands) {
            if (fs::is_regular_file(c, ec) && !ec) {
                ec.clear();
                const auto canon = fs::weakly_canonical(c, ec);
                if (!ec && !canon.empty()) return edk::pkg::path_to_utf8(canon);
                return edk::pkg::path_to_utf8(c);
            }
        }
        return {};
    };

    for (uint16_t slot : universal_slots) {
        const auto* li = app.sdk_meta.find_library_info(slot);
        if (!li || edk::runtime::same_id(li->guid, edk::abi::kAlGuiLibraryGuid)) continue;
        const std::string host_path = resolve_host_plugin(*li);
        if (host_path.empty() || li->guid.empty()) continue;
        std::string guid = li->guid;
        std::erase_if(guid, [](char c) { return c == '{' || c == '}' || c == ' ' || c == '\t'; });
        for (char& c : guid) if (c >= 'A' && c <= 'F') c = static_cast<char>(c + ('a' - 'A'));
        if (!edk::runtime::same_id(li->guid, guid) || guid.empty()) continue;
        if (auto found = app.universal_plugin_paths.find(guid); found != app.universal_plugin_paths.end()) {
            if (found->second != host_path)
                log_out(app, ALG_CONSOLE_WARN, "此引擎已加载另一份同 GUID 的界面插件，切换版本请重启 IDE [" + li->name + "]");
            continue;
        }
        char err_buf[256]{};
        ec_dynlib* h = ec_dynlib_open(host_path.c_str(), err_buf, sizeof(err_buf));
        if (!h) {
            log_out(app, ALG_CONSOLE_WARN, "全平台自定义组件插件加载失败 [" + host_path + "]: " + err_buf);
            continue;
        }
        auto get_inf = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(ec_dynlib_sym(h, edk::abi::kFuncNameGetLibInfo));
        const edk::abi::lib_info* info = get_inf ? get_inf() : nullptr;
        if (!info || info->m_dwLibFormatVer != edk::abi::lib_format_ver ||
            !info->m_szGuid || !edk::runtime::same_id(info->m_szGuid, guid) ||
            info->m_nMajorVersion != li->major_ver || info->m_nMinorVersion != li->minor_ver ||
            !info->m_pfnNotify) {
            ec_dynlib_close(h);
            log_out(app, ALG_CONSOLE_WARN, "全平台插件格式、标识或版本与项目支持库不一致 [" + host_path + "]");
            continue;
        }
        const alg_plugin_host_ctx ctx{
            static_cast<uint32_t>(sizeof(alg_plugin_host_ctx)),
            ALG_HOST_API_VERSION,
            app.engine,
            alg_host_api_get()
        };
        // 在插件安装第一个回调之前登记卸载。即使注册只完成了一部分，也不能提前卸载模块。
        if (!alg_engine_on_release(app.engine, release_universal_module, h)) {
            ec_dynlib_close(h);
            log_out(app, ALG_CONSOLE_WARN, "无法登记界面插件释放回调 [" + host_path + "]");
            continue;
        }
        app.universal_plugin_paths.emplace(guid, host_path);
        const auto reg = info->m_pfnNotify(edk::abi::NotifyLib::RegisterUniversalWidgets,
                                           edk::abi::NotifyPtr(&ctx), 0);
        if (reg == edk::abi::nr_err || !reg) {
            log_out(app, ALG_CONSOLE_WARN, "界面插件注册失败 [" + li->name + "]，请核对控件名称冲突或使用 AlGUI 插件 ABI v" +
                std::to_string(ALG_HOST_API_VERSION) + " 重新编译");
            continue;
        }
        log_out(app, ALG_CONSOLE_INFO,
                "已挂载第三方全平台界面插件 [" + li->name + "]，注册自定义控件 " + std::to_string(reg) + " 个");
    }
}

static alg_rect rect(Val* node) {
    auto* a = yyjson_mut_obj_get(node, "rect");
    auto get = [a](int i) { return static_cast<float>(yyjson_mut_get_num(yyjson_mut_arr_get(a, i))); };
    return {get(0), get(1), get(2), get(3)};
}

// 渲染与多终端尺寸布局

// Ignore the design being edited. Its pending JSON may replace every link.
static eobjparse::universal::InitialPages initial_pages(const IdeApp& app) {
    eobjparse::universal::InitialPages graph;
    const auto& resources = app.project_doc.raw.resource;
    for (const auto& form : resources.forms) {
        if (&form == active_form(app) || !eobjparse::universal::is_page(form)) continue;
        auto* value = eobjparse::universal::layout(resources, form);
        if (!value || !value->decodedValue.text.contains("initialPage")) continue;
        Layout tree(value->decodedValue.text);
        if (!tree.valid()) continue;
        for (const auto& node : tree.nodes()) {
            const auto tag = prop(node.object, "type");
            if (tag == "page_host" || tag == "页面容器")
                graph.link(form.name, prop(node.object, "initialPage"));
        }
    }
    return graph;
}

static void shift_widget_subtree(alg_widget w, float dx, float dy) {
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
        shift_widget_subtree(u.view, dx, dy);
    }
    u.screen_rect.x = want_x;
    u.screen_rect.y = want_y;
    if (u.canvas) alg_widget_invalidate(u.canvas);
}

static bool render(IdeApp& app, std::string json, std::string css, bool force = false) {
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
            // 手机竖屏自适应当前画布高度，完整展示机身、状态栏与底部手势条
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

    // 自由定位容器内将节点 rect 偏移到画布坐标；自动布局容器内保留节点相对宽高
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
        const auto* detail = doc ? alg_decl_diagnostics(doc) : nullptr;
        std::string why = detail && *detail ? detail : "无法刷新窗口，请检查布局和样式";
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
        unit.z_order = static_cast<uint32_t>(total_nodes - ni); // AlGUI 按数组后绘制在上层，反转映射到 0=最顶层
        unit.parent_id = (node.parent_node_index >= 0 && static_cast<size_t>(node.parent_node_index + 1) < u.units.size())
            ? u.units[static_cast<size_t>(node.parent_node_index + 1)].id : 0u;
        unit.name = prop(node.object, "name");
        if (unit.name.empty()) unit.name = node.id;
        if (auto it = ids.find(unit.name); it != ids.end()) unit.id = it->second;
        unit.data_type = type ? type->type_id : 0;
        unit.type_name = type ? type->name : tag;
        // 计算相对于父容器或窗口左上角的坐标（供传统设计器句柄与移动复用）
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

    // 预览只提示当前事件对应的子程序，不运行用户代码。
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

void sync(IdeApp& app) {
    auto& u = app.universal;
    if (!u.surface || u.updating) return;
    auto& raw = app.project_doc.raw;
    const auto* form = active_form(app);
    if (!form) return;
    const auto* layout = eobjparse::universal::layout(raw.resource, *form);
    const auto* style = eobjparse::universal::style(raw.resource, *form);
    if (!layout || !style) { fail(app, "窗口需要布局和样式文本常量"); return; }
    if (u.json != layout->decodedValue.text &&
        !core::sync_universal_form(raw, app.active_form_index, app.sdk_meta)) {
        fail(app, "请检查窗口布局和组件类型");
        return;
    }
    render(app, layout->decodedValue.text, style->decodedValue.text);
}

void mount(IdeApp& app, int32_t tab_index) {
    if (tab_index < 0 || static_cast<size_t>(tab_index) >= app.doc_list.size()) return;
    auto& tab = app.doc_list[tab_index];
    const auto& forms = app.project_doc.raw.resource.forms;
    const size_t index = tab_index == 0 ? 0u : static_cast<size_t>(tab.form_index);
    if (index >= forms.size() || !tab.canvas) return;
    app.universal.canvas = tab.canvas;
    app.fne_host.destroy_all_forms();
    if (app.designer_frame_img) alg_image_destroy(app.designer_frame_img);
    app.designer_frame_img = 0;
    if (app.native_host) alg_widget_set_visible(app.native_host, 0);
    app.form_title = forms[index].name;
    app.active_form_index = tab.form_index = static_cast<int32_t>(index);
    tab.form_id = forms[index].id;
    tab.title = app.form_title + ":1";
    algui_tab_set_page_title(app.doc_tabs, tab_index, tab.title.c_str());

    const alg_widget_class surf_cls{sizeof(alg_widget_class), surface_class, 0, 0, ALG_CURSOR_ARROW, draw_page, nullptr};
    alg_widget_class_register(app.engine, &surf_cls);
    const alg_widget_class ch_cls{sizeof(alg_widget_class), chrome_class, sizeof(UniversalWidgetRef), 0, ALG_CURSOR_ARROW, draw_chrome_proc, nullptr};
    alg_widget_class_register(app.engine, &ch_cls);
    const alg_widget_class tc_cls{sizeof(alg_widget_class), touch_class, sizeof(UniversalWidgetRef), ALG_WCF_INTERACTIVE, ALG_CURSOR_HAND, touch_capture_proc, nullptr};
    alg_widget_class_register(app.engine, &tc_cls);

    // 先隐藏并清空传统 Win32 的 .ui.ez 侧栏，避免切到全平台工程后旧窗口源码栏残留占位
    sync_win32_dsl_panel(app);
    if (tab.page) algui_layout_apply(tab.page);

    auto& u = app.universal;
    auto b = alg_widget_get_bounds(app.universal.canvas);
    u.surface = alg_widget_create_ex(app.universal.canvas, ALGUI_CLASS_SCROLL_VIEW, &b);
    u.overlay = alg_widget_create_ex(app.universal.canvas, "easycore.designer", &b);
    if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(u.overlay))) st->app = &app;
    // 设备框与触屏装饰层（flags=0 不拦截点击）
    u.chrome = alg_widget_create_ex(app.universal.canvas, chrome_class, &b);
    if (auto* ref = static_cast<UniversalWidgetRef*>(alg_widget_user_data(u.chrome))) ref->app = &app;
    // 触屏转译捕获层（仅在 preview && touch_sim 时可见）
    u.touch_layer = alg_widget_create_ex(app.universal.canvas, touch_class, &b);
    if (auto* ref = static_cast<UniversalWidgetRef*>(alg_widget_user_data(u.touch_layer))) ref->app = &app;
    alg_widget_set_visible(u.touch_layer, 0);

    alg_widget_set_clip_children(u.surface, 1);
    create_panel(app);
    // 让 chrome 保持在工具条/源码面板下方、预览画布之上（已创建在 tools/inspector 之前）
    if (!index) set_form0_tab_visible(app, true);
    rebuild_toolbox(app);
    sync(app);
}

void activate(IdeApp& app, int32_t tab_index) {
    if (tab_index < 0 || static_cast<size_t>(tab_index) >= app.doc_list.size()) return;
    sync_win32_dsl_panel(app);
    auto& u = app.universal;
    const auto canvas = app.doc_list[tab_index].canvas;
    if (!canvas || u.updating) return;
    if (u.canvas && canvas != u.canvas && !apply_source(app)) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].canvas == u.canvas) {
                select_doc_tab(app, static_cast<int32_t>(i));
                break;
            }
        }
        return;
    }
    for (const auto& tab : app.doc_list)
        if (tab.key == "code:constants" && tab.dirty) {
            if (!sync_all_code_editors_to_doc(app)) return;
            app.designer_undo.clear();
            break;
        }
    if (canvas != u.canvas) {
        if (u.canvas) for (auto& old : app.doc_list) {
            if (old.canvas != u.canvas) continue;
            old.design_selection.clear();
            for (auto i : current_designer_child_selection(app))
                if (i < u.units.size()) old.design_selection.push_back(u.units[i].id);
            break;
        }
        auto clipboard = std::move(u.clipboard);
        const bool auto_sync = u.auto_sync;
        reset(app);
        u.clipboard = std::move(clipboard);
        u.auto_sync = auto_sync;
        app.selected_live_unit = 0;
        app.selected_live_units.clear();
        mount(app, tab_index);
        for (const auto id : app.doc_list[tab_index].design_selection) {
            const auto it = std::ranges::find(u.units, id, &FneLiveUnit::id);
            if (it != u.units.end()) app.selected_live_units.push_back(static_cast<size_t>(it - u.units.begin()));
        }
        if (!app.selected_live_units.empty()) app.selected_live_unit = app.selected_live_units.front();
    } else sync(app);
    if (app.selected_live_unit >= u.units.size()) {
        app.selected_live_unit = 0;
        app.selected_live_units.clear();
    }
    refresh_prop_target_combo(app, app.selected_live_unit);
    if (app.slot_prop && app.dock) algui::DockPane(app.dock).select(app.slot_prop);
}

void refresh_constants(IdeApp& app) {
    for (auto& tab : app.doc_list) {
        if (tab.key != "code:constants" || !tab.editor) continue;
        const auto constants = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
        int32_t row{};
        algui_code_editor_load_source(tab.editor, constants.c_str(), &row);
        tab.dirty = false;
        tab.unsaved = true;
    }
}

static bool commit_layout(IdeApp& app, const std::string& json, const char* description, const std::string* css,
                          const core::DesignerFormState* restored = nullptr, uint32_t renamed_id = 0,
                          const std::string& new_name = {}) {
    auto& u = app.universal;
    auto* form = active_form(app);
    if (!editable(app) || !form || (!restored && json == u.json && (!css || *css == u.css))) return false;
    if (u.source_dirty) return fail(app, "请先应用或重置源码面板中的修改");
    auto& raw = app.project_doc.raw;
    auto* style = eobjparse::universal::style(raw.resource, *form);
    if (!style || style->decodedValue.text != u.css) return fail(app, "样式常量有未同步的改动");
    auto* layout = eobjparse::universal::layout(raw.resource, *form);
    if (!layout || layout->decodedValue.text != u.json ||
        std::ranges::any_of(app.doc_list, [](const auto& tab) { return tab.key == "code:constants" && tab.dirty; }))
        return fail(app, "布局常量有未同步的改动，请先检查常量表");

    core::DesignerFormState before;
    if (!capture(app, description, before)) return false;
    if (restored) {
        form->units = restored->layout_units;
        form->units.front().name = form->name;
    }
    if (renamed_id) {
        auto it = std::ranges::find(form->units, renamed_id, &eobjparse::sections::FormUnit::id);
        if (it == form->units.end()) return false;
        it->name = new_name;
    }
    // 先同步资源 ID，再构造画布。布局或渲染失败时沿用上一次有效的组件。
    const auto serial = raw.program.allocatedId;
    layout->decodedValue.text = json;
    const bool synced = core::sync_universal_form(raw, app.active_form_index, app.sdk_meta);
    if (!synced || !render(app, json, css ? *css : u.css, restored != nullptr)) {
        form->units = std::move(before.layout_units);
        raw.program.allocatedId = serial;
        layout->decodedValue.text = std::move(before.layout_json);
        return synced ? false : fail(app, "请检查窗口布局和组件类型");
    }
    if (layout->decodedValue.text != before.layout_json) {
        layout->rawBody.clear();
        layout->rawValue.clear();
    }
    if (style->decodedValue.text != u.css) {
        style->decodedValue.text = u.css;
        style->rawBody.clear();
        style->rawValue.clear();
    }
    if (description) push_captured_designer_undo(app, std::move(before));
    app.project_doc.dirty = true;
    mark_active_form_tab_unsaved(app);
    refresh_constants(app);
    return true;
}

bool commit(IdeApp& app, const std::string& json, const char* description, const std::string* css) {
    return commit_layout(app, json, description, css);
}

bool capture(const IdeApp& app, const char* label, core::DesignerFormState& out) {
    const auto* form = active_form(app);
    if (!editable(app) || !form || app.universal.json.empty()) return false;
    out.layout_units = form->units;
    out.layout_json = app.universal.json;
    out.layout_css = app.universal.css;
    if (out.layout_json.contains("initialPage")) {
        for (const auto& f : app.project_doc.raw.resource.forms)
            if (eobjparse::universal::is_page(f) && out.layout_json.contains(f.name))
                out.initial_pages.emplace_back(f.name, f.id);
    }
    out.action_label = label ? label : "";
    for (auto i : current_designer_child_selection(app))
        if (i < app.universal.units.size()) out.selected_ids.push_back(app.universal.units[i].id);
    for (const auto& unit : form->units)
        if (app.locked_unit_ids.contains(unit.id)) out.locked_ids.push_back(unit.id);
    return true;
}

bool restore(IdeApp& app, const core::DesignerFormState& state) {
    if (state.layout_json.empty() || state.layout_units.empty()) return false;
    const auto& forms = app.project_doc.raw.resource.forms;
    std::unordered_map<std::string, std::string> targets;
    for (const auto& [name, id] : state.initial_pages) {
        const auto page = std::ranges::find(forms, id, &eobjparse::sections::Form::id);
        if (page == forms.end()) targets.emplace(name, "");
        else if (name != page->name) targets.emplace(name, page->name);
    }
    std::string updated;
    if (!core::rewrite_initial_pages(state.layout_json, targets, updated)) return false;
    if (!commit_layout(app, updated.empty() ? state.layout_json : updated, nullptr, &state.layout_css, &state))
        return false;
    const auto& units = app.universal.units;
    for (const auto& unit : units) app.locked_unit_ids.erase(unit.id);
    app.locked_unit_ids.insert(state.locked_ids.begin(), state.locked_ids.end());
    std::vector<size_t> selection;
    for (const auto id : state.selected_ids) {
        const auto it = std::ranges::find(units, id, &FneLiveUnit::id);
        if (it != units.end()) selection.push_back(static_cast<size_t>(it - units.begin()));
    }
    select_designer_units(app, std::move(selection));
    return true;
}

void resize(IdeApp& app, int w, int h) {
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    tree.number(tree.window, "width", w);
    tree.number(tree.window, "height", h);
    commit(app, tree.serialize(), nullptr);
}

static void unique_name(Layout& tree, Val* obj, const std::string& tag, const std::string& label) {
    int n = 1;
    auto exists = [&] {
        const auto suffix = std::to_string(n);
        if (tree.find(tag + suffix)) return true;
        return std::ranges::any_of(tree.nodes(), [&](const Node& x) {
            return prop(x.object, "name") == label + suffix || x.id == label + suffix;
        });
    };
    while (exists()) ++n;
    yyjson_mut_obj_remove_key(obj, "id");
    yyjson_mut_obj_remove_key(obj, "command");
    tree.set(obj, "name", label + std::to_string(n));
}

void place(IdeApp& app, uint32_t type, int x, int y, int w, int h) {
    if (!editable(app)) return;
    const auto* meta = app.sdk_meta.find_type_by_id(type);
    if (!meta || component(app, meta->english) != meta) return;
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    auto* node = tree.object();
    const std::string& tag = meta->english;
    tree.set(node, "type", tag);
    unique_name(tree, node, tag, meta->name);
    const std::string nm = prop(node, "name");

    // 由 AlGUI 控件反射元数据生成默认尺寸与默认属性
    alg_widget_class_meta rmeta{};
    if (lookup_widget_meta(app, tag, rmeta)) {
        if ((w <= 48 && h <= 48) || (w == 96 && h == 32 && (rmeta.default_width > 120.f || rmeta.default_height > 44.f))) {
            w = std::lround(rmeta.default_width);
            h = std::lround(rmeta.default_height);
        } else if (rmeta.default_width > 0.f && rmeta.default_width <= 64.f && w > 96) {
            w = std::lround(rmeta.default_width);
            h = std::lround(rmeta.default_height);
        }
        if (rmeta.flags & ALG_CLASS_META_CONTAINER) {
            tree.set(node, "children", tree.array());
        }
        if (rmeta.props && rmeta.prop_count > 0) {
            for (int32_t i = 0; i < rmeta.prop_count; ++i) {
                const auto& pm = rmeta.props[i];
                if (!pm.key_utf8 || !pm.default_utf8) continue;
                const std::string_view key(pm.key_utf8);
                std::string val(pm.default_utf8);
                // 跳过隐式默认项，保持生成的 JSON 精简整洁
                if (key == "onClick" || key == "events" || (key == "visible" && val == "1") || (key == "enabled" && val == "1") ||
                    (key == "layout" && val == "free") || (key == "group" && val == "0")) continue;
                // 展开 "$NAME" 占位符为刚分配的唯一组件名
                for (size_t pos = val.find("$NAME"); pos != std::string::npos; pos = val.find("$NAME", pos + nm.size())) {
                    val.replace(pos, 5, nm);
                }
                if (key.starts_with("style.")) {
                    const std::string css_k(key.substr(6));
                    if (pm.kind == ALG_PROP_BOOL || pm.kind == ALG_PROP_INT || pm.kind == ALG_PROP_DOUBLE) {
                        tree.set_style_num(node, css_k.c_str(), std::strtod(val.c_str(), nullptr));
                    } else if (pm.kind == ALG_PROP_CHOICE) {
                        char* endp = nullptr;
                        const double dn = std::strtod(val.c_str(), &endp);
                        if (endp != val.c_str() && *endp == '\0') tree.set_style_num(node, css_k.c_str(), dn);
                        else tree.set_style_str(node, css_k.c_str(), val);
                    } else {
                        tree.set_style_str(node, css_k.c_str(), val);
                    }
                } else if (pm.kind == ALG_PROP_STRING_LIST && key == "items" && tag == "combo_box") {
                    auto* arr = tree.array();
                    size_t pos = 0;
                    while (pos <= val.size()) {
                        size_t bar = val.find('|', pos);
                        if (bar == std::string::npos) bar = val.size();
                        const auto seg = trim(std::string_view(val).substr(pos, bar - pos));
                        if (!seg.empty()) tree.arr_push_str(arr, seg);
                        if (bar == val.size()) break;
                        pos = bar + 1;
                    }
                    tree.set(node, "items", arr);
                } else if (pm.kind == ALG_PROP_BOOL) {
                    tree.boolean(node, pm.key_utf8, val == "1" || val == "true");
                } else if (pm.kind == ALG_PROP_INT) {
                    tree.number(node, pm.key_utf8, std::atoi(val.c_str()));
                } else if (pm.kind == ALG_PROP_DOUBLE) {
                    tree.real(node, pm.key_utf8, std::strtod(val.c_str(), nullptr));
                } else {
                    tree.set(node, pm.key_utf8, val);
                }
            }
        }
    } else if (edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(meta->state), edk::abi::DataTypeState::Container)) {
        tree.set(node, "children", tree.array());
    }

    w = std::clamp(w, 16, app.form_w);
    h = std::clamp(h, 16, app.form_h);
    tree.rect(node, {float(std::clamp(x, 0, std::max(0, app.form_w - w))),
                     float(std::clamp(y, 0, std::max(0, app.form_h - h))),
                     float(w), float(h)});

    Val* list = tree.children;
    if (const auto* stack = tree.find("easyLayout")) {
        auto* arr = yyjson_mut_obj_get(stack->object, "children");
        if (yyjson_mut_is_arr(arr)) list = arr;
    }
    yyjson_mut_arr_append(list, node);
    if (commit(app, tree.serialize(), "放置组件")) {
        auto& ids = app.universal.ids;
        const auto index = static_cast<size_t>(std::ranges::find(ids, nm) - ids.begin());
        select_designer_units(app, {index});
    }
}

// EDK 元数据驱动的属性读写（零硬编码，支持颜色、布尔、枚举、数值、布局与内联样式）

bool apply_property(IdeApp& app, int row, const std::string& value, uint32_t color_argb) {
    if (!editable(app) || row < 0 || static_cast<size_t>(row) >= app.live_prop_bindings.size()) return false;
    const auto bind = app.live_prop_bindings[static_cast<size_t>(row)];
    if (bind.item.is_readonly || bind.targets.empty()) return false;
    const std::string& prop_key = bind.item.extra_utf8;
    const auto kind = bind.item.kind;
    auto& u = app.universal;
    Layout tree(u.json);
    if (!tree.valid()) return false;

    uint32_t renamed_id = 0;
    std::string renamed_old_name;
    for (auto [i, ignored_idx] : bind.targets) {
        (void)ignored_idx;
        if (i >= u.units.size()) return false;
        const auto* node = (i > 0) ? tree.find(u.ids[i]) : nullptr;
        auto* obj = node ? node->object : tree.window;
        const bool is_window = (node == nullptr);

        const std::string cur_tag = u.tags[i];
        if (prop_key == "name") {
            if (is_window) {
                if (app.active_form_index <= 0) return false;
                std::string error;
                if (apply_rename_form(app, app.active_form_index, value, &error)) return true;
                return fail(app, error);
            }
            if (!identifier(value) || bind.targets.size() > 1 ||
                std::ranges::any_of(u.units, [&](const auto& other) { return other.id != u.units[i].id && other.name == value; }))
                return fail(app, "组件名称无效或重复");
            renamed_old_name = u.units[i].name;
            tree.set(obj, "name", value);
            renamed_id = u.units[i].id;
        } else if ((is_window || cur_tag == "page_host") && prop_key == "initialPage") {
            if (value.empty() || value == "(无)") {
                tree.remove(obj, "initialPage");
            } else {
                const auto& forms = app.project_doc.raw.resource.forms;
                if (std::ranges::none_of(forms, [&](const auto& f) {
                        return f.name == value && eobjparse::universal::is_page(f);
                    })) return fail(app, "请先在项目中新建页面");
                tree.set(obj, "initialPage", value);
            }
        } else if (prop_key == "left" || prop_key == "top" || prop_key == "width" || prop_key == "height") {
            int n{};
            auto parsed = std::from_chars(value.data(), value.data() + value.size(), n);
            const bool is_size = (prop_key == "width" || prop_key == "height");
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
                n < (is_size ? (is_window ? 80 : 1) : 0) || n > 8192)
                return fail(app, "请输入有效的位置或尺寸");
            if (is_window) {
                tree.number(obj, prop_key.c_str(), n);
            } else {
                auto r = rect(obj);
                if (prop_key == "left") r.x = float(n);
                else if (prop_key == "top") r.y = float(n);
                else if (prop_key == "width") r.w = float(n);
                else r.h = float(n);
                tree.rect(obj, r);
            }
        } else if (prop_key == "layout") {
            tree.set_layout_mode(obj, is_window, layout_zh_to_mode(value));
        } else if (prop_key == "lunar-year" || prop_key == "lunar-month" ||
                   prop_key == "lunar-day" || prop_key == "lunar-leap") {
            if (u.units[i].widget != 0) {
                std::string raw_v = value;
                if (prop_key == "lunar-leap") {
                    raw_v = (value == "真" || value == "1" || value == "true") ? "1" : "0";
                }
                if (alg_widget_set_prop(u.units[i].widget, prop_key.c_str(), raw_v.c_str())) {
                    char dbuf[32] = {};
                    const int32_t dn = alg_widget_get_prop(u.units[i].widget, "date", dbuf, sizeof(dbuf));
                    if (dn > 0) tree.set(obj, "date", std::string(dbuf, static_cast<size_t>(std::min<int32_t>(dn, 31))));
                }
            }
        } else if (prop_key == "title" || prop_key == "text" || prop_key == "class") {
            const char* json_key = (is_window && prop_key == "text") ? "title" : prop_key.c_str();
            if (value.empty() && prop_key == "class") tree.remove(obj, "class");
            else tree.set(obj, json_key, value);
        } else if (prop_key == "items" && cur_tag == "combo_box") {
            auto* arr = tree.array();
            size_t pos = 0;
            while (pos <= value.size()) {
                size_t end = value.find_first_of("|\n", pos);
                if (end == value.npos) end = value.size();
                const auto seg = trim(std::string_view(value).substr(pos, end - pos));
                if (!seg.empty()) tree.arr_push_str(arr, seg);
                if (end == value.size()) break;
                pos = end + 1;
            }
            tree.set(obj, "items", arr);
        } else if (prop_key.starts_with("style.")) {
            const std::string css_key = prop_key.substr(6);
            if (kind == edk::abi::PropertyKind::Color || kind == edk::abi::PropertyKind::ColorBack ||
                kind == edk::abi::PropertyKind::ColorTrans) {
                if (color_argb == ALGUI_PROP_COLOR_DEFAULT || color_argb == ALGUI_PROP_COLOR_UNSET ||
                    value == "默认" || value == "(默认 / 继承CSS)" || value.empty()) {
                    tree.remove_style(obj, css_key.c_str());
                } else {
                    tree.set_style_str(obj, css_key.c_str(), format_rgb_hex(color_argb & 0x00FFFFFFu));
                }
            } else if (kind == edk::abi::PropertyKind::Bool) {
                const bool on = (value == "真" || value == "1" || value == "true");
                tree.set_style_num(obj, css_key.c_str(), on ? 1.0 : 0.0);
            } else if (kind == edk::abi::PropertyKind::Int || kind == edk::abi::PropertyKind::Double) {
                if (value.empty()) {
                    tree.remove_style(obj, css_key.c_str());
                } else {
                    char* end = nullptr;
                    const double d = std::strtod(value.c_str(), &end);
                    if (end == value.c_str() || *end != '\0') return fail(app, "请输入有效数值");
                    tree.set_style_num(obj, css_key.c_str(), d);
                }
            } else if (kind == edk::abi::PropertyKind::PickText) {
                const std::string mapped = choice_to_value(app, cur_tag, prop_key, value);
                char* end = nullptr;
                const double d = std::strtod(mapped.c_str(), &end);
                if (end != mapped.c_str() && *end == '\0') tree.set_style_num(obj, css_key.c_str(), d);
                else tree.set_style_str(obj, css_key.c_str(), mapped);
            } else {
                tree.set_style_str(obj, css_key.c_str(), value);
            }
        } else if (kind == edk::abi::PropertyKind::Color || kind == edk::abi::PropertyKind::ColorBack ||
                   kind == edk::abi::PropertyKind::ColorTrans) {
            if (color_argb == ALGUI_PROP_COLOR_DEFAULT || color_argb == ALGUI_PROP_COLOR_UNSET ||
                value == "默认" || value == "(默认 / 继承CSS)" || value.empty()) {
                tree.remove(obj, prop_key.c_str());
            } else {
                tree.set(obj, prop_key.c_str(), format_rgb_hex(color_argb & 0x00FFFFFFu));
            }
        } else if (kind == edk::abi::PropertyKind::Bool) {
            const bool on = (value == "真" || value == "1" || value == "true");
            tree.boolean(obj, prop_key.c_str(), on);
        } else if (kind == edk::abi::PropertyKind::Int) {
            int n{};
            auto parsed = std::from_chars(value.data(), value.data() + value.size(), n);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
                return fail(app, "请输入有效整数");
            if ((is_window || cur_tag == "page_host") && prop_key == "duration" && (n < 0 || n > 5000))
                return fail(app, "动效时长须在 0 到 5000 毫秒之间");
            tree.number(obj, prop_key.c_str(), n);
        } else if (kind == edk::abi::PropertyKind::Double) {
            char* end = nullptr;
            const double d = std::strtod(value.c_str(), &end);
            if (end == value.c_str() || *end != '\0') return fail(app, "请输入有效数值");
            tree.real(obj, prop_key.c_str(), d);
        } else if (kind == edk::abi::PropertyKind::PickText) {
            const auto tag = is_window && prop_key == "transition" ? "page_host" : cur_tag;
            tree.set(obj, prop_key.c_str(), choice_to_value(app, tag, prop_key, value));
        } else {
            tree.set(obj, prop_key.c_str(), value);
        }
    }

    if (!commit_layout(app, tree.serialize(), "修改属性", nullptr, nullptr, renamed_id, value)) return false;
    if (renamed_id) {
        if (app.active_form_index >= 0 && !renamed_old_name.empty() && renamed_old_name != value) {
            (void)synchronize_renamed_form_unit(
                app, static_cast<size_t>(app.active_form_index), renamed_id, renamed_old_name, value);
        }
        refresh_prop_target_combo(app, app.selected_live_unit);
        refresh_prop_event_combo(app);
    }
    else populate_fne_property_grid(app, app.selected_live_unit);
    refresh_locate_toolbar(app);
    return true;
}

bool erase(IdeApp& app) {
    if (!editable(app)) return false;
    auto& u = app.universal;
    Layout tree(u.json);
    auto items = current_designer_child_selection(app);
    if (!tree.valid() || items.empty()) return false;
    std::ranges::sort(items, std::greater<>{});
    for (const auto i : items) {
        if (is_designer_unit_locked(app, i)) continue;
        if (const auto* node = tree.find(u.ids[i])) yyjson_mut_arr_remove(node->siblings, node->index);
    }
    if (!commit(app, tree.serialize(), "删除组件")) return false;
    select_designer_units(app, {});
    return true;
}

bool set_zorder(IdeApp& app, const std::vector<size_t>& unit_indices, bool bring_to_front) {
    if (!editable(app) || unit_indices.empty()) return false;
    auto& u = app.universal;
    Layout tree(u.json);
    if (!tree.valid()) return false;

    std::vector<std::string> selected_node_ids;
    std::unordered_map<yyjson_mut_val*, std::vector<std::pair<size_t, yyjson_mut_val*>>> by_siblings;
    for (size_t idx : unit_indices) {
        if (idx == 0 || idx >= u.ids.size() || is_designer_unit_locked(app, idx)) continue;
        const std::string& nid = u.ids[idx];
        if (nid.empty()) continue;
        if (std::find(selected_node_ids.begin(), selected_node_ids.end(), nid) != selected_node_ids.end()) continue;
        if (auto* node = tree.find(nid); node && node->siblings && node->object) {
            selected_node_ids.push_back(nid);
            by_siblings[node->siblings].emplace_back(node->index, node->object);
        }
    }
    if (by_siblings.empty()) return false;

    bool changed = false;
    for (auto& [siblings, group] : by_siblings) {
        const size_t n = yyjson_mut_arr_size(siblings);
        if (n <= 1 || group.size() >= n) continue;
        // 升序保留相对顺序；倒序移除确保索引不漂移
        std::sort(group.begin(), group.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<yyjson_mut_val*> moved;
        moved.reserve(group.size());
        for (const auto& [_, obj] : group) moved.push_back(obj);
        for (auto it = group.rbegin(); it != group.rend(); ++it) {
            (void)yyjson_mut_arr_remove(siblings, it->first);
        }
        if (bring_to_front) {
            // AlGUI 画家顺序：数组末尾绘制在最顶层
            for (yyjson_mut_val* obj : moved) (void)yyjson_mut_arr_append(siblings, obj);
        } else {
            // 数组开头绘制在最底层，逆序 prepend 保持多选相对顺序
            for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
                (void)yyjson_mut_arr_prepend(siblings, *it);
            }
        }
        changed = true;
    }
    if (!changed) return true; // 已经在最顶层/最底层，无需重复提交
    // 撤销快照由上层 reorder_selected_designer_units_zorder 统一压栈，避免重复入栈
    if (!commit(app, tree.serialize(), nullptr)) return false;

    std::vector<size_t> new_sel;
    for (const auto& nid : selected_node_ids) {
        for (size_t i = 1; i < u.ids.size(); ++i) {
            if (u.ids[i] == nid) { new_sel.push_back(i); break; }
        }
    }
    if (!new_sel.empty()) select_designer_units(app, std::move(new_sel));
    return true;
}

bool copy(IdeApp& app, bool cut) {
    auto& u = app.universal;
    auto items = current_designer_child_selection(app);
    if (items.size() != 1) return fail(app, "请单选要复制的组件");
    Layout tree(u.json);
    auto* node = tree.find(u.ids[items.front()]);
    if (!node || yyjson_mut_arr_size(yyjson_mut_obj_get(node->object, "children"))) return false;
    std::unique_ptr<char, decltype(&std::free)> text(yyjson_mut_val_write(node->object, 0, nullptr), std::free);
    if (!text) return false;
    u.clipboard = text.get();
    return !cut || erase(app);
}

bool paste(IdeApp& app) {
    auto& u = app.universal;
    if (!editable(app) || u.clipboard.empty()) return false;
    Layout tree(u.json);
    Layout from("{\"window\":{\"children\":[" + u.clipboard + "]}}");
    if (!tree.valid() || !from.valid() || from.nodes().empty()) return false;
    auto* item = tree.clone(from.nodes().front().object);
    auto tag = prop(item, "type");
    auto* meta = component(app, tag);
    if (!meta) return false;
    const std::string orig_name = prop(item, "name");
    auto name_taken = [&](const std::string& cand) {
        if (cand.empty() || tree.find(cand)) return true;
        return std::ranges::any_of(tree.nodes(), [&](const Node& x) {
            return prop(x.object, "name") == cand || x.id == cand;
        });
    };
    if (!orig_name.empty() && !name_taken(orig_name)) {
        yyjson_mut_obj_remove_key(item, "id");
        yyjson_mut_obj_remove_key(item, "command");
        tree.set(item, "name", orig_name);
    } else {
        std::string base = orig_name;
        while (!base.empty() && base.back() >= '0' && base.back() <= '9') base.pop_back();
        unique_name(tree, item, tag, base.empty() ? meta->name : base);
    }
    auto r = rect(item);
    r.x += 12; r.y += 12;
    tree.rect(item, r);
    yyjson_mut_arr_append(tree.children, item);
    if (!commit(app, tree.serialize(), "粘贴组件")) return false;
    select_designer_units(app, {u.units.size() - 1});
    return true;
}

bool capture_selected_preset(IdeApp& app, core::WidgetPresetItem& out_preset, std::string& out_error) {
    out_error.clear();
    if (!using_universal(app)) {
        out_error = "请先在全平台窗体设计器中打开窗体并选中组件";
        return false;
    }
    auto& u = app.universal;
    auto items = current_designer_child_selection(app);
    if (items.size() != 1) {
        out_error = "请单选一个要收藏为模板的组件";
        return false;
    }
    Layout tree(u.json);
    auto* node = tree.find(u.ids[items.front()]);
    if (!node || !node->object) {
        out_error = "无法定位选中组件的 JSON 定义";
        return false;
    }
    std::unique_ptr<char, decltype(&std::free)> text(yyjson_mut_val_write(node->object, 0, nullptr), std::free);
    if (!text) {
        out_error = "序列化组件模板 JSON 失败";
        return false;
    }
    const auto tag = prop(node->object, "type");
    const auto r = rect(node->object);
    out_preset = core::WidgetPresetItem{};
    out_preset.widget_type = tag;
    out_preset.name = u.units[items.front()].name;
    out_preset.category = "我的收藏";
    out_preset.width = std::max<int32_t>(16, r.w);
    out_preset.height = std::max<int32_t>(16, r.h);
    out_preset.json_snippet = text.get();
    return true;
}

bool insert_preset(IdeApp& app, const core::WidgetPresetItem& preset, std::string& out_error) {
    out_error.clear();
    if (!using_universal(app) || !editable(app)) {
        out_error = "当前未处于可编辑的全平台窗体设计器中";
        return false;
    }
    auto& u = app.universal;
    Layout tree(u.json);
    Layout from("{\"window\":{\"children\":[" + preset.json_snippet + "]}}");
    if (!tree.valid() || !from.valid() || from.nodes().empty()) {
        out_error = "组件模板 JSON 片段无效";
        return false;
    }
    auto* item = tree.clone(from.nodes().front().object);
    const auto tag = prop(item, "type");
    auto* meta = component(app, tag);
    unique_name(tree, item, tag, meta ? meta->name : preset.name);
    auto r = rect(item);
    if (r.w < 16) r.w = std::max<int32_t>(16, preset.width);
    if (r.h < 16) r.h = std::max<int32_t>(16, preset.height);
    const int offset = static_cast<int>(u.units.size() % 8) * 14;
    r.x = 24 + offset;
    r.y = 24 + offset;
    tree.rect(item, r);
    yyjson_mut_arr_append(tree.children, item);

    const std::string* css_ptr = nullptr;
    std::string merged_css;
    if (!preset.style_css.empty() && u.css.find(preset.style_css) == std::string::npos) {
        merged_css = u.css;
        if (!merged_css.empty() && merged_css.back() != '\n') merged_css.push_back('\n');
        merged_css += preset.style_css;
        css_ptr = &merged_css;
    }
    if (!commit(app, tree.serialize(), "置入收藏组件模板", css_ptr)) {
        out_error = "置入组件模板失败";
        return false;
    }
    select_designer_units(app, {u.units.size() - 1});
    return true;
}

void set_window_layout(IdeApp& app, const std::string& mode) {
    if (!editable(app)) return;
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    tree.set_layout_mode(tree.window, true, mode);
    if (commit(app, tree.serialize(), "切换布局方式")) {
        populate_fne_property_grid(app, app.selected_live_unit);
    }
}

void arrange(IdeApp& app) {
    if (!editable(app)) return;
    open_universal_designer(app);
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    const std::string cur = layout_mode_of(tree.window, true);
    std::string next = "column";
    if (cur == "column") next = "row";
    else if (cur == "row") next = "grid";
    else if (cur == "grid") next = "free";
    set_window_layout(app, next);
    show_ide_toast(app, std::string("窗口布局已切换为：") + layout_mode_to_zh(next));
}

void toggle_touch_sim(IdeApp& app) {
    if (!using_universal(app)) { show_ide_toast(app, "请先打开全平台程序"); return; }
    auto& u = app.universal;
    if (!u.preview) {
        u.touch_sim = true;
        preview(app, 2); // 设计态点「触屏」直接进入手机竖屏触屏预览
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
    // 手机竖屏/横屏/平板预览自动开启触屏模拟；切回桌面默认鼠标交互
    if (device >= 2) u.touch_sim = true;
    else if (device == 1) u.touch_sim = false;
    else u.touch_sim = false;
    u.touch_hover = false;
    u.touch_down = false;
    disarm_toolbox_tool(app, true);
    if (u.surface) render(app, u.json, u.css, true);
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

bool designer_properties(IdeApp& app, size_t index, std::vector<FnePropertyItem>& out) {
    if (!using_universal(app)) return app.fne_host.read_unit_properties(index, out);
    using namespace universal;
    namespace abi = edk::abi;
    auto& u = app.universal;
    if (index >= u.units.size()) return false;
    const auto& item = u.units[index];
    Layout tree(u.json);
    if (!tree.valid()) return false;
    const bool ro = !editable(app);

    int32_t seq = 0;
    auto push = [&](const char* name, std::string key, abi::PropertyKind kind,
                    std::string val, std::string desc = {}, bool readonly = false,
                    uint16_t state = 0, std::vector<std::string> choices = {},
                    uint32_t color_argb = ALGUI_PROP_COLOR_DEFAULT) {
        auto& p = out.emplace_back();
        p.index = seq++;
        p.kind = kind;
        p.state = state;
        p.name = name;
        p.description = std::move(desc);
        p.value_utf8 = std::move(val);
        p.color_argb = color_argb;
        p.choices = std::move(choices);
        p.is_readonly = readonly || ro;
        p.extra_utf8 = std::move(key);
    };

    constexpr uint16_t kGroup = static_cast<uint16_t>(abi::PropertyState::GroupLine);

    // The implicit window host and explicit hosts use the same FNE properties.
    auto navigation = [](std::string_view key) {
        return key == "initialPage" || key == "autoBack" || key == "transition" ||
               key == "duration" || key == "cachePages" || key == "swipeBack";
    };
    auto push_navigation = [&](Val* obj) {
        const auto* host = component(app, "page_host");
        if (!host) return;
        for (const auto& p : host->properties) {
            const auto& key = p.english;
            if (!navigation(key)) continue;
            const auto kind = static_cast<abi::PropertyKind>(p.prop_kind);
            auto value = prop_any(obj, key.c_str());
            if (key == "initialPage") {
                std::vector<std::string> choices{"(无)"};
                const auto* model = active_form(app);
                std::unordered_map<std::string, std::string> blocked;
                if (model && eobjparse::universal::is_page(*model))
                    blocked = initial_pages(app).ancestors(model->name);
                for (const auto& form : app.project_doc.raw.resource.forms)
                    if (eobjparse::universal::is_page(form) && !blocked.contains(form.name)) choices.push_back(form.name);
                push(p.name.c_str(), key, abi::PropertyKind::PickText, value.empty() ? "(无)" : value,
                     "使用插入菜单新建页面，然后在这里选择初始页面", false, kGroup, std::move(choices));
                continue;
            }
            if (const auto* meta = find_reflected_prop(app, "page_host", key);
                value.empty() && meta && meta->default_utf8) value = meta->default_utf8;
            if (kind == abi::PropertyKind::Bool) value = (value == "1" || value == "true") ? "真" : "假";
            std::vector<std::string> opts = p.pick_options;
            if (kind == abi::PropertyKind::PickText) {
                value = choice_to_label(app, "page_host", key, value);
                if (opts.empty()) {
                    if (const auto* meta = find_reflected_prop(app, "page_host", key);
                        meta && meta->choices_utf8 && *meta->choices_utf8) {
                        std::string_view ch(meta->choices_utf8);
                        size_t pos = 0;
                        while (pos <= ch.size()) {
                            size_t bar = ch.find('|', pos);
                            if (bar == std::string_view::npos) bar = ch.size();
                            const std::string_view item = ch.substr(pos, bar - pos);
                            const size_t eq = item.find('=');
                            const std::string_view lbl = (eq == std::string_view::npos) ? item : item.substr(0, eq);
                            if (!lbl.empty()) opts.emplace_back(lbl);
                            if (bar == ch.size()) break;
                            pos = bar + 1;
                        }
                    }
                }
            }
            push(p.name.c_str(), key, kind, std::move(value), p.explain, false, p.prop_state, std::move(opts));
        }
    };

    if (index == 0) {
        const auto* model = active_form(app);
        const bool page = model && eobjparse::universal::is_page(*model);
        const std::string mode = layout_mode_of(tree.window, true);
        push("名称", "name", abi::PropertyKind::Text, item.name, page ? "页面名称" : "窗口名称", app.active_form_index == 0);
        if (!page) push("标题", "title", abi::PropertyKind::Text, prop(tree.window, "title"), "桌面窗口标题栏文字");
        push("宽度", "width", abi::PropertyKind::Int, std::to_string(item.width), page ? "页面设计宽度" : "桌面窗口默认逻辑宽度");
        push("高度", "height", abi::PropertyKind::Int, std::to_string(item.height), page ? "页面设计高度" : "桌面窗口默认逻辑高度");
        if (!page) push_navigation(tree.window);

        push("布局方式", "layout", abi::PropertyKind::PickText, layout_mode_to_zh(mode),
             "选择窗口子组件排布方式：自由定位 / 纵向 / 横向 / 网格 / 锚点", false, kGroup,
             {"自由定位", "纵向排列", "横向排列", "网格布局", "锚点停靠"});
        if (mode != "free") {
            push("子项间距", "style.gap", abi::PropertyKind::Int, style_val(tree.window, "gap"), "子组件间距（像素）");
            push("内边距", "style.padding", abi::PropertyKind::Text, style_val(tree.window, "padding"), "窗口四周留白（如 14 或 12 16）");
            if (mode == "column" || mode == "row") {
                push("主轴对齐", "style.justify-content", abi::PropertyKind::PickText,
                     choice_to_label(app, "window", "style.justify-content", style_val(tree.window, "justify-content")),
                     "主轴方向对齐方式", false, 0, {"起始", "居中", "末尾", "两端分散", "均匀分布"});
                push("交叉对齐", "style.align-items", abi::PropertyKind::PickText,
                     choice_to_label(app, "window", "style.align-items", style_val(tree.window, "align-items")),
                     "交叉轴方向对齐方式", false, 0, {"拉伸", "起始", "居中", "末尾"});
                push("允许换行", "style.flex-wrap", abi::PropertyKind::PickText,
                     choice_to_label(app, "window", "style.flex-wrap", style_val(tree.window, "flex-wrap")),
                     "子项超宽时是否自动换行", false, 0, {"不换行", "换行"});
            }
            if (mode == "grid") {
                push("网格列数", "style.grid-columns", abi::PropertyKind::Int,
                     style_val(tree.window, "grid-columns").empty() ? "2" : style_val(tree.window, "grid-columns"),
                     "网格每行列数");
            }
        }
        uint32_t bg_rgb = ALGUI_PROP_COLOR_DEFAULT;
        const std::string bg_css = style_val(tree.window, "background-color");
        const bool has_bg = parse_css_color_rgb(bg_css, bg_rgb);
        push("背景颜色", "style.background-color", abi::PropertyKind::ColorBack,
             has_bg ? bg_css : "(默认 / 继承CSS)", "窗口背景颜色（默认继承样式表）",
             false, kGroup, {}, has_bg ? bg_rgb : ALGUI_PROP_COLOR_DEFAULT);
        push("样式类", "class", abi::PropertyKind::Text, prop(tree.window, "class"), "匹配 CSS 样式表的类名");
        return true;
    }

    const auto* node = tree.find(u.ids[index]);
    if (!node) return false;
    const std::string parent_mode = tree.parent_layout_of(node);
    const bool auto_pos = (parent_mode == "column" || parent_mode == "row" || parent_mode == "grid");
    const std::string self_layout = layout_mode_of(node->object, false);

    // 1. 名称与几何坐标（根据父容器布局方式自适应只读/可编辑）
    push("名称", "name", abi::PropertyKind::Text, item.name, "代码中引用该组件与命名事件的唯一标识符");
    push(auto_pos ? "左边 (自动)" : "左边", "left", abi::PropertyKind::Int, std::to_string(item.left),
         auto_pos ? "由父容器自动布局计算" : "组件左边界坐标（像素）", auto_pos);
    push(auto_pos ? "顶边 (自动)" : "顶边", "top", abi::PropertyKind::Int, std::to_string(item.top),
         auto_pos ? "由父容器自动布局计算" : "组件顶边界坐标（像素）", auto_pos);
    push("宽度", "width", abi::PropertyKind::Int, std::to_string(item.width), "组件宽度（像素）");
    push("高度", "height", abi::PropertyKind::Int, std::to_string(item.height), "组件高度（像素）");

    const std::string node_tag = prop(node->object, "type");
    const auto* type = app.sdk_meta.find_type_by_id(item.data_type);
    if (!type) return true;
    if (type->english == "page_host") push_navigation(node->object);
    for (const auto& pm : type->properties) {
        if (pm.is_element || pm.english == "name" || pm.english == "onClick" || pm.english.starts_with("event.")) continue;
        const std::string& key = pm.english;
        if (type->english == "page_host" && navigation(key)) continue;
        // 仅在父容器是弹性/网格布局时展示 flex-grow / align-self，保持属性表精炼
        if (!auto_pos && (key == "style.flex-grow" || key == "style.align-self")) continue;
        // 容器非自动布局时隐藏主轴/交叉对齐/网格列数
        if (self_layout == "free" && (key == "style.gap" || key == "style.justify-content" ||
            key == "style.align-items" || key == "style.flex-wrap" || key == "style.grid-columns")) continue;
        if (self_layout != "grid" && key == "style.grid-columns") continue;

        const auto kind = static_cast<abi::PropertyKind>(pm.prop_kind);
        std::string disp;
        uint32_t col_argb = ALGUI_PROP_COLOR_DEFAULT;

        if (key == "layout") {
            disp = layout_mode_to_zh(self_layout);
        } else if (key == "items") {
            auto* arr = yyjson_mut_obj_get(node->object, "items");
            if (yyjson_mut_is_arr(arr)) {
                size_t ai, ac;
                Val* elem;
                yyjson_mut_arr_foreach(arr, ai, ac, elem) {
                    if (const char* s = yyjson_mut_get_str(elem)) {
                        if (!disp.empty()) disp += "|";
                        disp += s;
                    }
                }
            } else {
                disp = prop_any(node->object, "items");
            }
        } else if (key.starts_with("style.")) {
            const std::string css_key = key.substr(6);
            const std::string raw = style_val(node->object, css_key.c_str());
            if (kind == abi::PropertyKind::Color || kind == abi::PropertyKind::ColorBack ||
                kind == abi::PropertyKind::ColorTrans) {
                uint32_t rgb = 0;
                if (parse_css_color_rgb(raw, rgb)) {
                    col_argb = rgb;
                    disp = raw;
                } else {
                    col_argb = ALGUI_PROP_COLOR_DEFAULT;
                    disp = "(默认 / 继承CSS)";
                }
            } else if (kind == abi::PropertyKind::Bool) {
                const alg_prop_meta* rp = find_reflected_prop(app, node_tag, key);
                const bool def_on = (rp && rp->default_utf8 && std::string_view(rp->default_utf8) == "1");
                const bool on = raw.empty() ? def_on : (raw != "0" && raw != "false");
                disp = on ? "真" : "假";
            } else if (kind == abi::PropertyKind::PickText) {
                disp = choice_to_label(app, node_tag, key, raw);
            } else {
                disp = raw;
            }
        } else if (kind == abi::PropertyKind::Color || kind == abi::PropertyKind::ColorBack ||
                   kind == abi::PropertyKind::ColorTrans) {
            const std::string raw = prop(node->object, key.c_str());
            uint32_t rgb = 0;
            if (parse_css_color_rgb(raw, rgb)) {
                col_argb = rgb;
                disp = raw;
            } else {
                col_argb = ALGUI_PROP_COLOR_DEFAULT;
                disp = "(默认 / 继承CSS)";
            }
        } else if (kind == abi::PropertyKind::Bool) {
            const alg_prop_meta* rp = find_reflected_prop(app, node_tag, key);
            const bool def_on = (rp && rp->default_utf8 && std::string_view(rp->default_utf8) == "1") ||
                                (key == "visible" || key == "enabled");
            disp = prop_bool(node->object, key.c_str(), def_on) ? "真" : "假";
        } else if (kind == abi::PropertyKind::PickText) {
            disp = choice_to_label(app, node_tag, key, prop_any(node->object, key.c_str()));
        } else {
            disp = prop_any(node->object, key.c_str());
        }

        const bool is_ro = abi::HasFlag(static_cast<abi::PropertyState>(pm.prop_state), abi::PropertyState::ReadOnly);
        const bool is_lunar_derived = (key == "lunar-year" || key == "lunar-month" || key == "lunar-day" ||
                                       key == "lunar-leap" || key == "format-text" || key == "date");
        if (item.widget != 0 && (is_ro || (is_lunar_derived && !yyjson_mut_obj_get(node->object, key.c_str())))) {
            char lbuf[256] = {};
            const int32_t ln = alg_widget_get_prop(item.widget, key.c_str(), lbuf, static_cast<int32_t>(sizeof(lbuf)));
            if (ln >= 0) {
                const std::string live_val(lbuf, static_cast<size_t>(std::min<int32_t>(ln, 255)));
                if (kind == abi::PropertyKind::Bool) {
                    disp = (live_val == "1" || live_val == "true" || live_val == "真") ? "真" : "假";
                } else {
                    disp = live_val;
                }
            }
        }
        push(pm.name.c_str(), key, kind, std::move(disp), pm.explain, is_ro, pm.prop_state, pm.pick_options, col_argb);
    }
    return true;
}

bool designer_move(IdeApp& app, size_t index, int x, int y, int w, int h) {
    if (!using_universal(app)) return app.fne_host.move_unit(index, x, y, w, h);
    auto& u = app.universal;
    if (!index || index >= u.ids.size()) return false;
    universal::Layout tree(u.json);
    auto* node = tree.find(u.ids[index]);
    if (!node) return false;
    tree.rect(node->object, {float(x), float(y), float(w), float(h)});
    return universal::commit(app, tree.serialize(), nullptr);
}
} // namespace easycore_ide
