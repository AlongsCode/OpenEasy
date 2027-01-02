#include "ide_chrome_internal.hpp"
#include "ide_designer_provider.hpp"

#include <algorithm>
#include <cmath>
#include <new>

namespace easycore_ide {

// ---- VS 2026 非模态代码页查找/替换浮动卡片（挂于根容器置顶，不阻塞代码编辑） ------
namespace {

constexpr uint32_t kFindBarMagic = 0x45434642u; // 'ECFB'

struct FindBarWidgetState {
    uint32_t magic = 0;
    IdeApp*  app = nullptr;
};

alg_rect resolve_find_bar_anchor(const IdeApp& app) {
    if (alg_widget ed = app.active_code_editor()) {
        if (alg_widget_is_visible(ed)) {
            const alg_rect eb = alg_widget_get_bounds(ed);
            if (eb.w > 80.0f && eb.h > 40.0f) return eb;
        }
    }
    if (app.doc_tabs && alg_widget_is_visible(app.doc_tabs)) {
        const alg_rect tb = alg_widget_get_bounds(app.doc_tabs);
        if (tb.w > 80.0f && tb.h > 80.0f) {
            return {tb.x, tb.y + 52.0f, tb.w, std::max(40.0f, tb.h - 52.0f)};
        }
    }
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) {
            const alg_rect rb = alg_widget_get_bounds(root);
            return {rb.x, rb.y + 84.0f, rb.w, std::max(40.0f, rb.h - 108.0f)};
        }
    }
    return {0.0f, 0.0f, 800.0f, 600.0f};
}

int32_t ALG_CALL find_bar_proc(alg_widget self, int32_t event,
                               const alg_widget_event_info* info, void*) {
    auto* st = static_cast<FindBarWidgetState*>(alg_widget_user_data(self));
    if (!st) return 0;
    if (event == ALG_WE_INIT) {
        new (st) FindBarWidgetState{};
        st->magic = kFindBarMagic;
        return 1;
    }
    if (event == ALG_WE_DESTROY) {
        st->~FindBarWidgetState();
        return 1;
    }
    if (st->magic != kFindBarMagic || !st->app) return 0;
    IdeApp& app = *st->app;
    auto& fb = app.find_bar;

    if (event == ALG_WE_TICK) {
        if (!fb.visible) return 0;
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t active = alg_spring_step(&fb.slide_spring, dt);
        layout_ide_find_bar(app);
        if (app.window) {
            if (alg_widget root = alg_window_root(app.window)) alg_widget_invalidate(root);
        }
        if (active) alg_widget_request_frame(self, 16.0f);
        return active;
    }
    if (event == ALG_WE_POINTER_DOWN || event == ALG_WE_POINTER_DOWN_RIGHT) {
        return 1;
    }
    if (event == ALG_WE_PAINT && info && info->canvas) {
        if (!fb.visible) return 1;
        if (!fb.has_styled || fb.styled_light != app.light_theme) {
            style_ide_find_bar(app);
        }
        const alg_rect anchor = resolve_find_bar_anchor(app);
        if (std::fabs(anchor.x - fb.last_anchor.x) > 0.5f ||
            std::fabs(anchor.y - fb.last_anchor.y) > 0.5f ||
            std::fabs(anchor.w - fb.last_anchor.w) > 0.5f ||
            std::fabs(anchor.h - fb.last_anchor.h) > 0.5f) {
            layout_ide_find_bar(app);
        }
        auto* cv = info->canvas;
        const alg_rect b = alg_widget_get_bounds(self);
        const bool lt = app.light_theme;
        const float t = std::clamp(fb.slide_spring.value, 0.0f, 1.0f);
        const uint8_t sh_a = static_cast<uint8_t>(std::lround((lt ? 44.0f : 124.0f) * t));
        if (sh_a > 2u) {
            alg_canvas_draw_round_rect_shadow(cv, &b, 8.0f, 0.0f, 5.0f, 12.0f, 0.0f,
                                              alg_color{0, 0, 0, sh_a});
        }
        const alg_color card_bg = lt ? alg_color{252, 252, 255, 254} : alg_color{37, 37, 42, 252};
        const alg_color border = lt ? alg_color{204, 208, 222, 255} : alg_color{74, 76, 86, 255};
        const alg_color accent = lt ? alg_color{104, 88, 224, 220} : alg_color{145, 132, 238, 225};
        alg_canvas_fill_round_rect(cv, &b, 8.0f, card_bg);
        alg_canvas_stroke_round_rect(cv, &b, 8.0f, border, 1.0f);

        // 左侧柔和 VS 2026 主题色竖条指示器
        const alg_rect rail{b.x + 3.0f, b.y + 7.0f, 3.0f, std::max(8.0f, b.h - 14.0f)};
        alg_canvas_fill_round_rect(cv, &rail, 1.5f, accent);

        // 第一行选项按钮与导航按钮之间的细分隔线
        if (fb.btn_prev) {
            const alg_rect pb = alg_widget_get_bounds(fb.btn_prev);
            const alg_rect div{pb.x - 4.0f, b.y + 13.0f, 1.0f, 16.0f};
            alg_canvas_fill_rect(cv, &div, lt ? alg_color{218, 220, 230, 255} : alg_color{64, 66, 76, 255});
        }
        return 1;
    }
    return 0;
}

