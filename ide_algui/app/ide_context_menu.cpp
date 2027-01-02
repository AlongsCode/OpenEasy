#include "ide_context_menu_internal.hpp"

#include <functional>
#include <utility>

namespace easycore_ide {

// 右键上下文菜单（原版 e.exe MENU 236 / 609 / 610 / 240）
void style_ide_popup_menu(alg_widget m, bool lt) {
    if (!m) return;
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_BG,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_BORDER,
                                   lt ? alg_color{204, 204, 214, 255} : alg_color{68, 68, 68, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_TEXT,
                                   lt ? alg_color{30, 30, 36, 255} : alg_color{234, 234, 234, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_HOVER,
                                   lt ? alg_color{232, 228, 250, 255} : alg_color{59, 59, 64, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_DISABLED,
                                   lt ? alg_color{160, 160, 172, 255} : alg_color{118, 118, 124, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_SHORTCUT,
                                   lt ? alg_color{116, 116, 128, 255} : alg_color{154, 154, 162, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_SEP,
                                   lt ? alg_color{224, 224, 232, 255} : alg_color{64, 64, 68, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_ARROW,
                                   lt ? alg_color{108, 108, 122, 255} : alg_color{176, 176, 184, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_CHECK,
                                   lt ? alg_color{86, 73, 176, 255} : alg_color{138, 126, 224, 255});
}


alg_widget prepare_context_menu(IdeApp& app) {
    if (!app.window) return 0;
    if (!app.ctx_menu) {
        app.ctx_menu = alg_widget_create_ex(alg_window_root(app.window), ALGUI_CLASS_MENU, &kZeroRect);
        if (!app.ctx_menu) return 0;
        alg_widget_set_font_size(app.ctx_menu, 13.0f);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_ITEM_H, 22.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_SEP_H, 7.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_LEFT_W, 24.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_PAD, 4.0f, ALG_STYLE_ANY_STATE);
        app.popup_menus.push_back(app.ctx_menu);
        algui_menu_on_pick(app.ctx_menu, [](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            auto it = a.ctx_actions.find(id);
            if (it != a.ctx_actions.end() && it->second) {
                auto fn = std::move(it->second);
                a.ctx_actions.clear();
                fn();
            }
        }, &app);
    }
    algui_menu_close(app.ctx_menu);
    algui_menu_clear(app.ctx_menu);
    app.ctx_actions.clear();
    style_ide_popup_menu(app.ctx_menu, app.light_theme);
    return app.ctx_menu;
}


int32_t ctx_menu_add(IdeApp& app, int32_t parent_id, const char* label, const char* shortcut,
                     int32_t flags, std::function<void()> action) {
    if (!app.ctx_menu) return -1;
    const int32_t id = algui_menu_add_item(app.ctx_menu, parent_id, label, flags);
    if (id >= 0) {
        if (shortcut && shortcut[0]) algui_menu_set_item_shortcut(app.ctx_menu, id, shortcut);
        if ((flags & ALGUI_MENU_ITEM_DISABLED) == 0 && action) {
            app.ctx_actions[id] = std::move(action);
        }
    }
    return id;
}

} // namespace easycore_ide
