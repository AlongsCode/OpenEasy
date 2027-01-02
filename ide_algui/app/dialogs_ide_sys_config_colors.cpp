#include "dialogs_ide_sys_config_internal.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_color_share.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

namespace easycore_ide::dialogs_ide_detail::sys_config {

core::IdeCodeProfile* SysCfgState::profile() {
    return index < kBuiltins ? nullptr : &draft.profiles[index - kBuiltins];
}

core::IdeCodeColorScheme& SysCfgState::colors() {
    if (auto* p = profile()) return p->colors;
    return working_light ? draft.custom_colors_light : draft.custom_colors_dark;
}

core::IdeCodeBackdrop& SysCfgState::backdrop() {
    if (auto* p = profile()) return p->backdrop;
    return working_light ? draft.backdrop_light : draft.backdrop_dark;
}

void SysCfgState::copy_colors(const core::IdeEditorSettings& from, core::IdeEditorSettings& to) {
    to.color_scheme = from.color_scheme;
    to.custom_colors_dark = from.custom_colors_dark;
    to.custom_colors_light = from.custom_colors_light;
    to.backdrop_dark = from.backdrop_dark;
    to.backdrop_light = from.backdrop_light;
    to.profiles = from.profiles;
}

core::IdeCodeProfile SysCfgState::snapshot(const std::string& name) {
    const auto* p = profile();
    return {name, p ? p->base : draft.color_scheme,
            core::resolve_effective_code_colors(draft, working_light), backdrop()};
}

bool SysCfgState::save_new_scheme(const std::string& name) {
    // 另存新方案后立即持久化并启用，确保重启或直接点取消都不会丢失用户刚保存的配色与动态背景。
    auto saved = app->editor_settings;
    for (const auto& p : saved.profiles) {
        if (p.name == name) {
            alg_widget_set_text(hint, "此名称仍在使用，请先应用改名或删除操作。");
            return false;
        }
    }
    const auto new_prof = snapshot(name);
    saved.profiles.push_back(new_prof);
    saved.color_scheme = "custom:" + name;
    std::string error;
    if (!core::save_ide_editor_settings(saved, &error)) {
        alg_widget_set_text(hint, "方案未保存，请检查配置文件权限后重试。");
        log_out(*app, ALG_CONSOLE_WARN, "保存配色方案失败：" + error);
        return false;
    }

    // 把本次调色留给新方案，随后应用时保留原内置方案的颜色和背景。
    if (auto* source = profile()) {
        for (const auto& p : app->editor_settings.profiles) {
            if (p.name == source->name) {
                *source = p;
                break;
            }
        }
    } else {
        colors() = working_light ? saved.custom_colors_light : saved.custom_colors_dark;
        backdrop() = working_light ? saved.backdrop_light : saved.backdrop_dark;
    }
    draft.profiles.push_back(new_prof);
    draft.color_scheme = saved.color_scheme;
    app->editor_settings.profiles = std::move(saved.profiles);
    app->editor_settings.color_scheme = saved.color_scheme;
    app->light_theme = (new_prof.base == "classic_light");
    app->general_settings.light_theme = app->light_theme;
    app->general_settings.light_theme_explicit = true;
    if (!app->suppress_mru_persist) {
        (void)core::save_ide_general_settings(app->general_settings);
    }
    scheme_touched = true;
    colors_dirty = true;
    apply_ide_theme(*app);
    return true;
}

void SysCfgState::cancel_path_timer() {
    if (path_timer) alg_timer_cancel(app->engine, path_timer);
    path_timer = 0;
}

void SysCfgState::flush_backdrop() {
    cancel_path_timer();
    auto& bg = backdrop();
    const char* text = alg_widget_get_text(image_path);
    const std::string next_path = text ? text : "";
    const int next_opacity = std::clamp(dialog_number_value(image_opacity), 0, 100);
    const int next_mode = std::clamp(algui_combo_box_selected(image_mode), 0, 3);
    if (bg.path != next_path || bg.opacity != next_opacity || bg.mode != next_mode) {
        colors_dirty = true;
    }
    bg.path = next_path;
    bg.opacity = next_opacity;
    bg.mode = next_mode;
}

void SysCfgState::preview_path() {
    flush_backdrop();
    colors_dirty = true;
    preview.update(*app, draft, working_light, false);
}

void SysCfgState::change_opacity(int value) {
    if (syncing) return;
    syncing = true;
    const int opacity = std::clamp(value, 0, 100);
    algui_slider_set_value(opacity_slider, static_cast<float>(opacity));
    algui_number_box_set(image_opacity, opacity);
    syncing = false;
    if (backdrop().opacity == opacity) return;
    backdrop().opacity = opacity;
    colors_dirty = true;
    preview.update(*app, draft, working_light, false);
}

void SysCfgState::rebuild_labels() {
    syncing = true;
    labels.assign(std::begin(kSchemeLabels), std::end(kSchemeLabels));
    for (const auto& p : draft.profiles) labels.push_back(p.name);
    const auto model = make_string_vec_model(&labels);
    for (auto combo : {cmb_scheme, cmb_syntax_scheme})
        if (combo) algui_combo_box_set_model(combo, &model);
    syncing = false;
}

bool SysCfgState::validate_colors() {
    const auto eff = core::resolve_effective_code_colors(draft, working_light);
    for (int i = 0; i < kFieldCount; ++i) {
        if (!hex_edits[i]) continue;
        const char* raw = alg_widget_get_text(hex_edits[i]);
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (raw && core::parse_ide_hex_color(raw, r, g, b, a)) {
            const std::string fmt = core::format_ide_hex_color(r, g, b, a);
            const auto field = kColorFields[i].member;
            if (eff.*field != fmt) {
                auto& dst = colors().*field;
                if (!profile() && core::preset_ide_code_colors(draft.color_scheme, working_light).*field == fmt)
                    dst.clear();
                else
                    dst = fmt;
                colors_dirty = true;
            }
            continue;
        }
        const std::string message = std::string(kColorFields[i].label) + "颜色无效，请输入 #RRGGBB 或 #RRGGBBAA。";
        alg_widget_set_text(hint, message.c_str());
        alg_widget_set_focus(hex_edits[i]);
        return false;
    }
    return true;
}

void SysCfgState::change_color(int i, const std::string& hex) {
    const auto field = kColorFields[i].member;
    auto& value = colors().*field;
    if (!profile() && core::preset_ide_code_colors(draft.color_scheme, working_light).*field == hex)
        value.clear();
    else value = hex;
    colors_dirty = true;
    preview.update(*app, draft, working_light);
}

void refresh_color_widgets(SysCfgState* s) {
    if (!s) return;
    s->syncing = true;
    const auto eff = core::resolve_effective_code_colors(s->draft, s->working_light);
    for (int i = 0; i < kFieldCount; ++i) {
        const std::string& hex = eff.*(kColorFields[i].member);
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (core::parse_ide_hex_color(hex, r, g, b, a)) {
            if (s->pickers[i]) algui_color_picker_set_color(s->pickers[i], {r, g, b, a});
            if (s->hex_edits[i]) {
                const std::string fmt = core::format_ide_hex_color(r, g, b, a);
                alg_widget_set_text(s->hex_edits[i], fmt.c_str());
            }
        }
    }
    s->syncing = false;
}

void set_working_scheme(SysCfgState* s, int32_t idx, bool mark_touched) {
    if (!s || s->syncing) return;
    if (idx < 0 || idx >= static_cast<int32_t>(s->labels.size())) return;
    s->syncing = true;
    s->index = idx;
    const auto* p = s->profile();
    s->draft.color_scheme = p ? "custom:" + p->name : kSchemeIds[idx];
    s->working_light = p ? p->base == "classic_light" : idx == 1;
    if (mark_touched) s->scheme_touched = true;
    s->cancel_path_timer();
    alg_widget_set_enabled(s->rename_btn, p != nullptr);
    alg_widget_set_enabled(s->delete_btn, p != nullptr);
    alg_widget_set_text(s->hint, "点击色块或输入 #RRGGBB / #RRGGBBAA，在当前代码页实时预览。取消可还原。");
    const auto& bg = s->backdrop();
    alg_widget_set_text(s->image_path, bg.path.c_str());
    algui_number_box_set(s->image_opacity, bg.opacity);
    algui_slider_set_value(s->opacity_slider, static_cast<float>(bg.opacity));
    algui_combo_box_set_selected(s->image_mode, bg.mode);
    if (s->cmb_scheme && algui_combo_box_selected(s->cmb_scheme) != idx) {
        algui_combo_box_set_selected(s->cmb_scheme, idx);
    }
    if (s->cmb_syntax_scheme && algui_combo_box_selected(s->cmb_syntax_scheme) != idx) {
        algui_combo_box_set_selected(s->cmb_syntax_scheme, idx);
    }
    s->syncing = false;
    refresh_color_widgets(s);
    s->preview.update(*s->app, s->draft, s->working_light);
}

void setup_color_and_scheme_widgets(IdeApp& app, DialogSession& sess, SysCfgState* st, int init_idx) {
    st->cmb_scheme = sess.find("sc_scheme");
    st->cmb_syntax_scheme = sess.find("sc_syntax_scheme");
    st->image_path = sess.find("sc_image_path");
    st->image_mode = sess.find("sc_image_mode");
    st->image_opacity = sess.find("sc_image_opacity");
    st->rename_btn = sess.find("sc_rename");
    st->delete_btn = sess.find("sc_delete");
    st->hint = sess.find("sc_color_hint");
    st->opacity_slider = sess.find("sc_image_slider");
    const auto accent = app.light_theme ? alg_color{99, 82, 220, 255} : alg_color{156, 143, 250, 255};
    alg_widget_set_style_color_all(st->opacity_slider, ALG_STYLE_BACKGROUND,
        app.light_theme ? alg_color{212, 212, 224, 255} : alg_color{76, 76, 84, 255});
    alg_widget_set_style_color_all(st->opacity_slider, ALGUI_STYLE_PROGRESS_COLOR, accent);
    alg_widget_set_style_color_all(st->opacity_slider, ALGUI_STYLE_THUMB_COLOR, accent);
    alg_widget_set_style_number(st->opacity_slider, ALGUI_STYLE_THUMB_SIZE, 14, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->opacity_slider, ALGUI_STYLE_TRACK_THICKNESS, 4, ALG_STYLE_ANY_STATE);
    st->rebuild_labels();
    set_working_scheme(st, init_idx, false);
    algui_number_box_on_change(st->image_opacity, [](alg_widget, int32_t value, void* u) {
        static_cast<SysCfgState*>(u)->change_opacity(value);
    }, st);
    algui_slider_on_change(st->opacity_slider, [](alg_widget, float value, void* u) {
        static_cast<SysCfgState*>(u)->change_opacity(static_cast<int>(value + 0.5f));
    }, st);
    algui_combo_box_on_change(st->image_mode, [](alg_widget, int32_t mode, void* u) {
        auto* s = static_cast<SysCfgState*>(u);
        if (s->syncing || mode < 0) return;
        s->backdrop().mode = mode;
        s->colors_dirty = true;
        s->preview.update(*s->app, s->draft, s->working_light, false);
    }, st);
    algui_edit_box_on_change(st->image_path, [](alg_widget, void* u) {
        auto* s = static_cast<SysCfgState*>(u);
        if (s->syncing) return;
        // 手输路径时等输入停顿后再读盘。文件选择和清除操作直接刷新。
        s->cancel_path_timer();
        s->path_timer = alg_timer_start(s->app->engine, 220, 0, [](alg_engine, alg_timer id, void* arg) {
            auto* state = static_cast<SysCfgState*>(arg);
            if (state->path_timer != id) return;
            state->path_timer = 0;
            state->preview_path();
        }, s);
        if (!s->path_timer) s->preview_path();
    }, st);
    for (auto combo : {st->cmb_scheme, st->cmb_syntax_scheme}) {
        if (!combo) continue;
        algui_combo_box_on_change(combo, [](alg_widget, int32_t idx, void* u) {
            auto* s = static_cast<SysCfgState*>(u);
            if (s->syncing || idx == s->index || idx < 0) return;
            if (!s->validate_colors()) {
                s->syncing = true;
                for (auto box : {s->cmb_scheme, s->cmb_syntax_scheme})
                    algui_combo_box_set_selected(box, s->index);
                s->syncing = false;
                return;
            }
            s->flush_backdrop();
            set_working_scheme(s, idx, true);
        }, st);
    }

    if (alg_widget grid = sess.find("sc_color_grid")) {
        const bool lt = active_light_theme();
        const alg_color ink    = lt ? alg_color{30, 30, 36, 255}    : alg_color{228, 228, 228, 255};
        const alg_color inp_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 46, 255};
        const alg_color inp_bd = lt ? alg_color{196, 196, 208, 255} : alg_color{74, 74, 80, 255};
        const alg_color bd_foc = lt ? alg_color{99, 82, 220, 255}   : alg_color{124, 110, 236, 255};
        const alg_color caret  = lt ? alg_color{83, 66, 204, 255}   : alg_color{160, 148, 245, 255};
        const alg_rect zr{0, 0, 0, 0};

        auto on_picker_color = [](alg_widget, alg_color c, void* u) {
            auto* b = static_cast<ColorItemBinding*>(u);
            if (!b || !b->owner || b->owner->syncing) return;
            SysCfgState* s = b->owner;
            const int i = b->index;
            // 选区色默认保持半透明，避免取色板选色后实体色块遮挡代码文字
            if (kColorFields[i].member == &core::IdeCodeColorScheme::selection && c.a == 255) {
                c.a = s->working_light ? 160u : 185u;
            }
            const std::string hex = core::format_ide_hex_color(c.r, c.g, c.b, c.a);
            s->change_color(i, hex);
            s->syncing = true;
            if (s->hex_edits[i]) alg_widget_set_text(s->hex_edits[i], hex.c_str());
            s->syncing = false;
        };

        for (int row_i = 0; row_i * 3 < kFieldCount; ++row_i) {
            auto row_w = algui::row(algui::Ui(grid)).gap(12.0f);
            algui::layout_item(row_w.handle()).height(26.0f);
            for (int col_i = 0; col_i < 3; ++col_i) {
                const int idx = row_i * 3 + col_i;
                if (idx >= kFieldCount) {
                    auto pad = algui::row(algui::Ui(row_w.handle()));
                    algui::layout_item(pad.handle()).flex_grow(1.0f).height(24.0f);
                    continue;
                }
                auto cell = algui::row(algui::Ui(row_w.handle())).gap(5.0f);
                algui::layout_item(cell.handle()).flex_grow(1.0f).height(24.0f);

                alg_widget lbl = alg_label_create(cell.handle(), &zr, kColorFields[idx].label);
                alg_widget_set_font_size(lbl, 12.0f);
                alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, ink);
                algui::layout_item(lbl).width(54.0f).height(24.0f);

                alg_widget pk = algui_color_picker_create(cell.handle(), &zr);
                alg_widget_set_style_color_all(pk, ALGUI_STYLE_COLORPICK_BORDER, inp_bd);
                alg_widget_set_style_number(pk, ALGUI_STYLE_COLORPICK_INSET, 2.0f, ALG_STYLE_ANY_STATE);
                algui::layout_item(pk).width(32.0f).height(24.0f);
                algui_color_picker_on_change(pk, on_picker_color, &st->bindings[idx]);
                algui_color_picker_on_commit(pk, on_picker_color, &st->bindings[idx]);
                st->pickers[idx] = pk;

                alg_widget ed = alg_widget_create_ex(cell.handle(), ALGUI_CLASS_EDIT_BOX, &zr);
                alg_widget_set_font_size(ed, 12.0f);
                alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, inp_bg);
                alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, ink);
                alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR, inp_bd);
                alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, bd_foc, ALG_STATE_FOCUSED);
                alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR, caret);
                alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
                alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
                algui::layout_item(ed).flex_grow(1.0f).height(24.0f);
                algui_edit_box_on_change(ed, [](alg_widget w, void* u) {
                    auto* b = static_cast<ColorItemBinding*>(u);
                    if (!b || !b->owner || b->owner->syncing) return;
                    SysCfgState* s = b->owner;
                    const int i = b->index;
                    const char* raw = alg_widget_get_text(w);
                    uint8_t r = 0, g = 0, bch = 0, a = 255;
                    if (!raw || !core::parse_ide_hex_color(raw, r, g, bch, a)) return;
                    const std::string hex = core::format_ide_hex_color(r, g, bch, a);
                    s->change_color(i, hex);
                    s->syncing = true;
                    if (s->pickers[i]) algui_color_picker_set_color(s->pickers[i], {r, g, bch, a});
                    s->syncing = false;
                }, &st->bindings[idx]);
                st->hex_edits[idx] = ed;
            }
        }
        refresh_color_widgets(st);
        algui_layout_apply(alg_window_root(sess.win));
    }
}