void ensure_find_bar_class_registered(alg_engine engine) {
    static bool registered = false;
    if (registered || !engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = "easycore.find_bar";
    cls.user_data_size = sizeof(FindBarWidgetState);
    cls.flags = ALG_WCF_INTERACTIVE;
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = find_bar_proc;
    if (alg_widget_class_register(engine, &cls)) {
        registered = true;
    }
}

void style_find_bar_flat_btn(alg_widget btn, bool lt, bool active_toggle, bool danger_close = false) {
    if (!btn) return;
    const alg_color accent_bg = lt ? alg_color{104, 88, 224, 34} : alg_color{145, 132, 238, 62};
    const alg_color accent_bd = lt ? alg_color{104, 88, 224, 190} : alg_color{160, 148, 248, 220};
    const alg_color accent_fg = lt ? alg_color{76, 58, 198, 255} : alg_color{236, 232, 255, 255};
    const alg_color norm_bg = active_toggle ? accent_bg : alg_color{0, 0, 0, 0};
    const alg_color hover_bg = danger_close
        ? (lt ? alg_color{232, 72, 72, 220} : alg_color{196, 56, 56, 225})
        : (active_toggle
            ? (lt ? alg_color{104, 88, 224, 52} : alg_color{145, 132, 238, 86})
            : (lt ? alg_color{230, 232, 242, 255} : alg_color{60, 62, 72, 255}));
    const alg_color press_bg = danger_close
        ? alg_color{176, 42, 42, 255}
        : (lt ? alg_color{214, 218, 232, 255} : alg_color{74, 76, 88, 255});
    const alg_color fg = active_toggle ? accent_fg
        : (lt ? alg_color{46, 50, 64, 255} : alg_color{216, 218, 228, 255});
    const alg_color hover_fg = danger_close ? alg_color{255, 255, 255, 255} : fg;
    const alg_color bd = active_toggle ? accent_bd : alg_color{0, 0, 0, 0};

    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, norm_bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hover_bg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, press_bg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, hover_fg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, hover_fg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, active_toggle ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_find_bar_action_btn(alg_widget btn, bool lt, bool primary) {
    if (!btn) return;
    const alg_color bg = primary
        ? (lt ? alg_color{104, 88, 224, 255} : alg_color{124, 108, 232, 255})
        : (lt ? alg_color{238, 240, 248, 255} : alg_color{54, 56, 66, 255});
    const alg_color hbg = primary
        ? (lt ? alg_color{92, 74, 214, 255} : alg_color{138, 122, 242, 255})
        : (lt ? alg_color{226, 230, 242, 255} : alg_color{66, 68, 80, 255});
    const alg_color pbg = primary
        ? (lt ? alg_color{78, 62, 196, 255} : alg_color{108, 92, 216, 255})
        : (lt ? alg_color{212, 216, 232, 255} : alg_color{78, 80, 94, 255});
    const alg_color fg = primary ? alg_color{255, 255, 255, 255}
        : (lt ? alg_color{34, 38, 52, 255} : alg_color{232, 234, 242, 255});
    const alg_color bd = primary ? alg_color{0, 0, 0, 0}
        : (lt ? alg_color{202, 206, 220, 255} : alg_color{80, 82, 94, 255});

    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, primary ? 0.0f : 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_find_bar_edit(alg_widget ed, bool lt) {
    if (!ed) return;
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{26, 26, 30, 255});
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{204, 208, 222, 255} : alg_color{72, 74, 86, 255},
                               ALG_STATE_NORMAL);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{168, 174, 194, 255} : alg_color{100, 102, 118, 255},
                               ALG_STATE_HOVER);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{104, 88, 224, 255} : alg_color{145, 132, 238, 255},
                               ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{28, 30, 40, 255} : alg_color{238, 240, 246, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_PLACEHOLDER_COLOR,
                                   lt ? alg_color{142, 146, 162, 255} : alg_color{128, 132, 148, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                   lt ? alg_color{30, 32, 42, 255} : alg_color{240, 242, 248, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR,
                                   lt ? alg_color{173, 214, 255, 185} : alg_color{54, 92, 148, 210});
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
}

void ensure_ide_find_bar_created(IdeApp& app) {
    auto& fb = app.find_bar;
    if (fb.host || !app.window || !app.engine) return;
    alg_widget root = alg_window_root(app.window);
    if (!root) return;
    ensure_find_bar_class_registered(app.engine);

    fb.host = alg_widget_create_ex(root, "easycore.find_bar", &kZeroRect);
    if (!fb.host) return;
    if (auto* st = static_cast<FindBarWidgetState*>(alg_widget_user_data(fb.host))) {
        st->app = &app;
    }
    alg_widget_set_clip_children(fb.host, 0);
    alg_spring_init(&fb.slide_spring, 1.0f, 0.16f, 0.88f);

    fb.toggle_btn = alg_button_create(fb.host, &kZeroRect, "▸");
    alg_widget_set_font_size(fb.toggle_btn, 12.0f);
    alg_widget_set_focusable(fb.toggle_btn, 0);
    algui_tooltip_attach(fb.toggle_btn, "展开/折叠替换 (Ctrl+H)");
    alg_widget_on_click(fb.toggle_btn, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        a.find_bar.replace_mode = !a.find_bar.replace_mode;
        alg_widget_set_text(a.find_bar.toggle_btn, a.find_bar.replace_mode ? "▾" : "▸");
        layout_ide_find_bar(a);
        if (a.window) {
            if (alg_widget r = alg_window_root(a.window)) alg_widget_invalidate(r);
        }
        if (a.find_bar.replace_mode && a.find_bar.replace_edit) {
            algui_edit_box_focus(a.find_bar.replace_edit);
        } else if (a.find_bar.find_edit) {
            algui_edit_box_focus(a.find_bar.find_edit);
        }
    }, &app);

    fb.find_edit = alg_widget_create_ex(fb.host, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(fb.find_edit, 12.5f);
    alg_widget_set_style_number(fb.find_edit, ALGUI_STYLE_SEARCH_MODE, 1.0f, ALG_STYLE_ANY_STATE);
    algui_edit_box_set_placeholder(fb.find_edit, "查找...");
    algui_edit_box_on_change(fb.find_edit, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.find_bar.syncing_text) return;
        const char* t = alg_widget_get_text(w);
        update_ide_find_bar_query(a, t ? t : "", true);
    }, &app);
    alg_widget_on_key(fb.find_edit, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                       int32_t alt, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        if (key == ALG_KEY_ESCAPE && !ctrl && !alt) {
            close_ide_find_bar(a, true);
            return 1;
        }
        if (key == ALG_KEY_ENTER && !ctrl && !alt) {
            step_ide_find_bar(a, shift == 0);
            return 1;
        }
        if (key == ALG_KEY_TAB && !shift && !ctrl && !alt && a.find_bar.replace_mode && a.find_bar.replace_edit) {
            algui_edit_box_focus(a.find_bar.replace_edit);
            algui_edit_box_select_all(a.find_bar.replace_edit);
            return 1;
        }
        return 0;
    }, &app);

    fb.count_lbl = alg_label_create(fb.host, &kZeroRect, "");
    alg_widget_set_font_size(fb.count_lbl, 11.5f);
    alg_widget_set_text_align(fb.count_lbl, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    alg_widget_set_focusable(fb.count_lbl, 0);

    fb.btn_case = alg_button_create(fb.host, &kZeroRect, "Aa");
    alg_widget_set_font_size(fb.btn_case, 11.5f);
    alg_widget_set_font_weight(fb.btn_case, 600);
    alg_widget_set_focusable(fb.btn_case, 0);
    algui_tooltip_attach(fb.btn_case, "区分大小写");
    alg_widget_on_click(fb.btn_case, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        a.find_bar.match_case = !a.find_bar.match_case;
        style_ide_find_bar(a);
        const char* t = a.find_bar.find_edit ? alg_widget_get_text(a.find_bar.find_edit) : "";
        update_ide_find_bar_query(a, t ? t : "", true);
    }, &app);

    fb.btn_word = alg_button_create(fb.host, &kZeroRect, "ab");
    alg_widget_set_font_size(fb.btn_word, 11.5f);
    alg_widget_set_font_weight(fb.btn_word, 600);
    alg_widget_set_focusable(fb.btn_word, 0);
    algui_tooltip_attach(fb.btn_word, "全字匹配");
    alg_widget_on_click(fb.btn_word, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        a.find_bar.whole_word = !a.find_bar.whole_word;
        style_ide_find_bar(a);
        const char* t = a.find_bar.find_edit ? alg_widget_get_text(a.find_bar.find_edit) : "";
        update_ide_find_bar_query(a, t ? t : "", true);
    }, &app);

    fb.btn_prev = alg_button_create(fb.host, &kZeroRect, "↑");
    alg_widget_set_font_size(fb.btn_prev, 13.0f);
    alg_widget_set_focusable(fb.btn_prev, 0);
    algui_tooltip_attach(fb.btn_prev, "上一处 (Shift+F3)");
    alg_widget_on_click(fb.btn_prev, [](alg_widget, void* u) {
        step_ide_find_bar(*static_cast<IdeApp*>(u), false);
    }, &app);

    fb.btn_next = alg_button_create(fb.host, &kZeroRect, "↓");
    alg_widget_set_font_size(fb.btn_next, 13.0f);
    alg_widget_set_focusable(fb.btn_next, 0);
    algui_tooltip_attach(fb.btn_next, "下一处 (F3)");
    alg_widget_on_click(fb.btn_next, [](alg_widget, void* u) {
        step_ide_find_bar(*static_cast<IdeApp*>(u), true);
    }, &app);

    fb.btn_close = alg_button_create(fb.host, &kZeroRect, "×");
    alg_widget_set_font_size(fb.btn_close, 14.0f);
    alg_widget_set_focusable(fb.btn_close, 0);
    algui_tooltip_attach(fb.btn_close, "关闭 (Esc)");
    alg_widget_on_click(fb.btn_close, [](alg_widget, void* u) {
        close_ide_find_bar(*static_cast<IdeApp*>(u), true);
    }, &app);

    fb.replace_edit = alg_widget_create_ex(fb.host, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(fb.replace_edit, 12.5f);
    algui_edit_box_set_placeholder(fb.replace_edit, "替换为...");
    algui_edit_box_on_change(fb.replace_edit, [](alg_widget w, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.find_bar.syncing_text) return;
        const char* t = alg_widget_get_text(w);
        a.last_replace_text = t ? t : "";
    }, &app);
    alg_widget_on_key(fb.replace_edit, [](alg_widget, int32_t key, int32_t shift, int32_t ctrl,
                                          int32_t alt, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        if (key == ALG_KEY_ESCAPE && !ctrl && !alt) {
            close_ide_find_bar(a, true);
            return 1;
        }
        if (key == ALG_KEY_ENTER) {
            if (ctrl && alt) replace_all_from_find_bar(a);
            else replace_current_from_find_bar(a);
            return 1;
        }
        if (key == ALG_KEY_TAB && shift && !ctrl && !alt && a.find_bar.find_edit) {
            algui_edit_box_focus(a.find_bar.find_edit);
            algui_edit_box_select_all(a.find_bar.find_edit);
            return 1;
        }
        return 0;
    }, &app);

    fb.btn_replace = alg_button_create(fb.host, &kZeroRect, "替换");
    alg_widget_set_font_size(fb.btn_replace, 12.0f);
    alg_widget_set_focusable(fb.btn_replace, 0);
    algui_tooltip_attach(fb.btn_replace, "替换当前匹配 (Enter)");
    alg_widget_on_click(fb.btn_replace, [](alg_widget, void* u) {
        replace_current_from_find_bar(*static_cast<IdeApp*>(u));
    }, &app);

    fb.btn_replace_all = alg_button_create(fb.host, &kZeroRect, "全部替换");
    alg_widget_set_font_size(fb.btn_replace_all, 12.0f);
    alg_widget_set_focusable(fb.btn_replace_all, 0);
    algui_tooltip_attach(fb.btn_replace_all, "全部替换并支持单步撤销 (Ctrl+Alt+Enter)");
    alg_widget_on_click(fb.btn_replace_all, [](alg_widget, void* u) {
        replace_all_from_find_bar(*static_cast<IdeApp*>(u));
    }, &app);

    alg_widget_set_visible(fb.host, 0);
    style_ide_find_bar(app);
}

} // namespace

