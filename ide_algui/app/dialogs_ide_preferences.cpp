#include "dialogs_ide_internal.hpp"
#include "dialogs_ide.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace easycore_ide {

using dialogs_ide_detail::dialog_number_value;

/// 提示表格设置对话框（表格线样式/颜色/粗细、字体与字号、七个文字角色颜色）
std::unique_ptr<DialogSession> open_hint_table_settings_dialog(
    IdeApp& app, bool show, alg_window custom_owner) {
    struct State {
        IdeApp*               app = nullptr;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);
        std::string           font_family;
    };
    auto* st = new State{&app, std::make_shared<bool>(true),
                         app.general_settings.hint_table_font_family.empty()
                             ? std::string(core::default_ide_hint_table_font_family())
                             : app.general_settings.hint_table_font_family};
    auto hex_from_color = [](alg_color c) -> std::string {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", static_cast<unsigned>(c.r),
                      static_cast<unsigned>(c.g), static_cast<unsigned>(c.b));
        return std::string(buf);
    };
    auto color_from_hex = [](const std::string& s, alg_color fallback) -> alg_color {
        alg_color c{};
        if (!algui_color_parse(s.c_str(), &c)) return fallback;
        c.a = 255;
        return c;
    };
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "hint_table", "提示表格设置",
        560, 470, false,
        [st, color_from_hex](DialogSession& sess) {
            const auto& g = st->app->general_settings;
            if (auto w = sess.find("ht_line_style")) {
                const std::string& s = g.hint_table_line_style;
                const int sel = (s == "dashed") ? 1 : (s == "dotted") ? 2 : (s == "dashdot") ? 3 : 0;
                algui_combo_box_set_selected(w, sel);
            }
            if (auto w = sess.find("ht_line_width")) {
                algui_number_box_set(w, std::clamp<int32_t>(g.hint_table_line_width, 1, 4));
            }
            if (auto w = sess.find("ht_line_color")) {
                algui_color_picker_set_color(w, color_from_hex(g.hint_table_line_color, alg_color{82, 91, 104, 255}));
            }
            if (auto w = sess.find("ht_font_label")) {
                const std::string t = g.hint_table_font_family + ", " +
                                      std::to_string(g.hint_table_font_size) + "px";
                alg_widget_set_text(w, t.c_str());
            }
            if (auto w = sess.find("ht_font_size")) {
                algui_number_box_set(w, std::clamp<int32_t>(g.hint_table_font_size, 8, 32));
            }
            if (auto w = sess.find("ht_font_bold")) {
                algui_check_box_set_checked(w, g.hint_table_font_bold ? 1 : 0);
            }
            for (int i = 0; i < static_cast<int>(core::kIdeHintRoleCount); ++i) {
                char id[16];
                std::snprintf(id, sizeof(id), "ht_col_%d", i);
                if (auto w = sess.find(id)) {
                    algui_color_picker_set_color(w, color_from_hex(g.hint_table_colors[static_cast<size_t>(i)],
                                                                   alg_color{154, 164, 178, 255}));
                }
            }
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                delete st;
            };
        },
        [st, hex_from_color, color_from_hex](DialogSession& sess, const char* cmd, const char*) {
            auto set_defaults = [&]() {
                const auto cols = core::default_ide_hint_table_colors();
                st->font_family = core::default_ide_hint_table_font_family();
                if (auto w = sess.find("ht_line_style")) algui_combo_box_set_selected(w, 0);
                if (auto w = sess.find("ht_line_width")) algui_number_box_set(w, 1);
                if (auto w = sess.find("ht_line_color")) {
                    algui_color_picker_set_color(w, color_from_hex(core::default_ide_hint_table_line_color(),
                                                                   alg_color{82, 91, 104, 255}));
                }
                if (auto w = sess.find("ht_font_label")) {
                    const std::string t = std::string(core::default_ide_hint_table_font_family()) + ", 12px";
                    alg_widget_set_text(w, t.c_str());
                }
                if (auto w = sess.find("ht_font_size")) algui_number_box_set(w, 12);
                if (auto w = sess.find("ht_font_bold")) algui_check_box_set_checked(w, 0);
                for (int i = 0; i < static_cast<int>(core::kIdeHintRoleCount); ++i) {
                    char id[16];
                    std::snprintf(id, sizeof(id), "ht_col_%d", i);
                    if (auto w = sess.find(id)) {
                        algui_color_picker_set_color(w, color_from_hex(cols[static_cast<size_t>(i)],
                                                                       alg_color{154, 164, 178, 255}));
                    }
                }
            };
            if (std::strcmp(cmd, "pick_ht_font") == 0) {
                DialogSession* sp = &sess;
                open_hint_table_font_dialog(
                    *st->app, true, [st, alive = st->alive, sp]() {
                        if (!*alive || !sp) return;
                        const auto& g2 = st->app->general_settings;
                        st->font_family = g2.hint_table_font_family.empty()
                            ? std::string(core::default_ide_hint_table_font_family())
                            : g2.hint_table_font_family;
                        if (auto lbl = sp->find("ht_font_label")) {
                            const std::string t = st->font_family + ", " +
                                                  std::to_string(g2.hint_table_font_size) + "px";
                            alg_widget_set_text(lbl, t.c_str());
                        }
                        if (auto n = sp->find("ht_font_size")) {
                            algui_number_box_set(n, std::clamp<int32_t>(g2.hint_table_font_size, 8, 32));
                        }
                    }, sess.win);
                return;
            }
            if (std::strcmp(cmd, "reset") == 0) {
                set_defaults();
                return;
            }
            if (std::strcmp(cmd, "ok") == 0) {
                auto& g = st->app->general_settings;
                if (!st->font_family.empty()) g.hint_table_font_family = st->font_family;
                if (auto w = sess.find("ht_line_style")) {
                    static const char* kStyles[] = {"solid", "dashed", "dotted", "dashdot"};
                    const int sel = std::clamp(algui_combo_box_selected(w), 0, 3);
                    g.hint_table_line_style = kStyles[sel];
                }
                if (auto w = sess.find("ht_line_width")) {
                    g.hint_table_line_width = std::clamp<int32_t>(dialog_number_value(w), 1, 4);
                }
                if (auto w = sess.find("ht_line_color")) {
                    g.hint_table_line_color = hex_from_color(algui_color_picker_color(w));
                }
                if (auto w = sess.find("ht_font_size")) {
                    g.hint_table_font_size = std::clamp<int32_t>(dialog_number_value(w), 8, 32);
                }
                if (auto w = sess.find("ht_font_bold")) {
                    g.hint_table_font_bold = algui_check_box_is_checked(w) != 0;
                }
                for (int i = 0; i < static_cast<int>(core::kIdeHintRoleCount); ++i) {
                    char id[16];
                    std::snprintf(id, sizeof(id), "ht_col_%d", i);
                    if (auto w = sess.find(id)) {
                        g.hint_table_colors[static_cast<size_t>(i)] = hex_from_color(algui_color_picker_color(w));
                    }
                }
                std::string err;
                if (!core::save_ide_general_settings(g, &err)) {
                    log_out(*st->app, ALG_CONSOLE_WARN, "保存提示表格设置失败：" + err);
                    return;
                }
                hint_table_refresh_settings(*st->app);
                if (st->app->window) alg_widget_invalidate(alg_window_root(st->app->window));
                sess.request_close();
            }
        },
        show);
}

