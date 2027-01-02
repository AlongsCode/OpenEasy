#include "../../branding/product.h"
#include "dialogs_ide_internal.hpp"
#include "dialogs_ide.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace easycore_ide {

std::unique_ptr<DialogSession> open_ide_find_replace_dialog(IdeApp& app, bool replace_mode,
                                                                   bool show) {
    const int32_t mode = replace_mode ? ALGUI_FR_MODE_REPLACE : ALGUI_FR_MODE_FIND;
    int32_t dw = 440, dh = replace_mode ? 196 : 156;
    algui_find_replace_measure(mode, &dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, app.window,
                                          replace_mode ? "寻找替换" : "寻找", dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        int32_t cursor_byte = 0;
    };
    auto* ctx = new Ctx{&app, sess.get(), 0};
    sess->cleanup = [ctx] { delete ctx; };

    alg_find_replace_desc init{};
    init.struct_size = sizeof(init);
    init.mode = mode;
    init.flags = app.last_find_flags | ALG_FR_DOWN;
    const std::string seed_q = suggest_find_seed_text(app);
    std::snprintf(init.find_utf8, sizeof(init.find_utf8), "%s", seed_q.c_str());
    if (!app.last_replace_text.empty()) {
        std::snprintf(init.replace_utf8, sizeof(init.replace_utf8), "%s", app.last_replace_text.c_str());
    }

    alg_widget root = alg_window_root(sess->win);
    alg_widget fr = algui_find_replace_create(
        root, &init,
        [](alg_widget fr_w, const alg_find_replace_desc* st, void* u) -> int32_t {
            auto* c = static_cast<Ctx*>(u);
            if (!c || !st || !c->app) return 0;
            if ((st->flags & ALG_FR_DIALOGTERM) != 0u) {
                if (c->sess) c->sess->request_close();
                return 0;
            }
            const std::string q = st->find_utf8;
            if ((st->flags & ALG_FR_FINDNEXT) != 0u) {
                if (q.empty()) return 0;
                const bool hit = find_in_editor_ex(*c->app, 0, q, st->flags, /*allow_same_cell=*/false);
                if (!hit) {
                    log_out(*c->app, ALG_CONSOLE_WARN, "未找到更多匹配项：“" + q + "”");
                    if (alg_widget ed = algui_find_replace_part(fr_w, ALGUI_FR_PART_FIND_EDIT)) {
                        algui_edit_box_shake(ed);
                    }
                }
                return hit ? 1 : 0;
            }
            if ((st->flags & ALG_FR_REPLACE) != 0u) {
                if (q.empty()) return 0;
                const bool hit = replace_current_in_editor(*c->app, 0, q, st->replace_utf8, st->flags);
                if (!hit) {
                    if (alg_widget ed = algui_find_replace_part(fr_w, ALGUI_FR_PART_FIND_EDIT)) {
                        algui_edit_box_shake(ed);
                    }
                }
                return hit ? 1 : 0;
            }
            if ((st->flags & ALG_FR_REPLACEALL) != 0u) {
                if (q.empty()) return 0;
                const int replaced = replace_all_in_editor(*c->app, 0, q, st->replace_utf8, st->flags);
                if (replaced <= 0) {
                    if (alg_widget ed = algui_find_replace_part(fr_w, ALGUI_FR_PART_FIND_EDIT)) {
                        algui_edit_box_shake(ed);
                    }
                }
                return replaced > 0 ? 1 : 0;
            }
            return 0;
        },
        ctx);
    if (!fr) return nullptr;

    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(fr, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fr, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fr, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fr, ALGUI_STYLE_FR_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fr, ALGUI_STYLE_FR_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fr, ALGUI_STYLE_FR_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    if (alg_widget find_ed = algui_find_replace_part(fr, ALGUI_FR_PART_FIND_EDIT)) {
        alg_widget_set_style_number(find_ed, ALGUI_STYLE_SEARCH_MODE, 1.0f, ALG_STYLE_ANY_STATE);
        algui_edit_box_set_placeholder(find_ed, "输入查找内容...");
    }
    algui_find_replace_resize_to_content(fr);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_ide_font_dialog(IdeApp& app, bool show,
                                                           std::function<void()> on_updated,
                                                           alg_window custom_owner) {
    int32_t dw = 502, dh = 392;
    algui_font_dialog_measure(&dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, custom_owner ? custom_owner : app.window,
                                          "字体选择", dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        std::function<void()> on_updated;
    };
    auto* ctx = new Ctx{&app, sess.get(), std::move(on_updated)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_font_desc init{};
    init.struct_size = sizeof(init);
    const std::string& cur_fam = app.editor_settings.font_family.empty()
                                     ? std::string(core::default_ide_code_font_family())
                                     : app.editor_settings.font_family;
    std::snprintf(init.family_utf8, sizeof(init.family_utf8), "%s", cur_fam.c_str());
    // 按 96 DPI 换算像素字号 -> 十分之一磅（12px -> 90 即 9pt 小五；与 font_dialog_ctl.cpp 一致）
    init.point_size10 = std::clamp(static_cast<int32_t>(std::lround(app.editor_settings.font_size * 720.0 / 96.0)),
                                   60, 360);
    init.weight = app.editor_settings.font_weight;
    init.italic = app.editor_settings.font_italic ? 1 : 0;
    init.flags = ALG_FONT_EFFECTS | ALG_FONT_APPLY | ALG_FONT_CHINESE_SIZE;
    init.color = lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255};

    alg_widget fd = algui_font_dialog_create(
        panel, &init,
        [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if ((ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_APPLY) && res) {
                const int px = std::clamp(
                    static_cast<int>(std::lround(static_cast<double>(res->point_size10) * 96.0 / 720.0)),
                    core::kMinIdeCodeFontSize, core::kMaxIdeCodeFontSize);
                if (res->family_utf8[0] != '\0') {
                    c->app->editor_settings.font_family = res->family_utf8;
                }
                c->app->editor_settings.font_size = px;
                c->app->editor_settings.font_weight = std::clamp(res->weight, 100, 900);
                c->app->editor_settings.font_italic = (res->italic != 0);
                apply_code_editor_settings(*c->app);
                (void)core::save_ide_editor_settings(c->app->editor_settings);
                if (c->on_updated) c->on_updated();
                log_out(*c->app, ALG_CONSOLE_INFO,
                        std::string("代码编辑器字体已更新: ") + c->app->editor_settings.font_family + " " +
                            std::to_string(px) + "px");
            }
            if (ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_CANCEL) {
                if (c->sess) {
                    c->sess->popup_panel = 0; // font_dialog 紧接着会自动关闭顶层弹层
                    c->sess->request_close();
                }
            }
        },
        ctx);
    if (!fd) return nullptr;

    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    algui_font_dialog_resize_to_content(fd);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            if (key == ALG_KEY_ESCAPE) {
                if (auto* s = static_cast<DialogSession*>(u)) s->request_close();
                return 1;
            }
            return 0;
        },
        sess.get());

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_hint_table_font_dialog(IdeApp& app, bool show,
                                                           std::function<void()> on_updated,
                                                           alg_window custom_owner) {
    int32_t dw = 502, dh = 392;
    algui_font_dialog_measure(&dw, &dh);
    auto sess = create_modal_dialog_shell(app.engine, custom_owner ? custom_owner : app.window,
                                          "提示表格字体", dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        std::function<void()> on_updated;
    };
    auto* ctx = new Ctx{&app, sess.get(), std::move(on_updated)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_font_desc init{};
    init.struct_size = sizeof(init);
    const std::string& cur_fam = app.general_settings.hint_table_font_family.empty()
                                     ? std::string(core::default_ide_hint_table_font_family())
                                     : app.general_settings.hint_table_font_family;
    std::snprintf(init.family_utf8, sizeof(init.family_utf8), "%s", cur_fam.c_str());
    init.point_size10 = std::clamp(static_cast<int32_t>(std::lround(app.general_settings.hint_table_font_size * 720.0 / 96.0)),
                                   60, 360);
    init.flags = ALG_FONT_APPLY | ALG_FONT_CHINESE_SIZE;

    alg_widget fd = algui_font_dialog_create(
        panel, &init,
        [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if ((ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_APPLY) && res) {
                const int px = std::clamp(
                    static_cast<int>(std::lround(static_cast<double>(res->point_size10) * 96.0 / 720.0)),
                    8, 32);
                auto& g = c->app->general_settings;
                if (res->family_utf8[0] != '\0') {
                    g.hint_table_font_family = res->family_utf8;
                }
                g.hint_table_font_size = px;
                std::string err;
                if (!core::save_ide_general_settings(g, &err)) {
                    log_out(*c->app, ALG_CONSOLE_WARN, "保存提示表格字体失败：" + err);
                }
                hint_table_refresh_settings(*c->app);
                if (c->app->window) alg_widget_invalidate(alg_window_root(c->app->window));
                if (c->on_updated) c->on_updated();
                log_out(*c->app, ALG_CONSOLE_INFO,
                        std::string("提示表格字体已更新: ") + g.hint_table_font_family + " " +
                            std::to_string(px) + "px");
            }
            if (ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_CANCEL) {
                if (c->sess) {
                    c->sess->popup_panel = 0; // font_dialog 紧接着会自动关闭顶层弹层
                    c->sess->request_close();
                }
            }
        },
        ctx);
    if (!fd) return nullptr;

    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    algui_font_dialog_resize_to_content(fd);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            if (key == ALG_KEY_ESCAPE) {
                if (auto* s = static_cast<DialogSession*>(u)) s->request_close();
                return 1;
            }
            return 0;
        },
        sess.get());

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_unit_font_dialog(
    IdeApp& app, const std::string& title_utf8,
    const fne_codec::UnitFontSpec& init_spec,
    std::function<void(const fne_codec::UnitFontSpec&)> on_apply,
    bool show) {
    int32_t dw = 502, dh = 392;
    algui_font_dialog_measure(&dw, &dh);
    auto sess = create_modal_dialog_shell(
        app.engine, app.window, title_utf8.empty() ? "组件字体选择" : title_utf8.c_str(), dw, dh, false);
    if (!sess) return nullptr;

    struct Ctx {
        DialogSession* sess = nullptr;
        std::function<void(const fne_codec::UnitFontSpec&)> on_apply;
    };
    auto* ctx = new Ctx{sess.get(), std::move(on_apply)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_font_desc init{};
    init.struct_size = sizeof(init);
    const std::string fam = init_spec.family.empty() ? std::string("宋体") : init_spec.family;
    std::snprintf(init.family_utf8, sizeof(init.family_utf8), "%s", fam.c_str());
    init.point_size10 = std::clamp(init_spec.point_size10 > 0 ? init_spec.point_size10 : 90, 40, 720);
    init.weight = std::clamp(init_spec.weight > 0 ? init_spec.weight : 400, 100, 900);
    init.italic = init_spec.italic ? 1 : 0;
    init.underline = init_spec.underline ? 1 : 0;
    init.strikeout = init_spec.strikeout ? 1 : 0;
    init.flags = ALG_FONT_EFFECTS | ALG_FONT_APPLY | ALG_FONT_CHINESE_SIZE;
    init.color = lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255};

    alg_widget fd = algui_font_dialog_create(
        panel, &init,
        [](alg_widget, int32_t ev, const alg_font_desc* res, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if ((ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_APPLY) && res && c->on_apply) {
                fne_codec::UnitFontSpec spec{};
                spec.family = res->family_utf8[0] ? std::string(res->family_utf8) : std::string("宋体");
                spec.point_size10 = std::clamp(res->point_size10 > 0 ? res->point_size10 : 90, 40, 2000);
                spec.weight = std::clamp(res->weight > 0 ? res->weight : 400, 100, 900);
                spec.italic = (res->italic != 0);
                spec.underline = (res->underline != 0);
                spec.strikeout = (res->strikeout != 0);
                auto cb = c->on_apply;
                cb(spec);
            }
            if (ev == ALGUI_FONT_DIALOG_OK || ev == ALGUI_FONT_DIALOG_CANCEL) {
                if (c->sess) {
                    c->sess->popup_panel = 0;
                    c->sess->request_close();
                }
            }
        },
        ctx);
    if (!fd) return nullptr;

    alg_widget_set_style_color_all(fd, ALG_STYLE_BACKGROUND, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_TEXT_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 228, 255});
    alg_widget_set_style_color_all(fd, ALG_STYLE_BORDER_COLOR, lt ? alg_color{204, 204, 214, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_SURFACE, lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_BUTTON_BG, lt ? alg_color{255, 255, 255, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(fd, ALGUI_STYLE_FD_ACCENT, lt ? alg_color{99, 82, 220, 255} : alg_color{113, 96, 232, 255});
    algui_font_dialog_resize_to_content(fd);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            if (key == ALG_KEY_ESCAPE) {
                if (auto* s = static_cast<DialogSession*>(u)) s->request_close();
                return 1;
            }
            return 0;
        },
        sess.get());

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_ide_message_dialog(
    IdeApp& app, const char* win_title, const char* instruction, const char* content,
    const char* footer, int32_t common_buttons, const char* verification_text,
    std::function<void(int32_t, bool)> on_done, bool show,
    int32_t default_button, alg_window owner_win) {
    int32_t init_w = 528;
    int32_t init_h = verification_text ? 236 : 216;
    if (content && content[0]) {
        int32_t actual_lines = 1;
        size_t cur_bytes = 0;
        size_t max_bytes = 0;
        for (const char* p = content; *p; ++p) {
            if (*p == '\n') {
                max_bytes = std::max(max_bytes, cur_bytes);
                cur_bytes = 0;
                ++actual_lines;
            } else {
                ++cur_bytes;
            }
        }
        max_bytes = std::max(max_bytes, cur_bytes);
        if (max_bytes > 84u) init_w = 572;
        if (actual_lines > 4) {
            const int32_t extra_h = (actual_lines - 4) * 20;
            init_h = std::clamp(init_h + extra_h, init_h, 520);
        }
    }
    auto sess = create_modal_dialog_shell(
        app.engine, owner_win ? owner_win : app.window, win_title, init_w, init_h, false);
    if (!sess) return nullptr;

    struct Ctx {
        DialogSession* sess = nullptr;
        bool verified = false;
        std::function<void(int32_t, bool)> on_done;
    };
    auto* ctx = new Ctx{sess.get(), false, std::move(on_done)};
    sess->cleanup = [ctx] { delete ctx; };

    alg_widget root = alg_window_root(sess->win);
    const alg_rect rb = alg_widget_get_bounds(root);
    alg_popup_desc pd{};
    pd.struct_size = sizeof(pd);
    pd.owner = root;
    pd.x = rb.x;
    pd.y = rb.y;
    pd.w = rb.w;
    pd.h = rb.h;
    pd.close_on_outside = 0;
    alg_widget panel = algui_popup_open(&pd);
    if (!panel) return nullptr;
    sess->popup_panel = panel;
    const bool lt = active_light_theme();
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BG, lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255});
    alg_widget_set_style_color_all(panel, ALGUI_STYLE_POPUP_BORDER, {0, 0, 0, 0});
    alg_widget_set_style_number(panel, ALGUI_STYLE_POPUP_RADIUS, 0.0f, ALG_STYLE_ANY_STATE);

    alg_message_dialog_desc md{};
    md.struct_size = sizeof(md);
    md.title = nullptr; // 标题已由 OS 模态窗口标题栏呈现，避免双标题栏
    md.instruction = instruction;
    md.content = content;
    md.footer = footer;
    md.common_buttons = common_buttons;
    md.default_button_id = default_button;
    md.cancel_button_id = (common_buttons & ALG_MDLG_BUTTON_CANCEL) ? ALG_MDLG_BUTTON_CANCEL
                        : (common_buttons & ALG_MDLG_BUTTON_NO)     ? ALG_MDLG_BUTTON_NO
                        : (common_buttons & ALG_MDLG_BUTTON_CLOSE)  ? ALG_MDLG_BUTTON_CLOSE
                                                                    : ALG_MDLG_BUTTON_OK;
    md.verification_text = verification_text;

    alg_widget dlg = algui_message_dialog_create(panel, &md);
    if (!dlg) return nullptr;

    // 显式注入 Open-EasyCore 暗色 / 亮色 mdlg-* 调色板
    alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_W, static_cast<float>(init_w), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MAX_W, static_cast<float>(init_w), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(dlg, ALGUI_STYLE_MDLG_MIN_H, static_cast<float>(init_h), ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(dlg, ALG_STYLE_TEXT_COLOR, lt ? alg_color{36, 36, 42, 255} : alg_color{220, 220, 220, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_INSTRUCTION_COLOR, lt ? alg_color{83, 66, 204, 255} : alg_color{168, 158, 255, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_BG, lt ? alg_color{226, 226, 236, 255} : alg_color{50, 50, 50, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_HOVER_BG, lt ? alg_color{212, 212, 226, 255} : alg_color{66, 66, 66, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_PRESSED_BG, lt ? alg_color{198, 198, 216, 255} : alg_color{42, 42, 42, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_BUTTON_COLOR, lt ? alg_color{30, 30, 36, 255} : alg_color{236, 236, 236, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_FOOTER_COLOR, lt ? alg_color{96, 96, 108, 255} : alg_color{156, 156, 156, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_FOOTER_LINE_COLOR, lt ? alg_color{210, 210, 218, 255} : alg_color{58, 58, 58, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_VERIFICATION_BOX, lt ? alg_color{142, 142, 156, 255} : alg_color{120, 120, 120, 255});
    alg_widget_set_style_color_all(dlg, ALGUI_STYLE_MDLG_VERIFICATION_CHECK_COLOR, lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
    alg_widget_set_bounds(dlg, &rb);

    algui_message_dialog_on_result(
        dlg,
        [](alg_widget, int32_t ev, int32_t val, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c) return;
            if (ev == ALG_MDLG_EVENT_VERIFICATION_CLICKED) {
                c->verified = (val != 0);
            } else if (ev == ALG_MDLG_EVENT_BUTTON_CLICKED) {
                auto done = c->on_done;
                const bool verified = c->verified;
                if (c->sess) {
                    c->sess->popup_panel = 0; // mdlg_finish 自动关闭顶层弹层
                    c->sess->request_close();
                }
                if (done) done(val, verified);
            }
        },
        ctx);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

std::unique_ptr<DialogSession> open_about_dialog(IdeApp& app, bool show) {
    return open_ide_message_dialog(
        app, "关于" OE_IDE, OE_PRODUCT "  " OE_VERSION_LABEL,
        "易语言集成开发环境\nWindows · Linux · Android",
        "EasyCL 编译器  /  ERT 运行时  /  AlGUI 界面库", ALG_MDLG_BUTTON_OK, nullptr, nullptr, show);
}

std::unique_ptr<DialogSession> open_deps_ask_dialog(IdeApp& app, bool show) {
    return open_ide_message_dialog(
        app, "询问", "是否将依赖支持库文件一并写出？",
        "请问需要将此程序所使用到的相关依赖支持库文件\n"
        "一并写出到输出目录的同一位置吗？",
        "可在“工具 → 系统配置”中随时重新开启此提示。",
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
        "以后不再询问（可在系统配置中置回）",
        [&app](int32_t btn, bool no_ask) {
            log_out(app, ALG_CONSOLE_INFO,
                    std::string("依赖写出选择: ") + (btn == ALG_MDLG_BUTTON_YES ? "写出依赖" : "不写出") +
                        (no_ask ? "（已勾选不再询问）" : ""));
        },
        show);
}

/// Enter 确认，Esc 取消。多行模式下 Shift+Enter 交给编辑框插入换行。
void clear_variable_draft(alg_widget edit) {
    if (!edit) return;
    // 走编辑框的删除记录，清空可以撤销，不触碰剪贴板或被调试程序。
    algui_edit_box_select_all(edit);
    algui_edit_box_delete(edit);
    algui_edit_box_focus(edit);
}

std::unique_ptr<DialogSession> open_ide_text_input_dialog(
    IdeApp& app, const char* win_title, const char* prompt,
    const std::string& initial_value,
    std::function<void(const std::string&)> on_ok,
    bool show, alg_window owner, bool multiline, bool variable_tools) {
    auto sess = create_modal_dialog_shell(app.engine, owner ? owner : app.window,
                                          (win_title && win_title[0]) ? win_title : "输入名称",
                                          variable_tools ? (multiline ? 660 : 520) : (multiline ? 520 : 420),
                                          variable_tools ? (multiline ? 360 : 180) : (multiline ? 260 : 152),
                                          variable_tools);
    if (!sess) return nullptr;

    struct Ctx {
        DialogSession* sess = nullptr;
        alg_widget edit = 0;
        alg_widget btn_cancel = 0;
        std::function<void(const std::string&)> on_ok;
        bool multiline;
        bool done = false;
        alg_widget clear = 0;

        static void commit(Ctx* c) {
            if (!c || c->done) return;
            c->done = true;
            const char* raw = c->edit ? alg_widget_get_text(c->edit) : "";
            const std::string val = raw ? std::string(raw) : std::string{};
            auto cb = std::move(c->on_ok);
            if (c->sess) c->sess->request_close();
            if (cb) cb(val);
        }
    };
    auto* ctx = new Ctx{sess.get(), 0, 0, std::move(on_ok), multiline};
    sess->cleanup = [ctx] { delete ctx; };

    const bool lt = active_light_theme();
    const alg_color bg        = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color inp_bg    = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_color caret     = lt ? alg_color{83, 66, 204, 255}   : alg_color{160, 148, 245, 255};
    const alg_color sel_bg    = lt ? alg_color{228, 223, 249, 255} : alg_color{59, 51, 96, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(16.0f).gap(10.0f).background(bg);

    alg_widget lbl = alg_label_create(col.handle(), &zr, (prompt && prompt[0]) ? prompt : "请输入名称：");
    alg_widget_set_font_size(lbl, 12.5f);
    alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
    algui::layout_item(lbl).height(20.0f);

    alg_widget ed = alg_widget_create_ex(col.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    alg_widget_set_font_size(ed, 13.0f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR, caret);
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR, sel_bg);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    if (multiline) {
        algui_edit_box_set_multiline(ed, 1);
        alg_widget_set_style_number(ed, ALGUI_STYLE_WORD_WRAP, 1.0f, ALG_STYLE_ANY_STATE);
    }
    alg_widget_set_text(ed, initial_value.c_str());
    if (variable_tools && multiline) algui::layout_item(ed).flex_grow(1.0f);
    else algui::layout_item(ed).height(multiline ? 136.0f : (variable_tools ? 34.0f : 28.0f));
    ctx->edit = ed;
    if (variable_tools && !multiline) {
        auto gap = algui::row(algui::Ui(col.handle()));
        algui::layout_item(gap.handle()).flex_grow(1.0f);
    }

    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(28.0f);
    if (variable_tools) {
        attach_edit_box_context_menu(app, ed);
        alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_BLURRED_COLOR, sel_bg);
        auto clear = ctx->clear = alg_button_create(btn_row.handle(), &zr, "清空");
        alg_widget_set_font_size(clear, 12.5f);
        alg_widget_set_style_color_all(clear, ALG_STYLE_BACKGROUND, bg);
        alg_widget_set_style_color(clear, ALG_STYLE_BACKGROUND, lt ? alg_color{255,234,234,255} : alg_color{68,43,48,255}, ALG_STATE_HOVER);
        alg_widget_set_style_color(clear, ALG_STYLE_BACKGROUND, lt ? alg_color{251,216,218,255} : alg_color{85,48,54,255}, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(clear, ALG_STYLE_TEXT_COLOR, lt ? alg_color{164,49,60,255} : alg_color{247,161,164,255});
        alg_widget_set_style_color(clear, ALG_STYLE_TEXT_COLOR, lt ? alg_color{136,136,147,255} : alg_color{137,137,147,255}, ALG_STATE_DISABLED);
        alg_widget_set_style_color_all(clear, ALG_STYLE_BORDER_COLOR, inp_bd);
        alg_widget_set_style_number(clear, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(clear, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
        algui::layout_item(clear).width(76.0f).height(28.0f);
        alg_widget_set_enabled(clear, !initial_value.empty());
        algui_edit_box_on_change(ed, [](alg_widget w, void* u) {
            const auto* value = alg_widget_get_text(w);
            alg_widget_set_enabled(static_cast<Ctx*>(u)->clear, value && *value);
        }, ctx);
        alg_widget_on_click(clear, [](alg_widget, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c->done) clear_variable_draft(c->edit);
        }, ctx);
    }
    auto spacer = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(spacer.handle()).flex_grow(1.0f);

    alg_widget btn_ok = alg_button_create(btn_row.handle(), &zr, "确定");
    alg_widget_set_font_size(btn_ok, 12.5f);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BACKGROUND, accent);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BORDER_COLOR, accent);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_ok).width(84.0f).height(28.0f);

    alg_widget btn_cancel = alg_button_create(btn_row.handle(), &zr, "取消");
    alg_widget_set_font_size(btn_cancel, 12.5f);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BACKGROUND, btn_bg);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_cancel).width(84.0f).height(28.0f);
    ctx->btn_cancel = btn_cancel;

    alg_widget_on_click(
        btn_ok,
        [](alg_widget, void* u) { Ctx::commit(static_cast<Ctx*>(u)); },
        ctx);
    alg_widget_on_click(
        btn_cancel,
        [](alg_widget, void* u) {
            auto* c = static_cast<Ctx*>(u);
            if (!c || c->done) return;
            c->done = true;
            if (c->sess) c->sess->request_close();
        },
        ctx);
    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t shift, int32_t, int32_t, void* u) -> int32_t {
            auto* c = static_cast<Ctx*>(u);
            if (!c || c->done) return 0;
            if (key == ALG_KEY_ESCAPE) {
                c->done = true;
                if (c->sess) c->sess->request_close();
                return 1;
            }
            if (key == ALG_KEY_ENTER) {
                const alg_widget foc = (c->sess && c->sess->win) ? alg_window_focused_widget(c->sess->win) : 0;
                if ((c->clear && foc == c->clear) || foc == c->btn_cancel || (foc == c->edit && c->multiline && shift)) return 0;
                Ctx::commit(c);
                return 1;
            }
            return 0;
        },
        ctx);

    if (variable_tools) {

        alg_window_on_resize(sess->win, [](alg_window win, float, float, void*) {
            algui_layout_apply(alg_window_root(win));
        }, nullptr);
    }
    algui_layout_apply(root);
    alg_widget_set_focus(ed);
    algui_edit_box_select_all(ed);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

/// 自定义颜色选择器对话框（支持 HSV 色区 + 亮度条 + 48 色常用色板 + #RRGGBB 实时输入）
std::unique_ptr<DialogSession> open_ide_custom_color_dialog(
    IdeApp& app, const std::string& win_title, uint32_t initial_rgb,
    std::function<void(uint32_t rgb, const std::string& hex_utf8)> on_ok,
    bool show) {
    auto sess = create_modal_dialog_shell(app.engine, app.window,
                                          win_title.empty() ? "选择自定义颜色" : win_title.c_str(),
                                          340, 396, false);
    if (!sess) return nullptr;

    const bool has_init = (initial_rgb != ALGUI_PROP_COLOR_DEFAULT && initial_rgb != ALGUI_PROP_COLOR_UNSET);
    const alg_color start_c = has_init
        ? alg_color{static_cast<uint8_t>((initial_rgb >> 16) & 0xFFu),
                    static_cast<uint8_t>((initial_rgb >> 8) & 0xFFu),
                    static_cast<uint8_t>(initial_rgb & 0xFFu), 255}
        : alg_color{59, 130, 246, 255};

    struct Ctx {
        DialogSession* sess = nullptr;
        alg_widget swatch = 0;
        alg_widget hex_edit = 0;
        alg_widget rgb_lbl = 0;
        alg_widget palette = 0;
        alg_color cur{};
        bool syncing = false;
        bool done = false;
        std::function<void(uint32_t, const std::string&)> on_ok;

        static std::string to_hex(alg_color c) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", unsigned(c.r), unsigned(c.g), unsigned(c.b));
            return buf;
        }

        void sync_ui(bool update_edit, bool update_palette) {
            syncing = true;
            if (swatch) {
                alg_widget_set_style_color_all(swatch, ALG_STYLE_BACKGROUND, cur);
                alg_widget_invalidate(swatch);
            }
            if (update_edit && hex_edit) {
                alg_widget_set_text(hex_edit, to_hex(cur).c_str());
            }
            if (rgb_lbl) {
                char buf[48];
                std::snprintf(buf, sizeof(buf), "RGB(%u, %u, %u)", unsigned(cur.r), unsigned(cur.g), unsigned(cur.b));
                alg_widget_set_text(rgb_lbl, buf);
            }
            if (update_palette && palette) {
                (void)algui_color_palette_set_color(palette, cur);
            }
            syncing = false;
        }

        static void commit(Ctx* c) {
            if (!c || c->done) return;
            if (c->hex_edit) {
                const char* raw = alg_widget_get_text(c->hex_edit);
                alg_color parsed{};
                if (raw && raw[0] && algui_color_parse(raw, &parsed)) {
                    c->cur = {parsed.r, parsed.g, parsed.b, 255};
                }
            }
            c->done = true;
            const uint32_t rgb = (uint32_t(c->cur.r) << 16u) | (uint32_t(c->cur.g) << 8u) | uint32_t(c->cur.b);
            const std::string hex = to_hex(c->cur);
            auto cb = std::move(c->on_ok);
            if (c->sess) c->sess->request_close();
            if (cb) cb(rgb, hex);
        }
    };
    auto* ctx = new Ctx{sess.get(), 0, 0, 0, 0, start_c, false, false, std::move(on_ok)};
    sess->cleanup = [ctx] { delete ctx; };

    const bool lt = active_light_theme();
    const alg_color bg        = lt ? alg_color{243, 243, 247, 255} : alg_color{32, 32, 32, 255};
    const alg_color ink       = lt ? alg_color{30, 30, 36, 255}    : alg_color{232, 232, 236, 255};
    const alg_color muted     = lt ? alg_color{100, 104, 118, 255} : alg_color{158, 162, 174, 255};
    const alg_color inp_bg    = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
    const alg_color inp_bd    = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
    const alg_color accent    = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
    const alg_color accent_hv = lt ? alg_color{85, 68, 206, 255}   : alg_color{140, 126, 244, 255};
    const alg_color accent_pr = lt ? alg_color{74, 58, 192, 255}   : alg_color{106, 92, 220, 255};
    const alg_color btn_bg    = lt ? alg_color{228, 228, 236, 255} : alg_color{52, 52, 56, 255};
    const alg_color btn_hv    = lt ? alg_color{214, 214, 226, 255} : alg_color{68, 68, 72, 255};
    const alg_color btn_pr    = lt ? alg_color{200, 200, 216, 255} : alg_color{44, 44, 48, 255};
    const alg_rect zr{0.0f, 0.0f, 0.0f, 0.0f};

    alg_widget root = alg_window_root(sess->win);
    auto col = algui::column(algui::Ui(root)).fill_parent(true).padding(14.0f).gap(10.0f).background(bg);

    // 1) HSV + 48 色板
    alg_widget pal = algui_color_palette_create(col.handle(), &zr);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_COLS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_SWATCH_W, 32.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_SWATCH_H, 16.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_GAP, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_PAD, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_HSV_H, 136.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(pal, ALGUI_STYLE_COLORPAL_VALUE_W, 18.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(pal, ALGUI_STYLE_COLORPAL_RING, accent);
    alg_widget_set_style_color_all(pal, ALGUI_STYLE_COLORPAL_BORDER, inp_bd);
    algui::layout_item(pal).height(264.0f);
    ctx->palette = pal;

    // 2) 颜色预览块 + HEX 输入 + RGB 读数
    auto prev_row = algui::row(algui::Ui(col.handle())).gap(10.0f);
    algui::layout_item(prev_row.handle()).height(30.0f);

    alg_widget sw = algui::row(algui::Ui(prev_row.handle())).handle();
    alg_widget_set_style_color_all(sw, ALG_STYLE_BACKGROUND, start_c);
    alg_widget_set_style_color_all(sw, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(sw, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(sw, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(sw).width(44.0f).height(28.0f);
    ctx->swatch = sw;

    alg_widget ed = alg_widget_create_ex(prev_row.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
    alg_widget_set_font_size(ed, 12.5f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, accent, ALG_STATE_FOCUSED);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(ed).width(96.0f).height(28.0f);
    ctx->hex_edit = ed;

    alg_widget rgb_l = alg_label_create(prev_row.handle(), &zr, "");
    alg_widget_set_font_size(rgb_l, 12.0f);
    alg_widget_set_style_color_all(rgb_l, ALG_STYLE_TEXT_COLOR, muted);
    algui::layout_item(rgb_l).flex_grow(1.0f).height(28.0f);
    ctx->rgb_lbl = rgb_l;

    // 3) 底部按钮栏
    auto btn_row = algui::row(algui::Ui(col.handle())).gap(8.0f);
    algui::layout_item(btn_row.handle()).height(28.0f);
    auto sp = algui::row(algui::Ui(btn_row.handle()));
    algui::layout_item(sp.handle()).flex_grow(1.0f);

    alg_widget btn_ok = alg_button_create(btn_row.handle(), &zr, "确定");
    alg_widget_set_font_size(btn_ok, 12.5f);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BACKGROUND, accent);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_ok, ALG_STYLE_BACKGROUND, accent_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_TEXT_COLOR, alg_color{255, 255, 255, 255});
    alg_widget_set_style_color_all(btn_ok, ALG_STYLE_BORDER_COLOR, accent);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_ok, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_ok).width(80.0f).height(28.0f);

    alg_widget btn_cancel = alg_button_create(btn_row.handle(), &zr, "取消");
    alg_widget_set_font_size(btn_cancel, 12.5f);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BACKGROUND, btn_bg);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_hv, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn_cancel, ALG_STYLE_BACKGROUND, btn_pr, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_TEXT_COLOR, ink);
    alg_widget_set_style_color_all(btn_cancel, ALG_STYLE_BORDER_COLOR, inp_bd);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn_cancel, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    algui::layout_item(btn_cancel).width(80.0f).height(28.0f);

    algui_color_palette_on_change(pal, [](alg_widget, alg_color c, void* u) {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->syncing) return;
        ct->cur = {c.r, c.g, c.b, 255};
        ct->sync_ui(true, false);
    }, ctx);
    algui_edit_box_on_change(ed, [](alg_widget w, void* u) {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->syncing) return;
        const char* txt = alg_widget_get_text(w);
        if (!txt) return;
        alg_color parsed{};
        if (algui_color_parse(txt, &parsed)) {
            ct->cur = {parsed.r, parsed.g, parsed.b, 255};
            ct->sync_ui(false, true);
        }
    }, ctx);
    alg_widget_on_click(btn_ok, [](alg_widget, void* u) { Ctx::commit(static_cast<Ctx*>(u)); }, ctx);
    alg_widget_on_click(btn_cancel, [](alg_widget, void* u) {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->done) return;
        ct->done = true;
        if (ct->sess) ct->sess->request_close();
    }, ctx);
    alg_widget_on_key(root, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
        auto* ct = static_cast<Ctx*>(u);
        if (!ct || ct->done) return 0;
        if (key == ALG_KEY_ESCAPE) {
            ct->done = true;
            if (ct->sess) ct->sess->request_close();
            return 1;
        }
        if (key == ALG_KEY_ENTER) {
            Ctx::commit(ct);
            return 1;
        }
        return 0;
    }, ctx);

    ctx->sync_ui(true, true);
    algui_layout_apply(root);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

} // namespace easycore_ide