void style_ide_find_bar(IdeApp& app) {
    auto& fb = app.find_bar;
    if (!fb.host) return;
    const bool lt = app.light_theme;
    fb.styled_light = lt;
    fb.has_styled = true;

    style_find_bar_flat_btn(fb.toggle_btn, lt, false);
    style_find_bar_edit(fb.find_edit, lt);
    style_find_bar_edit(fb.replace_edit, lt);
    style_find_bar_flat_btn(fb.btn_case, lt, fb.match_case);
    style_find_bar_flat_btn(fb.btn_word, lt, fb.whole_word);
    style_find_bar_flat_btn(fb.btn_prev, lt, false);
    style_find_bar_flat_btn(fb.btn_next, lt, false);
    style_find_bar_flat_btn(fb.btn_close, lt, false, true);
    style_find_bar_action_btn(fb.btn_replace, lt, false);
    style_find_bar_action_btn(fb.btn_replace_all, lt, true);

    if (fb.count_lbl) {
        const alg_color cnt_col = fb.zero_hits
            ? (lt ? alg_color{204, 46, 46, 255} : alg_color{242, 108, 108, 255})
            : (lt ? alg_color{96, 102, 120, 255} : alg_color{166, 170, 184, 255});
        alg_widget_set_style_color_all(fb.count_lbl, ALG_STYLE_TEXT_COLOR, cnt_col);
    }
    alg_widget_invalidate(fb.host);
}