/// 编译前 / 编译后单条动作编辑对话框（支持宏插入、内置 @hash 模板、外部程序浏览）
std::unique_ptr<DialogSession> open_build_action_edit_dialog(
    IdeApp& app,
    bool is_post_build,
    const core::IdeBuildAction& initial,
    std::function<void(const core::IdeBuildAction&)> on_ok,
    bool show,
    bool* out_zero_diag,
    alg_window custom_owner) {
    struct State {
        IdeApp*                                         app = nullptr;
        core::IdeBuildAction                            initial;
        std::function<void(const core::IdeBuildAction&)> on_ok;
        std::shared_ptr<bool>                           alive = std::make_shared<bool>(true);
    };
    auto* st = new State{&app, initial, std::move(on_ok)};
    const bool is_edit = !initial.command.empty();
    const char* title = is_post_build
        ? (is_edit ? "编辑编译后动作" : "添加编译后动作")
        : (is_edit ? "编辑编译前动作" : "添加编译前动作");

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "build_action_edit", title, 576, 336, false,
        [st](DialogSession& sess) {
            if (auto w = sess.find("bae_name")) alg_widget_set_text(w, st->initial.name.c_str());
            if (auto w = sess.find("bae_cmd")) {
                alg_widget_set_text(w, st->initial.command.c_str());
                alg_widget_set_focus(w);
            }
            if (auto w = sess.find("bae_enabled")) {
                algui_check_box_set_checked(w, st->initial.enabled ? 1 : 0);
            }
            if (auto w = sess.find("bae_ignore_fail")) {
                algui_check_box_set_checked(w, st->initial.ignore_failure ? 1 : 0);
            }
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            auto get_txt = [&](const char* id) -> std::string {
                if (auto w = sess.find(id)) {
                    const char* t = alg_widget_get_text(w);
                    return t ? std::string(t) : std::string{};
                }
                return {};
            };
            auto append_macro = [&](const char* token) {
                auto w = sess.find("bae_cmd");
                if (!w || !token) return;
                std::string cur = get_txt("bae_cmd");
                if (!cur.empty() && cur.back() != ' ' && cur.back() != '\t' &&
                    cur.back() != '"' && cur.back() != '=') {
                    cur.push_back(' ');
                }
                cur += token;
                alg_widget_set_text(w, cur.c_str());
                alg_widget_set_focus(w);
            };
            auto apply_hash_tpl = [&](const char* name_txt, const char* cmd_txt) {
                if (auto wn = sess.find("bae_name")) alg_widget_set_text(wn, name_txt);
                if (auto wc = sess.find("bae_cmd")) {
                    alg_widget_set_text(wc, cmd_txt);
                    alg_widget_set_focus(wc);
                }
            };
            auto trim_str = [](std::string s) {
                size_t b = 0, e = s.size();
                while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
                while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
                return s.substr(b, e - b);
            };

            if (std::strcmp(cmd, "browse_exe") == 0 && st->app) {
                std::shared_ptr<bool> alive = st->alive;
                alg_widget target = sess.find("bae_cmd");
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择外部可执行文件或脚本",
                    "可执行文件或脚本 (*.exe;*.bat;*.cmd;*.ps1;*.sh)|*.exe;*.bat;*.cmd;*.ps1;*.sh|所有文件|*.*",
                    [target, alive](const std::string& p) {
                        if (!alive || !*alive || !target || p.empty()) return;
                        const bool need_q = (p.find(' ') != std::string::npos);
                        const std::string quoted = need_q ? ("\"" + p + "\"") : p;
                        const char* raw = alg_widget_get_text(target);
                        std::string cur = raw ? std::string(raw) : std::string{};
                        size_t b = 0;
                        while (b < cur.size() && std::isspace(static_cast<unsigned char>(cur[b]))) ++b;
                        if (b >= cur.size()) {
                            cur = quoted + " \"$(TargetPath)\"";
                        } else {
                            if (cur.back() != ' ' && cur.back() != '\t') cur.push_back(' ');
                            cur += quoted;
                        }
                        alg_widget_set_text(target, cur.c_str());
                        alg_widget_set_focus(target);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "ins_target_path") == 0) {
                append_macro("\"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "ins_target_dir") == 0) {
                append_macro("\"$(TargetDir)\"");
            } else if (std::strcmp(cmd, "ins_target_name") == 0) {
                append_macro("$(TargetName)");
            } else if (std::strcmp(cmd, "ins_project_dir") == 0) {
                append_macro("\"$(ProjectDir)\"");
            } else if (std::strcmp(cmd, "ins_arch") == 0) {
                append_macro("$(Arch)");
            } else if (std::strcmp(cmd, "ins_mode") == 0) {
                append_macro("$(Mode)");
            } else if (std::strcmp(cmd, "ins_target_ext") == 0) {
                append_macro("$(TargetExt)");
            } else if (std::strcmp(cmd, "tpl_hash_both") == 0) {
                apply_hash_tpl("计算产物哈希 (MD5 + SHA-256)", "@hash md5,sha256 \"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "tpl_hash_md5") == 0) {
                apply_hash_tpl("计算产物 MD5", "@hash md5 \"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "tpl_hash_sha256") == 0) {
                apply_hash_tpl("计算产物 SHA-256", "@hash sha256 \"$(TargetPath)\"");
            } else if (std::strcmp(cmd, "ok") == 0) {
                const std::string c = trim_str(get_txt("bae_cmd"));
                if (c.empty()) {
                    if (auto wh = sess.find("bae_hint")) {
                        alg_widget_set_text(wh, "请输入要执行的命令行（例如 @hash md5,sha256 \"$(TargetPath)\" 或外部命令）");
                        alg_widget_set_style_color_all(wh, ALG_STYLE_TEXT_COLOR, {224, 92, 92, 255});
                    }
                    if (auto wc = sess.find("bae_cmd")) alg_widget_set_focus(wc);
                    return;
                }
                core::IdeBuildAction res;
                res.name = trim_str(get_txt("bae_name"));
                res.command = c;
                res.enabled = !sess.find("bae_enabled") || algui_check_box_is_checked(sess.find("bae_enabled")) != 0;
                res.ignore_failure = sess.find("bae_ignore_fail") &&
                                     algui_check_box_is_checked(sess.find("bae_ignore_fail")) != 0;
                if (st->on_ok) st->on_ok(res);
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// 首次启动视觉与交互风格向导（类 VS 引导：外观主题 + 传统/现代参数展开与悬停风格，支持实时预览与确认时统一保存）
std::unique_ptr<DialogSession> open_first_run_setup_dialog(
    IdeApp& app, bool show, bool* out_zero_diag) {
    struct State {
        IdeApp* app = nullptr;
        DialogSession* sess = nullptr;
        bool orig_light = false;
        bool working_light = false;
        bool committed = false;
        bool persist_to_disk = false;
        bool busy = false;
    };
    auto st = std::make_shared<State>();
    st->app = &app;
    st->orig_light = app.light_theme;
    st->working_light = app.light_theme;
    st->persist_to_disk = show || !ec::platform::env_get("EASYCORE_CONFIG").empty();

    auto sync_preset_radios = [](State* s) {
        if (!s || !s->sess || s->busy) return;
        s->busy = true;
        core::IdeEditorSettings probe;
        if (auto p = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
        if (auto h = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
        if (auto a = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(a) != 0;
        const int preset = probe.visual_interaction_preset();
        if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
        if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
        s->busy = false;
    };

    return open_json_dialog(
        app.engine, app.window, "first_run_setup", "欢迎使用易镜 — 选择外观与交互风格", 560, 446, false,
        [st, sync_preset_radios](DialogSession& sess) {
            st->sess = &sess;
            auto& a = *st->app;
            const auto& es = a.editor_settings;
            if (auto r = sess.find("fr_theme_dark")) {
                algui_radio_set_group(r, 200);
                algui_radio_set_checked(r, !st->working_light ? 1 : 0);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !checked || s->busy) return;
                    s->working_light = false;
                    if (s->app->light_theme) {
                        s->app->light_theme = false;
                        apply_ide_theme(*s->app);
                    }
                }, st.get());
            }
            if (auto r = sess.find("fr_theme_light")) {
                algui_radio_set_group(r, 200);
                algui_radio_set_checked(r, st->working_light ? 1 : 0);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !checked || s->busy) return;
                    s->working_light = true;
                    if (!s->app->light_theme) {
                        s->app->light_theme = true;
                        apply_ide_theme(*s->app);
                    }
                }, st.get());
            }
            if (auto p = sess.find("fr_param_expand")) {
                algui_combo_box_set_selected(p, std::clamp(es.param_expand_style, 0, 1));
                algui_combo_box_on_change(p, [](alg_widget, int32_t, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto w = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                    const int preset = probe.visual_interaction_preset();
                    if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
                    if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            if (auto h = sess.find("fr_hover_style")) {
                algui_combo_box_set_selected(h, std::clamp(es.hover_tip_style, 0, 1));
                algui_combo_box_on_change(h, [](alg_widget, int32_t, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto w = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                    const int preset = probe.visual_interaction_preset();
                    if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
                    if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            if (auto chk = sess.find("fr_auto_sig")) {
                algui_check_box_set_checked(chk, es.auto_signature_help ? 1 : 0);
                alg_widget_on_click(chk, [](alg_widget, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto w = s->sess->find("fr_param_expand")) probe.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_hover_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
                    if (auto w = s->sess->find("fr_auto_sig")) probe.auto_signature_help = algui_check_box_is_checked(w) != 0;
                    const int preset = probe.visual_interaction_preset();
                    if (auto rc = s->sess->find("fr_style_classic")) algui_radio_set_checked(rc, preset == 0 ? 1 : 0);
                    if (auto rm = s->sess->find("fr_style_modern")) algui_radio_set_checked(rm, preset == 1 ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            auto apply_radio_preset = [](State* s, int preset) {
                if (!s || !s->sess || s->busy) return;
                s->busy = true;
                core::IdeEditorSettings probe;
                probe.apply_visual_interaction_preset(preset);
                if (auto p = s->sess->find("fr_param_expand")) algui_combo_box_set_selected(p, probe.param_expand_style);
                if (auto h = s->sess->find("fr_hover_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                if (auto chk = s->sess->find("fr_auto_sig")) algui_check_box_set_checked(chk, probe.auto_signature_help ? 1 : 0);
                s->busy = false;
            };
            (void)apply_radio_preset;
            if (auto r = sess.find("fr_style_classic")) {
                algui_radio_set_group(r, 201);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || !checked || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    probe.apply_visual_interaction_preset(0);
                    if (auto p = s->sess->find("fr_param_expand")) algui_combo_box_set_selected(p, probe.param_expand_style);
                    if (auto h = s->sess->find("fr_hover_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                    if (auto chk = s->sess->find("fr_auto_sig")) algui_check_box_set_checked(chk, probe.auto_signature_help ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            if (auto r = sess.find("fr_style_modern")) {
                algui_radio_set_group(r, 201);
                algui_radio_on_change(r, [](alg_widget, int32_t checked, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->sess || !checked || s->busy) return;
                    s->busy = true;
                    core::IdeEditorSettings probe;
                    probe.apply_visual_interaction_preset(1);
                    if (auto p = s->sess->find("fr_param_expand")) algui_combo_box_set_selected(p, probe.param_expand_style);
                    if (auto h = s->sess->find("fr_hover_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                    if (auto chk = s->sess->find("fr_auto_sig")) algui_check_box_set_checked(chk, probe.auto_signature_help ? 1 : 0);
                    s->busy = false;
                }, st.get());
            }
            sync_preset_radios(st.get());

            auto prev_cleanup = std::move(sess.cleanup);
            sess.cleanup = [prev_cleanup = std::move(prev_cleanup), st]() mutable {
                if (st && st->app && !st->committed) {
                    if (st->app->light_theme != st->orig_light) {
                        st->app->light_theme = st->orig_light;
                        apply_ide_theme(*st->app);
                    }
                    if (!st->app->general_settings.onboarding_done) {
                        st->app->general_settings.onboarding_done = true;
                        if (st->persist_to_disk) {
                            (void)core::save_ide_general_settings(st->app->general_settings);
                        }
                    }
                }
                if (st) st->sess = nullptr;
                if (prev_cleanup) prev_cleanup();
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                auto& a = *st->app;
                if (auto p = sess.find("fr_param_expand")) {
                    a.editor_settings.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                }
                if (auto h = sess.find("fr_hover_style")) {
                    a.editor_settings.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                }
                if (auto chk = sess.find("fr_auto_sig")) {
                    a.editor_settings.auto_signature_help = algui_check_box_is_checked(chk) != 0;
                }
                a.light_theme = st->working_light;
                a.general_settings.light_theme = a.light_theme;
                a.general_settings.light_theme_explicit = true;
                a.general_settings.onboarding_done = true;
                st->committed = true;
                apply_ide_theme(a);
                apply_code_editor_settings(a);
                sync_title_theme_switcher(a);
                if (st->persist_to_disk) {
                    (void)core::save_ide_editor_settings(a.editor_settings);
                    (void)core::save_ide_general_settings(a.general_settings);
                }
                log_out(a, ALG_CONSOLE_INFO,
                        std::string("已应用外观与交互风格：") +
                            (a.light_theme ? "浅色主题" : "深色主题") + " · " +
                            (a.editor_settings.visual_interaction_preset() == 0 ? "传统视觉风格"
                           : a.editor_settings.visual_interaction_preset() == 1 ? "现代视觉风格"
                                                                                : "自定义风格"));
                sess.request_close();
            } else if (std::strcmp(cmd, "skip") == 0 || std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