bool handle_color_scheme_command(IdeApp& app, DialogSession& sess, SysCfgState* st, const char* cmd) {
    if (std::strcmp(cmd, "import_scheme") == 0 || std::strcmp(cmd, "export_scheme") == 0) {
        if (!st->validate_colors()) return true;
        st->flush_backdrop();
        const bool importing = std::strcmp(cmd, "import_scheme") == 0;
        open_ide_file_dialog(app, importing ? ALGUI_FILE_DLG_OPEN : ALGUI_FILE_DLG_SAVE,
            importing ? "导入配色方案" : "导出当前配色方案", "易镜配色方案 (*.json)|*.json",
            [st, alive = st->alive, importing](const std::string& path) {
                if (!*alive) return;
                if (importing) {
                    auto profile = core::import_code_theme(path, st->labels);
                    if (!profile) {
                        alg_widget_set_text(st->hint, profile.error().c_str());
                        return;
                    }
                    st->draft.profiles.push_back(std::move(*profile));
                    st->colors_dirty = true;
                    st->rebuild_labels();
                    set_working_scheme(st, static_cast<int>(st->labels.size()) - 1, true);
                    alg_widget_set_text(st->hint, "已导入并选中新方案，点击“应用”或“确定”保存，取消可放弃导入。");
                } else {
                    auto result = core::export_code_theme(path, st->snapshot(st->labels[st->index]));
                    alg_widget_set_text(st->hint, result ? "已导出 JSON，不含图片或本机路径。" : result.error().c_str());
                }
            }, true, sess.win, nullptr, "json");
        return true;
    }
    if (std::strcmp(cmd, "save_scheme") == 0 || std::strcmp(cmd, "rename_scheme") == 0) {
        const bool rename = std::strcmp(cmd, "rename_scheme") == 0;
        if ((rename && !st->profile()) || !st->validate_colors()) return true;
        st->flush_backdrop();
        open_ide_text_input_dialog(app, rename ? "重命名配色方案" : "保存配色方案",
            rename ? "方案名称" : "新方案名称（保存在本机）", rename ? st->profile()->name : "",
            [st, alive = st->alive, rename](const std::string& input) {
                if (!*alive) return;
                const auto start = input.find_first_not_of(" \t\r\n");
                if (start == std::string::npos) {
                    alg_widget_set_text(st->hint, "请输入方案名称。");
                    return;
                }
                const auto name = input.substr(start, input.find_last_not_of(" \t\r\n") - start + 1);
                if (rename && st->profile()->name == name) return;
                if (std::find(st->labels.begin(), st->labels.end(), name) != st->labels.end()) {
                    alg_widget_set_text(st->hint, "已有同名方案，请换一个名称。");
                    return;
                }
                int idx = st->index;
                if (rename) {
                    st->profile()->name = name;
                    st->colors_dirty = true;
                } else {
                    if (!st->save_new_scheme(name)) return;
                    idx = static_cast<int>(st->labels.size());
                }
                st->rebuild_labels();
                set_working_scheme(st, idx, true);
                if (!rename) alg_widget_set_text(st->hint, "方案已保存并启用，右上角多主题切换条已更新。");
            }, true, sess.win);
        return true;
    }
    if (std::strcmp(cmd, "delete_scheme") == 0) {
        if (!st->profile()) return true;
        const auto base = st->profile()->base;
        st->draft.profiles.erase(st->draft.profiles.begin() + (st->index - kBuiltins));
        st->draft.color_scheme = base;
        st->colors_dirty = true;
        st->rebuild_labels();
        set_working_scheme(st, scheme_index_of(st->draft, st->working_light), true);
        alg_widget_set_text(st->hint, "点击“应用”或“确定”保存删除操作，取消可放弃更改。");
        return true;
    }
    if (std::strcmp(cmd, "browse_image") == 0) {
        open_ide_file_dialog(app, ALGUI_FILE_DLG_OPEN, "选择代码背景图片",
            "图片文件 (含GIF动图)|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.svg|所有文件|*.*",
            [st, alive = st->alive](const std::string& path) {
                if (!*alive) return;
                alg_widget_set_text(st->image_path, path.c_str());
                st->preview_path();
            }, true, sess.win);
        return true;
    }
    if (std::strcmp(cmd, "clear_image") == 0) {
        alg_widget_set_text(st->image_path, "");
        st->preview_path();
        return true;
    }
    if (std::strcmp(cmd, "reset_colors") == 0) {
        st->colors() = {};
        st->colors_dirty = true;
        refresh_color_widgets(st);
        st->preview.update(app, st->draft, st->working_light);
        alg_widget_set_text(st->hint, "正在预览默认颜色，点击“应用”或“确定”保存。");
        return true;
    }
    return false;
}

} // namespace easycore_ide::dialogs_ide_detail::sys_config