void layout_ide_find_bar(IdeApp& app) {
    auto& fb = app.find_bar;
    if (!fb.host || !fb.visible) return;
    const alg_rect anchor = resolve_find_bar_anchor(app);
    fb.last_anchor = anchor;

    const float card_w = std::clamp(std::floor(anchor.w - 26.0f), 316.0f, 444.0f);
    const float card_h = fb.replace_mode ? 74.0f : 42.0f;
    const float slide_t = std::clamp(fb.slide_spring.value, 0.0f, 1.0f);
    const float slide_y = std::round((1.0f - slide_t) * -14.0f);
    const float card_x = std::floor(std::max(anchor.x + 8.0f, anchor.x + anchor.w - card_w - 18.0f));
    const float card_y = std::floor(anchor.y + 8.0f + slide_y);

    const alg_rect card{card_x, card_y, card_w, card_h};
    alg_widget_set_bounds(fb.host, &card);

    const float y1 = card_y + 8.0f;
    constexpr float kRowH = 26.0f;
    constexpr float kBtnH = 24.0f;
    const float by1 = y1 + 1.0f;

    // 右侧固定按钮组（从右向左排布）
    float rx = card_x + card_w - 8.0f;
    const auto place_r = [&](alg_widget w, float width, float gap_left) {
        rx -= width;
        if (w) {
            const alg_rect r{rx, by1, width, kBtnH};
            alg_widget_set_bounds(w, &r);
        }
        rx -= gap_left;
    };
    place_r(fb.btn_close, 24.0f, 2.0f);
    place_r(fb.btn_next,  24.0f, 2.0f);
    place_r(fb.btn_prev,  24.0f, 7.0f); // 左侧留出 1px 分隔线空间
    place_r(fb.btn_word,  26.0f, 3.0f);
    place_r(fb.btn_case,  26.0f, 4.0f);
    place_r(fb.count_lbl, 52.0f, 4.0f);

    // 左侧展开/折叠按钮 + 查找输入框
    const float tx = card_x + 10.0f;
    if (fb.toggle_btn) {
        const alg_rect r{tx, y1, 22.0f, kRowH};
        alg_widget_set_bounds(fb.toggle_btn, &r);
    }
    const float ex = tx + 26.0f;
    const float ew = std::max(88.0f, rx - ex);
    if (fb.find_edit) {
        const alg_rect r{ex, y1, ew, kRowH};
        alg_widget_set_bounds(fb.find_edit, &r);
    }

    // 第二行：替换输入框 + 替换 / 全部替换按钮
    const int32_t show_rep = fb.replace_mode ? 1 : 0;
    if (fb.replace_edit) alg_widget_set_visible(fb.replace_edit, show_rep);
    if (fb.btn_replace) alg_widget_set_visible(fb.btn_replace, show_rep);
    if (fb.btn_replace_all) alg_widget_set_visible(fb.btn_replace_all, show_rep);
    if (fb.replace_mode) {
        const float y2 = y1 + kRowH + 6.0f;
        const float rep_btn_w = 56.0f;
        const float rep_all_w = 78.0f;
        const float rep_edit_w = std::max(88.0f, std::min(ew, (card_x + card_w - 8.0f) - ex - rep_btn_w - rep_all_w - 10.0f));
        if (fb.replace_edit) {
            const alg_rect r{ex, y2, rep_edit_w, kRowH};
            alg_widget_set_bounds(fb.replace_edit, &r);
        }
        if (fb.btn_replace) {
            const alg_rect r{ex + rep_edit_w + 6.0f, y2, rep_btn_w, kRowH};
            alg_widget_set_bounds(fb.btn_replace, &r);
        }
        if (fb.btn_replace_all) {
            const alg_rect r{ex + rep_edit_w + 6.0f + rep_btn_w + 4.0f, y2, rep_all_w, kRowH};
            alg_widget_set_bounds(fb.btn_replace_all, &r);
        }
    }
}

void open_ide_find_bar(IdeApp& app, bool replace_mode) {
    if (app.empty_workspace) return;
    ensure_ide_find_bar_created(app);
    auto& fb = app.find_bar;
    if (!fb.host) return;

    alg_widget ed = app.active_code_editor();
    if (!ed || is_active_tab_form(app)) {
        // 若当前在窗体设计页，自动切回最近代码页
        if (app.last_code_tab_index >= 0 &&
            static_cast<size_t>(app.last_code_tab_index) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(app.last_code_tab_index)].editor != 0) {
            select_doc_tab(app, app.last_code_tab_index);
        } else if (app.doc_list.size() > 1 && app.doc_list[1].editor != 0) {
            select_doc_tab(app, 1);
        }
        ed = app.active_code_editor();
    }
    if (!ed) return;

    const bool was_visible = fb.visible;
    fb.visible = true;
    if (replace_mode || !was_visible) {
        fb.replace_mode = replace_mode;
    }
    fb.match_case = (app.last_find_flags & ALG_FR_MATCHCASE) != 0u;
    fb.whole_word = (app.last_find_flags & ALG_FR_WHOLEWORD) != 0u;
    if (fb.toggle_btn) alg_widget_set_text(fb.toggle_btn, fb.replace_mode ? "▾" : "▸");

    // 预填光标/选中词或上次查询串
    std::string seed = suggest_find_seed_text(app);
    if (seed.empty()) seed = app.last_find_query;
    if (fb.find_edit) {
        const char* cur_q = alg_widget_get_text(fb.find_edit);
        if (!was_visible || (!seed.empty() && (!cur_q || !cur_q[0]))) {
            fb.syncing_text = true;
            alg_widget_set_text(fb.find_edit, seed.c_str());
            fb.syncing_text = false;
        }
    }
    if (fb.replace_edit && !was_visible && !app.last_replace_text.empty()) {
        fb.syncing_text = true;
        alg_widget_set_text(fb.replace_edit, app.last_replace_text.c_str());
        fb.syncing_text = false;
    }

    if (!was_visible) {
        alg_spring_init(&fb.slide_spring, 0.0f, 0.15f, 0.88f);
        alg_spring_set_target(&fb.slide_spring, 1.0f);
    }
    if (alg_widget_get_bounds(ed).w <= 80.0f && app.window) {
        if (alg_widget root = alg_window_root(app.window)) algui_layout_apply(root);
    }
    alg_widget_set_visible(fb.host, 1);
    style_ide_find_bar(app);
    layout_ide_find_bar(app);
    if (!was_visible) alg_widget_request_frame(fb.host, 16.0f);

    if (replace_mode && was_visible && fb.replace_edit) {
        algui_edit_box_focus(fb.replace_edit);
        algui_edit_box_select_all(fb.replace_edit);
    } else if (fb.find_edit) {
        algui_edit_box_focus(fb.find_edit);
        algui_edit_box_select_all(fb.find_edit);
    }

    const char* q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : "";
    update_ide_find_bar_query(app, q ? q : "", true);
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) alg_widget_invalidate(root);
    }
}

void close_ide_find_bar(IdeApp& app, bool return_focus) {
    auto& fb = app.find_bar;
    if (fb.bound_editor) {
        algui_code_editor_set_search_highlight(fb.bound_editor, "", 0, 0, -1, -1, -1, 0);
    }
    if (alg_widget ed = app.active_code_editor(); ed && ed != fb.bound_editor) {
        algui_code_editor_set_search_highlight(ed, "", 0, 0, -1, -1, -1, 0);
    }
    fb.visible = false;
    fb.matches.clear();
    fb.cur_index = -1;
    fb.cur_match = {};
    fb.zero_hits = false;
    fb.count_text.clear();
    if (fb.host) alg_widget_set_visible(fb.host, 0);
    if (return_focus) {
        if (alg_widget ed = app.active_code_editor(); ed && !is_active_tab_form(app)) {
            alg_widget_set_focus(ed);
        }
    }
    if (app.window) {
        if (alg_widget root = alg_window_root(app.window)) alg_widget_invalidate(root);
    }
}

void sync_ide_find_bar_for_active_tab(IdeApp& app) {
    auto& fb = app.find_bar;
    if (!fb.host) return;
    if (!fb.visible) return;
    alg_widget ed = (!app.empty_workspace && !is_active_tab_form(app)) ? app.active_code_editor() : 0;
    if (!ed) {
        close_ide_find_bar(app, false);
        return;
    }
    if (fb.bound_editor && fb.bound_editor != ed) {
        algui_code_editor_set_search_highlight(fb.bound_editor, "", 0, 0, -1, -1, -1, 0);
    }
    layout_ide_find_bar(app);
    const char* q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : "";
    update_ide_find_bar_query(app, q ? q : "", false);
}

} // namespace easycore_ide
