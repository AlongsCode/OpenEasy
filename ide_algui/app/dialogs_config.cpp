#include "ide_app.hpp"
#include "ide_core/ide_lib_usage.hpp"
#include "ide_core/ide_pinyin.hpp"
#include "ide_core/ide_window_types.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace easycore_ide {


//  第 2 批核心业务对话框（DLG 281 / 635 / 286 / 321 / 30773）

/// DLG 635：编译条件设置对话框（可独立打开，也可由程序配置对话框嵌套打开）
std::unique_ptr<DialogSession> open_compile_cond_dialog(
    IdeApp& app, const std::string& init_name,
    const std::string& init_macros,
    std::function<void(const std::string&, const std::string&)> on_ok,
    bool show, bool* out_zero_diag, alg_window custom_owner) {
    struct State {
        IdeApp* app = nullptr;
        std::string init_name;
        std::string init_macros;
        std::function<void(const std::string&, const std::string&)> on_ok;
    };
    auto* st = new State{&app, init_name, init_macros, std::move(on_ok)};
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "compile_cond", "编译条件设置",
        510, 250, false,
        [st](DialogSession& sess) {
            if (auto w = sess.find("cc_name")) alg_widget_set_text(w, st->init_name.c_str());
            if (auto w = sess.find("cc_macros")) alg_widget_set_text(w, st->init_macros.c_str());
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                const std::string name = sess.find("cc_name") ? alg_widget_get_text(sess.find("cc_name")) : "";
                const std::string macros = sess.find("cc_macros") ? alg_widget_get_text(sess.find("cc_macros")) : "";
                for (const auto& macro : eobjparse::sections::BuiltinCompileMacros()) {
                    if (eobjparse::sections::MacroListContains(macros, macro.name) &&
                        !eobjparse::sections::MacroListContains(st->init_macros, macro.name)) {
                        const auto message = std::string(macro.name) + " 是内置宏，请从列表中移除或改名。";
                        if (auto w = sess.find("cc_hint")) alg_widget_set_text(w, message.c_str());
                        return;
                    }
                }
                if (!name.empty()) {
                    if (st->on_ok) st->on_ok(name, macros);
                    else log_out(*st->app, ALG_CONSOLE_INFO, "编译条件已保存: " + name + " = [" + macros + "]");
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 281：程序配置对话框（程序信息 / 作者信息 / 编译条件 / 易模块 / 其它 5 页签，对齐经典易语言 5.95 与 MFC）
std::unique_ptr<DialogSession> open_program_config_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    if (app.debug_readonly) return {};
    struct CondRow {
        std::string name;
        std::string macros;
        bool        active = false;
    };
    struct State {
        IdeApp*                  app = nullptr;
        std::vector<CondRow>     conds;
        std::vector<std::string> target_labels;
        eobjparse::bytes         working_icon;
        bool                     icon_touched = false;
        bool                     mod_clear_requested = false;
        bool                     src_clear_requested = false;
        std::shared_ptr<bool>    alive = std::make_shared<bool>(true);

        alg_widget tabs = 0;
        alg_widget type_cmb = 0;
        alg_widget icon_edit = 0;
        alg_widget clear_icon_btn = 0;
        alg_widget cond_list = 0;
        alg_widget mod_status = 0;
        alg_widget mod_clear_btn = 0;
        alg_widget mod_old_pw = 0;
        alg_widget mod_new_pw = 0;
        alg_widget mod_confirm_pw = 0;
        alg_widget mod_hint = 0;
        alg_widget mod_hint_count = 0;
        alg_widget src_status = 0;
        alg_widget src_clear_btn = 0;
        alg_widget src_old_pw = 0;
        alg_widget src_new_pw = 0;
        alg_widget src_confirm_pw = 0;
        alg_widget compiler_plugin = 0;
        alg_widget export_class_methods = 0;
        alg_widget android_btn = 0;
        alg_widget footer_hint = 0;

        using Target = eobjparse::sections::CompileTarget;
        std::vector<Target> targets{
#ifdef _WIN32
            Target::WindowsForm, Target::WindowsConsole, Target::WindowsDll,
            Target::WindowsModule, Target::LinuxConsole, Target::LinuxModule,
#else
            Target::LinuxConsole, Target::LinuxModule, Target::WindowsConsole,
            Target::WindowsDll, Target::WindowsModule,
#endif
        };

        void init_targets() {
            if (!type_cmb) return;
            const Target current = app && app->project_doc.loaded
                ? app->project_doc.raw.systemInfo.target : targets.front();
            // The platform selector in the build toolbar owns UniversalApp output;
            // experimental mobile native projects keep their own e26 mobile toolchain target.
            if (current == Target::UniversalApp || eobjparse::sections::IsMobileNativeTarget(current)) {
                targets = {current};
                alg_widget_set_enabled(type_cmb, 0);
            }
            // Preserve a target that this host cannot create (e.g. WinForm on Linux).
            if (std::ranges::find(targets, current) == targets.end()) targets.push_back(current);
            int32_t index = 0;
            for (const auto t : targets) {
                if (t == current) index = static_cast<int32_t>(target_labels.size());
                auto& text = target_labels.emplace_back(eobjparse::sections::CompileTargetName(t));
                if (t == Target::WindowsDll) text += " (DLL)";
                if (t == Target::WindowsModule || t == Target::LinuxModule) text += " (.ec)";
            }
            const auto model = make_string_vec_model(&target_labels);
            algui_combo_box_set_model(type_cmb, &model);
            algui_combo_box_set_selected(type_cmb, index);
        }

        Target selected_target() const noexcept {
            const auto idx = type_cmb ? algui_combo_box_selected(type_cmb) : -1;
            if (idx >= 0 && static_cast<size_t>(idx) < targets.size()) return targets[idx];
            return app && app->project_doc.loaded ? app->project_doc.raw.systemInfo.target : targets.front();
        }

        bool is_module_target() const noexcept {
            using CT = eobjparse::sections::CompileTarget;
            const auto t = selected_target();
            return t == CT::WindowsModule || t == CT::LinuxModule;
        }

        bool is_dll_target() const noexcept {
            return selected_target() == eobjparse::sections::CompileTarget::WindowsDll;
        }

        void set_footer_message(const std::string& msg, bool is_error) const {
            if (!footer_hint) return;
            const bool lt = active_light_theme();
            const alg_color col = is_error
                ? (lt ? alg_color{220, 38, 38, 255} : alg_color{243, 139, 168, 255})
                : (lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});
            alg_widget_set_style_color_all(footer_hint, ALG_STYLE_TEXT_COLOR, col);
            alg_widget_set_text(footer_hint, msg.c_str());
        }

        void show_validation_error(int32_t tab_index, alg_widget focus_w, const std::string& msg) const {
            if (tabs && tab_index >= 0) {
                algui_tab_set_selected(tabs, tab_index);
            }
            // The single-line footer fits the conflict. Keep the full guidance in Output.
            const auto end = focus_w == type_cmb ? msg.find("。") : std::string::npos;
            set_footer_message(end == std::string::npos ? "错误：" + msg
                : msg.substr(0, end + std::string_view("。").size()), true);
            if (app) log_out(*app, ALG_CONSOLE_WARN, "程序配置校验未通过：" + msg);
            if (focus_w) {
                alg_widget_set_focus(focus_w);
                if (alg_widget_kind_of(focus_w) == ALG_WIDGET_EDIT_BOX) {
                    algui_edit_box_shake(focus_w);
                }
            }
        }

        void sync_icon_ui() const {
            if (icon_edit) {
                const std::string summary = core::format_project_icon_summary(working_icon);
                alg_widget_set_text(icon_edit, summary.c_str());
            }
            if (clear_icon_btn) {
                alg_widget_set_enabled(clear_icon_btn, working_icon.empty() ? 0 : 1);
            }
        }

        void sync_mod_hint_count() const {
            if (!mod_hint_count) return;
            const char* raw_txt = mod_hint ? alg_widget_get_text(mod_hint) : "";
            const std::string_view sv = raw_txt ? std::string_view(raw_txt) : std::string_view{};
            const size_t chars = core::count_utf8_codepoints(sv);
            const bool over = chars > core::kMaxModulePasswordHintChars ||
                              sv.size() > core::kMaxModulePasswordHintBytes;
            const std::string label = std::to_string(chars) + " / " +
                                      std::to_string(core::kMaxModulePasswordHintChars) +
                                      (over ? " 字 (超限)" : " 字");
            const bool lt = active_light_theme();
            const alg_color col = over
                ? (lt ? alg_color{220, 38, 38, 255} : alg_color{243, 139, 168, 255})
                : (lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});
            alg_widget_set_style_color_all(mod_hint_count, ALG_STYLE_TEXT_COLOR, col);
            alg_widget_set_text(mod_hint_count, label.c_str());
        }

        void sync_target_dependent_ui() const {
            const bool mod = is_module_target();
            const bool dll = is_dll_target();
            const bool has_mod_pw =
                app && app->project_doc.loaded && app->project_doc.raw.auxInfo3.HasPassword();
            const bool eff_mod_pw = has_mod_pw && !mod_clear_requested;

            if (mod_old_pw)     alg_widget_set_enabled(mod_old_pw, (mod && eff_mod_pw) ? 1 : 0);
            if (mod_new_pw)     alg_widget_set_enabled(mod_new_pw, mod ? 1 : 0);
            if (mod_confirm_pw) alg_widget_set_enabled(mod_confirm_pw, mod ? 1 : 0);
            if (mod_hint)       alg_widget_set_enabled(mod_hint, mod ? 1 : 0);
            if (mod_clear_btn)  alg_widget_set_enabled(mod_clear_btn, (mod && eff_mod_pw) ? 1 : 0);
            if (mod_status) {
                const char* text = !mod
                    ? "当前状态：非易语言模块目标（切换为易语言模块后可配置）"
                    : mod_clear_requested
                        ? "当前状态：待清除编译密码（点击「确定」保存生效）"
                        : has_mod_pw
                            ? "当前状态：已设置密码（编译 .ec 时自动 WTLE 加密保护）"
                            : "当前状态：未设置密码";
                alg_widget_set_text(mod_status, text);
            }

            const bool has_src_pw =
                app && app->project_doc.loaded && !app->project_doc.source_password.empty();
            const bool eff_src_pw = has_src_pw && !src_clear_requested;
            if (src_old_pw)    alg_widget_set_enabled(src_old_pw, eff_src_pw ? 1 : 0);
            if (src_clear_btn) alg_widget_set_enabled(src_clear_btn, eff_src_pw ? 1 : 0);
            if (src_status) {
                const char* text = src_clear_requested
                    ? "源程序加密状态：待取消加密（点击「确定」并保存后生效）"
                    : has_src_pw
                        ? "源程序加密状态：已加密（WTLE 密码保护）"
                        : "源程序加密状态：未加密";
                alg_widget_set_text(src_status, text);
            }
            if (export_class_methods) {
                alg_widget_set_enabled(export_class_methods, dll ? 1 : 0);
            }
            if (android_btn) {
                alg_widget_set_visible(android_btn, selected_target() == Target::UniversalApp ? 1 : 0);
            }
        }
    };
    auto* st = new State();
    st->app = &app;
    if (app.project_doc.loaded) {
        st->working_icon = app.project_doc.raw.program.programIcon;
    }
    if (app.project_doc.loaded && app.project_doc.raw.compileConditions.present) {
        const auto& cc = app.project_doc.raw.compileConditions;
        const size_t n = std::max(cc.labels.size(), cc.macros.size());
        for (size_t i = 0; i < n; ++i) {
            CondRow r;
            r.name = i < cc.labels.size() ? cc.labels[i] : ("条件" + std::to_string(i + 1));
            r.macros = i < cc.macros.size() ? cc.macros[i] : "";
            r.active = (cc.activeIndex >= 0 && static_cast<size_t>(cc.activeIndex) == i);
            st->conds.push_back(std::move(r));
        }
    } else if (!app.project_doc.loaded) {
        st->conds = {
            {"Debug_本地调试", "DEBUG, TRACE_LOG, WIN64", true},
            {"Release_正式发布", "NDEBUG, OPTIMIZE_SIZE, WIN64", false},
            {"Linux_跨平台构建", "LINUX, X11_BACKEND, NDEBUG", false},
        };
    }

    auto rebuild_conds = [](State* s, int32_t select_row = -1) {
        if (!s || !s->cond_list) return;
        algui::ListView lv(s->cond_list);
        lv.clear_rows();
        for (const auto& c : s->conds) {
            const std::string title = (c.active ? "★ " : "   ") + c.name;
            const char* cells[3] = {title.c_str(), c.macros.c_str(), c.active ? "已激活" : ""};
            lv.add_row(cells, 3);
        }
        if (select_row >= 0 && select_row < static_cast<int32_t>(s->conds.size())) {
            algui_list_view_set_selected(s->cond_list, select_row);
        } else if (!s->conds.empty()) {
            algui_list_view_set_selected(s->cond_list, 0);
        }
    };

    return open_json_dialog(
        app.engine, app.window, "program_config", "程序配置", 596, 488, false,
        [st, rebuild_conds](DialogSession& sess) {
            st->tabs                 = sess.find("pc_tabs");
            st->type_cmb             = sess.find("pc_type");
            st->icon_edit            = sess.find("pc_icon");
            st->clear_icon_btn       = sess.find("pc_clear_icon");
            st->cond_list            = sess.find("pc_cond_list");
            st->mod_status           = sess.find("pc_mod_status");
            st->mod_clear_btn        = sess.find("pc_mod_clear_btn");
            st->mod_old_pw           = sess.find("pc_mod_old_pw");
            st->mod_new_pw           = sess.find("pc_mod_new_pw");
            st->mod_confirm_pw       = sess.find("pc_mod_confirm_pw");
            st->mod_hint             = sess.find("pc_mod_hint");
            st->mod_hint_count       = sess.find("pc_mod_hint_count");
            st->src_status           = sess.find("pc_src_status");
            st->src_clear_btn        = sess.find("pc_src_clear_btn");
            st->src_old_pw           = sess.find("pc_src_old_pw");
            st->src_new_pw           = sess.find("pc_src_new_pw");
            st->src_confirm_pw       = sess.find("pc_src_confirm_pw");
            st->compiler_plugin      = sess.find("pc_compiler_plugin");
            st->export_class_methods = sess.find("pc_export_class_methods");
            st->android_btn          = sess.find("pc_android");
            st->footer_hint          = sess.find("pc_footer_hint");

            if (st->mod_hint) {
                algui_edit_box_set_max_length(
                    st->mod_hint, static_cast<int32_t>(core::kMaxModulePasswordHintChars));
                algui_edit_box_on_change(
                    st->mod_hint,
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_mod_hint_count();
                    },
                    st);
            }
            if (st->compiler_plugin) {
                algui_edit_box_set_max_length(
                    st->compiler_plugin,
                    static_cast<int32_t>(eobjparse::sections::kUserInfoCompilerPluginBytes));
            }

            if (st->app && st->app->project_doc.loaded) {
                const auto& raw = st->app->project_doc.raw;
                const auto& u = raw.userInfo;
                auto set_txt = [&](const char* id, const std::string& val) {
                    if (alg_widget w = sess.find(id)) alg_widget_set_text(w, val.c_str());
                };
                std::string desc_only;
                std::string remark_only;
                core::split_program_description_and_remark(u.programDescription, desc_only, remark_only);

                set_txt("pc_name", u.programName);
                set_txt("pc_desc", desc_only);
                set_txt("pc_note", remark_only);
                set_txt("pc_debug_args", raw.program.debugCommand);
                set_txt("pc_author", u.author);
                set_txt("pc_zip", u.postalCode);
                set_txt("pc_addr", u.address);
                set_txt("pc_phone", u.phone);
                set_txt("pc_fax", u.fax);
                set_txt("pc_email", u.email);
                set_txt("pc_home", u.homepage);
                set_txt("pc_copyright", u.copyright);
                set_txt("pc_mod_hint", raw.auxInfo3.hint);
                set_txt("pc_compiler_plugin", u.compilerPlugin);
                if (alg_widget w = sess.find("pc_ver1")) algui_number_box_set(w, static_cast<int32_t>(u.major));
                if (alg_widget w = sess.find("pc_ver2")) algui_number_box_set(w, static_cast<int32_t>(u.minor));
                if (alg_widget w = sess.find("pc_ver3")) algui_number_box_set(w, static_cast<int32_t>(u.build));
                if (alg_widget w = sess.find("pc_ver4")) algui_number_box_set(w, static_cast<int32_t>(u.revision));
                if (alg_widget w = sess.find("pc_write_ver")) {
                    algui_check_box_set_checked(w, (u.omitVersion == 0u && u.writeVersionInApp) ? 1 : 0);
                }
                if (st->export_class_methods) {
                    algui_check_box_set_checked(st->export_class_methods, u.exportPublicClassMethods ? 1 : 0);
                }
            }
            st->init_targets();
            if (st->type_cmb) {
                algui_combo_box_on_change(
                    st->type_cmb,
                    [](alg_widget, int32_t, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_target_dependent_ui();
                    },
                    st);
            }
            if (st->cond_list) {
                alg_list_column cols[3]{
                    {"条件名称", 156.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"条件宏列表", 184.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态", 0.0f, 56.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->cond_list, cols, 3);
                rebuild_conds(st, 0);
            }
            st->sync_icon_ui();
            st->sync_mod_hint_count();
            st->sync_target_dependent_ui();
            if (st->selected_target() == State::Target::UniversalApp)
                st->set_footer_message("全平台程序请在编译工具栏选择 Windows、Linux 或 Android 目标。", false);
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                delete st;
            };
        },
        [st, rebuild_conds](DialogSession& sess, const char* cmd, const char*) {
            auto get_txt = [&](const char* id) -> std::string {
                if (alg_widget w = sess.find(id)) {
                    const char* t = alg_widget_get_text(w);
                    return t ? std::string(t) : std::string{};
                }
                return {};
            };
            const int32_t sel = st->cond_list ? algui_list_view_selected(st->cond_list) : -1;
            if (std::strcmp(cmd, "android_settings") == 0) {
                if (st->app->project_doc.path_utf8.empty()) {
                    st->set_footer_message("请先保存工程，再设置 Android 打包选项。", true);
                    return;
                }
                open_android_settings(*st->app, true, nullptr, sess.win);
                return;
            }
            if (std::strcmp(cmd, "browse_icon") == 0) {
                std::shared_ptr<bool> alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择程序图标", "图标文件 (*.ico)|*.ico|所有文件|*.*",
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive) return;
                        eobjparse::bytes loaded_icon;
                        std::string err;
                        if (!core::load_project_icon_from_file(p, loaded_icon, err)) {
                            st->set_footer_message("错误：" + err, true);
                            if (st->app) log_out(*st->app, ALG_CONSOLE_WARN, "读取程序图标失败：" + err);
                            return;
                        }
                        st->working_icon = std::move(loaded_icon);
                        st->icon_touched = true;
                        st->sync_icon_ui();
                        st->set_footer_message(
                            "已载入图标：" + core::format_project_icon_summary(st->working_icon), false);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "clear_icon") == 0) {
                st->working_icon.clear();
                st->icon_touched = true;
                st->sync_icon_ui();
                st->set_footer_message("已清除自定义程序图标（将恢复默认图标），点击「确定」生效。", false);
            } else if (std::strcmp(cmd, "clear_mod_pw") == 0) {
                if (!st->app || !st->app->project_doc.loaded || !st->is_module_target()) return;
                if (!st->app->project_doc.raw.auxInfo3.HasPassword() || st->mod_clear_requested) return;
                const std::string old_pw = get_txt("pc_mod_old_pw");
                if (old_pw.empty()) {
                    st->show_validation_error(3, st->mod_old_pw, "请先在「旧密码」栏输入当前编译密码，再点击「清除密码」");
                    return;
                }
                if (old_pw != st->app->project_doc.raw.auxInfo3.password) {
                    st->show_validation_error(3, st->mod_old_pw, "易模块旧密码不正确");
                    return;
                }
                st->mod_clear_requested = true;
                if (st->mod_old_pw)     alg_widget_set_text(st->mod_old_pw, "");
                if (st->mod_new_pw)     alg_widget_set_text(st->mod_new_pw, "");
                if (st->mod_confirm_pw) alg_widget_set_text(st->mod_confirm_pw, "");
                st->sync_target_dependent_ui();
                st->set_footer_message("已标记清除易模块编译密码，点击「确定」保存生效。", false);
            } else if (std::strcmp(cmd, "clear_src_pw") == 0) {
                if (!st->app || !st->app->project_doc.loaded) return;
                if (st->app->project_doc.source_password.empty() || st->src_clear_requested) return;
                const std::string old_pw = get_txt("pc_src_old_pw");
                if (old_pw.empty()) {
                    st->show_validation_error(4, st->src_old_pw, "请先在「旧密码」栏输入当前源程序密码，再点击「取消加密」");
                    return;
                }
                if (old_pw != st->app->project_doc.source_password) {
                    st->show_validation_error(4, st->src_old_pw, "源程序旧密码不正确");
                    return;
                }
                st->src_clear_requested = true;
                if (st->src_old_pw)     alg_widget_set_text(st->src_old_pw, "");
                if (st->src_new_pw)     alg_widget_set_text(st->src_new_pw, "");
                if (st->src_confirm_pw) alg_widget_set_text(st->src_confirm_pw, "");
                st->sync_target_dependent_ui();
                st->set_footer_message("已标记取消源程序 WTLE 加密，点击「确定」并在下次保存时生效。", false);
            } else if (std::strcmp(cmd, "cond_add") == 0) {
                open_compile_cond_dialog(
                    *st->app, "新条件_" + std::to_string(st->conds.size() + 1), "",
                    [st, rebuild_conds](const std::string& nm, const std::string& mc) {
                        st->conds.push_back(CondRow{nm, mc, st->conds.empty()});
                        rebuild_conds(st, static_cast<int32_t>(st->conds.size()) - 1);
                    },
                    true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "cond_copy") == 0 && sel >= 0 &&
                       sel < static_cast<int32_t>(st->conds.size())) {
                CondRow cp = st->conds[static_cast<size_t>(sel)];
                cp.name += "_副本";
                cp.active = false;
                st->conds.push_back(std::move(cp));
                rebuild_conds(st, static_cast<int32_t>(st->conds.size()) - 1);
            } else if (std::strcmp(cmd, "cond_edit") == 0 && sel >= 0 &&
                       sel < static_cast<int32_t>(st->conds.size())) {
                const auto& cur = st->conds[static_cast<size_t>(sel)];
                open_compile_cond_dialog(
                    *st->app, cur.name, cur.macros,
                    [st, rebuild_conds, sel](const std::string& nm, const std::string& mc) {
                        if (sel >= 0 && sel < static_cast<int32_t>(st->conds.size())) {
                            st->conds[static_cast<size_t>(sel)].name = nm;
                            st->conds[static_cast<size_t>(sel)].macros = mc;
                            rebuild_conds(st, sel);
                        }
                    },
                    true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "cond_del") == 0 && sel >= 0 &&
                       sel < static_cast<int32_t>(st->conds.size())) {
                st->conds.erase(st->conds.begin() + sel);
                rebuild_conds(st, std::min(sel, static_cast<int32_t>(st->conds.size()) - 1));
            } else if (std::strcmp(cmd, "cond_toggle") == 0 && sel >= 0 &&
                       sel < static_cast<int32_t>(st->conds.size())) {
                const bool next = !st->conds[static_cast<size_t>(sel)].active;
                for (auto& c : st->conds) c.active = false;
                st->conds[static_cast<size_t>(sel)].active = next;
                rebuild_conds(st, sel);
            } else if (std::strcmp(cmd, "ok") == 0) {
                const std::string nm = get_txt("pc_name");
                const int v1 = std::clamp(sess.find("pc_ver1") ? algui_number_box_get(sess.find("pc_ver1")) : 1, 0, 65535);
                const int v2 = std::clamp(sess.find("pc_ver2") ? algui_number_box_get(sess.find("pc_ver2")) : 0, 0, 65535);
                const int v3 = std::clamp(sess.find("pc_ver3") ? algui_number_box_get(sess.find("pc_ver3")) : 0, 0, 65535);
                const int v4 = std::clamp(sess.find("pc_ver4") ? algui_number_box_get(sess.find("pc_ver4")) : 0, 0, 65535);

                const std::string desc_txt   = get_txt("pc_desc");
                const std::string note_txt   = get_txt("pc_note");
                const std::string debug_args = get_txt("pc_debug_args");
                const std::string plugin_txt = get_txt("pc_compiler_plugin");

                const std::string mod_old_txt     = get_txt("pc_mod_old_pw");
                const std::string mod_new_txt     = get_txt("pc_mod_new_pw");
                const std::string mod_confirm_txt = get_txt("pc_mod_confirm_pw");
                const std::string mod_hint_txt    = get_txt("pc_mod_hint");
                const bool mod_pw_edited = !mod_old_txt.empty() || !mod_new_txt.empty() || !mod_confirm_txt.empty();
                const bool mod_change_pw = mod_pw_edited || st->mod_clear_requested;

                const std::string src_old_txt     = get_txt("pc_src_old_pw");
                const std::string src_new_txt     = get_txt("pc_src_new_pw");
                const std::string src_confirm_txt = get_txt("pc_src_confirm_pw");
                const bool src_pw_edited = !src_old_txt.empty() || !src_new_txt.empty() || !src_confirm_txt.empty();
                const bool src_change_pw = src_pw_edited || st->src_clear_requested;

                if (st->app && ensure_project_doc_ready(*st->app)) {
                    auto& doc = st->app->project_doc;
                    auto& raw = doc.raw;
                    const auto prev_target = raw.systemInfo.target;
                    const auto next_target = st->selected_target();
                    if (auto error = core::project_target_change_error(raw, next_target); !error.empty()) {
                        st->show_validation_error(0, st->type_cmb, error);
                        return;
                    }

                    // 1. 全量前置校验（任何一项失败均不落盘，切回对应页签并提示）
                    std::string val_err;
                    if (!core::validate_compiler_plugin_name(plugin_txt, raw.Charset(), val_err)) {
                        st->show_validation_error(4, st->compiler_plugin, val_err);
                        return;
                    }

                    const bool mod_target = st->is_module_target();
                    const std::string eff_mod_old =
                        st->mod_clear_requested ? raw.auxInfo3.password : mod_old_txt;
                    const std::string eff_mod_new =
                        mod_pw_edited ? mod_new_txt : std::string{};
                    const std::string eff_mod_confirm =
                        mod_pw_edited ? mod_confirm_txt : std::string{};
                    if (mod_target) {
                        eobjparse::Project probe_mod;
                        probe_mod.systemInfo = raw.systemInfo;
                        probe_mod.hasSystemInfo = raw.hasSystemInfo;
                        probe_mod.auxInfo3 = raw.auxInfo3;
                        if (!core::apply_module_protection_change(
                                probe_mod, eff_mod_old, eff_mod_new, eff_mod_confirm,
                                mod_change_pw, mod_hint_txt, val_err)) {
                            alg_widget focus_w = (val_err.find("旧密码") != std::string::npos) ? st->mod_old_pw
                                               : (val_err.find("提示") != std::string::npos)   ? st->mod_hint
                                                                                               : st->mod_confirm_pw;
                            st->show_validation_error(3, focus_w, val_err);
                            return;
                        }
                    }

                    const std::string eff_src_old =
                        st->src_clear_requested ? doc.source_password : src_old_txt;
                    const std::string eff_src_new =
                        src_pw_edited ? src_new_txt : std::string{};
                    const std::string eff_src_confirm =
                        src_pw_edited ? src_confirm_txt : std::string{};
                    if (src_change_pw) {
                        core::IdeProjectDoc probe_src;
                        probe_src.source_password = doc.source_password;
                        probe_src.raw.wasEncrypted = doc.raw.wasEncrypted;
                        if (!core::apply_source_password_change(
                                probe_src, eff_src_old, eff_src_new, eff_src_confirm, true, val_err)) {
                            alg_widget focus_w = (val_err.find("旧密码") != std::string::npos) ? st->src_old_pw
                                               : (val_err.find("GBK") != std::string::npos)    ? st->src_new_pw
                                                                                               : st->src_confirm_pw;
                            st->show_validation_error(4, focus_w, val_err);
                            return;
                        }
                    }

                    // Validate before changing the document or loading another provider.
                    if (next_target != prev_target &&
                        core::project_ui_kind(next_target) == edk::runtime::UiKind::Win32 &&
                        !ensure_project_ui_provider(*st->app, "win32", val_err)) {
                        st->show_validation_error(0, st->type_cmb, val_err);
                        return;
                    }
                    // 2. 全部校验通过，原子写回 eobjparse::Project 与 IdeProjectDoc
                    raw.hasUserInfo = true;
                    auto& u = raw.userInfo;
                    u.programName        = nm;
                    u.programDescription = core::join_program_description_and_remark(desc_txt, note_txt);
                    u.author             = get_txt("pc_author");
                    u.postalCode         = get_txt("pc_zip");
                    u.address            = get_txt("pc_addr");
                    u.phone              = get_txt("pc_phone");
                    u.fax                = get_txt("pc_fax");
                    u.email              = get_txt("pc_email");
                    u.homepage           = get_txt("pc_home");
                    u.copyright          = get_txt("pc_copyright");
                    u.major              = static_cast<uint32_t>(v1);
                    u.minor              = static_cast<uint32_t>(v2);
                    u.build              = static_cast<uint32_t>(v3);
                    u.revision           = static_cast<uint32_t>(v4);
                    const bool write_ver = !sess.find("pc_write_ver") ||
                                           algui_check_box_is_checked(sess.find("pc_write_ver")) != 0;
                    u.omitVersion       = write_ver ? 0u : 1u;
                    u.writeVersionInApp = write_ver;

                    if (plugin_txt != u.compilerPlugin) {
                        u.compilerPlugin = plugin_txt;
                        u.useRawCompilerPlugin = false;
                    }
                    if (st->is_dll_target() && st->export_class_methods) {
                        const bool exp = algui_check_box_is_checked(st->export_class_methods) != 0;
                        u.exportPublicClassMethods = exp;
                        u.exportPublicClassMethodsRaw = exp ? 1u : 0u;
                    }

                    if (st->icon_touched) {
                        raw.program.programIcon = st->working_icon;
                    }
                    raw.program.debugCommand = debug_args;

                    raw.hasSystemInfo = true;
                    raw.systemInfo.target = next_target;

                    auto& cc = raw.compileConditions;
                    cc.labels.clear();
                    cc.macros.clear();
                    cc.activeIndex = -1;
                    for (size_t i = 0; i < st->conds.size(); ++i) {
                        cc.labels.push_back(st->conds[i].name);
                        cc.macros.push_back(st->conds[i].macros);
                        if (st->conds[i].active) cc.activeIndex = static_cast<int32_t>(i);
                    }
                    cc.present = !st->conds.empty();

                    if (mod_target) {
                        (void)core::apply_module_protection_change(
                            raw, eff_mod_old, eff_mod_new, eff_mod_confirm,
                            mod_change_pw, mod_hint_txt, val_err);
                    }
                    if (src_change_pw) {
                        (void)core::apply_source_password_change(
                            doc, eff_src_old, eff_src_new, eff_src_confirm, true, val_err);
                    }

                    doc.dirty = true;
                    if (raw.systemInfo.target != prev_target) {
                        on_project_target_changed(*st->app, prev_target);
                    } else {
                        sync_status_and_title(*st->app);
                    }
                }

                log_out(*st->app, ALG_CONSOLE_INFO,
                        "程序配置已写回 eobjparse::Project: “" + nm + "” v" + std::to_string(v1) + "." +
                            std::to_string(v2) + "." + std::to_string(v3) + "." + std::to_string(v4));
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 286：名称词组编辑对话框（支持排序去重“自动整理(&A)”）
std::unique_ptr<DialogSession> open_phrase_editor_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner) {
    static constexpr const char* kDefaultPhrases =
        "信息框=xxk\n"
        "启动窗口=qdck\n"
        "如果真=rgz\n"
        "判断循环首=pdxhs\n"
        "计次循环首=jcxhs\n"
        "变量循环首=blxhs\n"
        "调试输出=tssc\n"
        "取文本长度=qwbcd\n"
        "到文本=dwb\n"
        "到整数=dzs\n"
        "返回=fh\n";
    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "phrase_editor", "名称词组编辑",
        460, 380, true,
        [](DialogSession& sess) {
            if (auto w = sess.find("pe_text")) alg_widget_set_text(w, kDefaultPhrases);
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "sort_dedup") == 0) {
                if (auto w = sess.find("pe_text")) {
                    const std::string raw = alg_widget_get_text(w);
                    std::set<std::string> uniq;
                    std::istringstream iss(raw);
                    std::string ln;
                    while (std::getline(iss, ln)) {
                        while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ')) ln.pop_back();
                        if (!ln.empty()) uniq.insert(ln);
                    }
                    std::string sorted;
                    for (const auto& s : uniq) { sorted += s; sorted.push_back('\n'); }
                    alg_widget_set_text(w, sorted.c_str());
                    log_out(app, ALG_CONSOLE_INFO,
                            "名称词组已自动排序去重，共 " + std::to_string(uniq.size()) + " 条");
                }
            } else if (std::strcmp(cmd, "ok") == 0) {
                log_out(app, ALG_CONSOLE_INFO, "名称输入词组表已保存");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 321：支持库配置（真实 lib/ 目录切换与扫描 + SHA-256 缓存 + 32位独立沙盒批量/单库探测与热载入 + 拼音筛选 + COM 标记）
std::unique_ptr<DialogSession> open_lib_config_dialog(IdeApp& app, bool show,
                                                             bool* out_zero_diag,
                                                             const char* initial_select_stem) {
    if (app.debug_readonly) return {};
    struct EntryMeta {
        size_t      scanned_idx = static_cast<size_t>(-1);
        std::string stem;
        std::string file_name;
        std::string display_name;
        uint32_t    project_slot = 0xFFFFFFFFu;
        bool        in_use = false;
        bool        is_core = false;
        bool        required_ui = false;
        bool        mandatory() const { return is_core || required_ui; }
        bool        is_com = false;
        bool        from_project_dir = false;
        bool        has_win_units = false;
        uint32_t    os_mask = 0;
        uint64_t    ext_os_mask = 0;
        bool        has_meta = false;
    };
    struct State {
        IdeApp*                app = nullptr;
        CheckedListModel       model;
        std::vector<EntryMeta> entries;
        std::set<std::string>  removed_stems;
        alg_widget             dir_edit = 0;
        alg_widget             search = 0;
        alg_widget             filter_cmb = 0;
        alg_widget             platform_cmb = 0;
        uint64_t               platform_filter = 0;
        alg_widget             detail = 0;
        alg_widget             count_lbl = 0;
        int32_t                filter_mode = 0; // 0=全部, 1=仅已勾选, 2=含窗口组件, 3=已探测/缓存
        alg_widget             remove_btn = 0;
        alg_widget             probe_btn = 0;
        std::shared_ptr<bool>  alive = std::make_shared<bool>(true);

        static std::string flatten_oneline(const std::string& raw, size_t max_bytes = 120) {
            std::string out;
            out.reserve(std::min(raw.size(), max_bytes + 4));
            bool prev_sp = false;
            size_t i = 0;
            bool truncated = false;
            while (i < raw.size()) {
                const unsigned char c = static_cast<unsigned char>(raw[i]);
                if (c == '\r' || c == '\n' || c == '\t') {
                    if (!prev_sp && !out.empty()) {
                        if (out.size() + 1 > max_bytes) { truncated = true; break; }
                        out.push_back(' ');
                    }
                    prev_sp = true;
                    ++i;
                    continue;
                }
                size_t step = 1;
                if ((c & 0x80u) == 0u) step = 1;
                else if ((c & 0xE0u) == 0xC0u) step = 2;
                else if ((c & 0xF0u) == 0xE0u) step = 3;
                else if ((c & 0xF8u) == 0xF0u) step = 4;
                if (i + step > raw.size()) break;
                if (out.size() + step > max_bytes) {
                    truncated = true;
                    break;
                }
                out.append(raw, i, step);
                prev_sp = (step == 1 && c == ' ');
                i += step;
            }
            if (truncated && !out.empty()) out += "...";
            return out;
        }

        static std::string parent_dir_utf8(const std::string& path_utf8) {
            if (path_utf8.empty()) return {};
            const auto p = core::utf8_to_fs_path(path_utf8);
            return core::fs_path_to_utf8(p.parent_path());
        }

        void fill_item_from_summary(const FneLibrarySummary& s, EntryMeta& meta,
                                           bool checked, CheckedListItem& it) {
            meta.is_com = s.is_com;
            meta.from_project_dir = s.from_project_dir;
            meta.os_mask = s.is_com ? edk::abi::os_win : s.os_mask;
            meta.ext_os_mask = s.is_com
                ? edk::platform::Raw(edk::platform::ExtOs::Windows)
                : (s.ext_os_mask ? s.ext_os_mask : edk::platform::from_legacy_bits(s.os_mask));
            const int32_t unit_cnt = std::max<int32_t>(s.win_unit_count, static_cast<int32_t>(s.win_units.size()));
            meta.has_win_units = (unit_cnt > 0);
            meta.has_meta = (s.loaded || s.cached || !s.name.empty());
            meta.display_name = meta.has_meta ? s.name : s.file_name;

            const bool safe_view_blocked = (app && app->safe_view_only && meta.from_project_dir);
            it.check_locked = meta.mandatory() || meta.is_com || safe_view_blocked;
            it.checked = !safe_view_blocked && (meta.mandatory() || (!meta.is_com && checked));
            if (meta.is_com) {
                it.col1 = std::string("★ ") + (meta.has_meta ? (s.name + " (" + meta.stem + ")") : s.file_name);
                it.col2 = "COM";
                it.col3 = "COM包装";
            } else {
                it.col1 = meta.has_meta ? (s.name + " (" + meta.stem + ")") : s.file_name;
                it.col2 = (s.loaded || s.cached)
                    ? (std::to_string(s.major_ver) + "." + std::to_string(s.minor_ver))
                    : "-";
                it.col3 = (s.loaded || s.cached)
                    ? (std::to_string(s.cmd_count) + " / " + std::to_string(s.type_count) + " / " +
                       std::to_string(unit_cnt))
                    : "-";
            }

            std::string status_tag;
            auto arch_enc_suffix = [&]() -> std::string {
                std::string tags;
                if (s.bitness == 64u) tags += "·x64";
                else if (s.bitness == 32u) tags += "·x86";
                if (s.loaded) {
                    if (s.language == edk::abi::lang::utf8) tags += "·UTF-8";
                    else if (s.language == edk::abi::lang::gbk) tags += "·GBK";
                }
                return tags;
            };
            if (meta.is_core) {
                status_tag = "[核心运行时 · 必需] ";
            } else if (meta.required_ui) {
                status_tag = "[工程界面库 · 必需] ";
            } else if (meta.is_com) {
                status_tag = "[COM包装] ";
            } else if (s.loaded_slot != 0xFFFFu) {
                status_tag = "[已载入·槽" + std::to_string(s.loaded_slot) + arch_enc_suffix() + "] ";
            } else if (s.loaded) {
                status_tag = "[已探测" + arch_enc_suffix() + "] ";
            } else if (s.cached) {
                status_tag = "[已缓存" + arch_enc_suffix() + "] ";
            } else if (!s.error.empty()) {
                status_tag = "[探测失败] ";
            } else {
                status_tag = (s.bitness == 64u ? "[未探测·x64] " : (s.bitness == 32u ? "[未探测·x86] " : "[未探测] "));
            }
            if (meta.from_project_dir) {
                status_tag = "[工程目录] " + status_tag;
            }
            if (!meta.is_core && !meta.is_com && app) {
                const auto trust_st = library_trust_status(*app, s);
                if (trust_st == core::LibTrustStatus::UntrustedModified) {
                    status_tag = "[哈希与官方不符] " + status_tag;
                } else if (trust_st == core::LibTrustStatus::UntrustedUnknown) {
                    status_tag = "[未信任] " + status_tag;
                }
            }
            if (meta.in_use) {
                status_tag = "[使用中] " + status_tag;
            }

            if (meta.is_com) {
                it.col4 = status_tag + "COM 类型库包装文件（仅列示，不作为 .fne 载入）";
            } else if (!s.explain.empty()) {
                it.col4 = status_tag + flatten_oneline(s.explain, 84);
            } else if (s.loaded || s.cached) {
                it.col4 = status_tag + std::to_string(s.cmd_count) + "命令 · " +
                          std::to_string(s.type_count) + "类型 · " + std::to_string(s.const_count) + "常量";
                if (unit_cnt > 0) it.col4 += " · " + std::to_string(unit_cnt) + "组件";
            } else if (!s.error.empty()) {
                it.col4 = status_tag + flatten_oneline(s.error, 72);
            } else {
                it.col4 = status_tag + "独立隔离沙盒后台自动读取名称与元数据中（也可点击「探测」）";
            }

            // 预计算中文拼音首字母与全拼，支持原版 e.exe 拼音简码快速查找（如 kzjm / tsgn / yyjk）
            it.search_pinyin = meta.stem + " " + s.file_name;
            if (!s.name.empty()) {
                it.search_pinyin += " " + core::pinyin_initials_utf8(s.name) +
                                    " " + core::pinyin_full_utf8(s.name);
            }

            // TODO: COM 包装库现在只能看不能用，要接 com.run/ocx.run 的 InitCtl 才拿得到元数据
            std::string det;
            if (meta.is_com) {
                det = "★ " + s.file_name + "  [COM 包装支持库]\n";
                det += "相关文件：" + (s.path_utf8.empty() ? s.file_name : s.path_utf8) + "\n";
                const std::string pdir = parent_dir_utf8(s.path_utf8);
                if (!pdir.empty()) det += "相关目录：" + pdir + "\n";
                det += "说明：该文件为 COM 类型库包装文件（*.npk / *.opk），本 IDE 默认不执行原生 COM 载入，仅作工程引用展示。";
            } else if (meta.has_meta) {
                det = s.name + " [" + s.file_name + "]";
                if (s.loaded || s.cached) {
                    det += "  v" + std::to_string(s.major_ver) + "." + std::to_string(s.minor_ver);
                }
                det += "   " + status_tag;
                if (s.loaded || s.cached) {
                    det += "\n提供了 " + std::to_string(s.type_count) + " 种数据类型，" +
                           std::to_string(s.cmd_count) + " 种命令，" +
                           std::to_string(s.const_count) + " 个常量，" +
                           std::to_string(unit_cnt) + " 个窗口组件。";
                }
                det += "\n相关文件：" + (s.path_utf8.empty() ? s.file_name : s.path_utf8);
                const std::string pdir = parent_dir_utf8(s.path_utf8);
                if (!pdir.empty()) det += "\n相关目录：" + pdir;
                if (!s.guid.empty()) det += "\n数字签名：" + s.guid;
                if (!s.sha256.empty()) det += "\nSHA-256 ：" + s.sha256;
                if (!s.categories.empty()) {
                    det += "\n命令分类：";
                    const size_t show_cats = std::min<size_t>(s.categories.size(), 12u);
                    for (size_t ci = 0; ci < show_cats; ++ci) {
                        if (ci > 0) det += "、";
                        det += s.categories[ci];
                    }
                    if (s.categories.size() > show_cats) {
                        det += " 等共 " + std::to_string(s.categories.size()) + " 类";
                    }
                }
                if (!s.explain.empty()) {
                    det += "\n说明：" + s.explain;
                } else if (!s.error.empty()) {
                    det += "\n错误：" + s.error;
                }
            } else {
                det = s.file_name + "  [尚未探测]\n";
                det += "相关文件：" + (s.path_utf8.empty() ? s.file_name : s.path_utf8) + "\n";
                const std::string pdir = parent_dir_utf8(s.path_utf8);
                if (!pdir.empty()) det += "相关目录：" + pdir + "\n";
                if (!s.sha256.empty()) det += "SHA-256 ：" + s.sha256 + "\n";
                det += "说明：支持库名称由独立隔离沙盒进程（JobObject UI 隔离 + 降权令牌 + 超时看门狗）在后台自动读取并写入本地 SHA-256 缓存，也可点击「扫描全部(&S)」或「探测(&P)」立即重试。";
                if (!s.error.empty()) det += "\n上次探测错误：" + s.error;
            }
            if (meta.is_core) det = "核心运行时由工程决定，不能取消或重复加载。\n" + det;
            if (meta.required_ui) det = "当前工程的窗口依赖此界面库，不能取消或移除。\n" + det;
            if (meta.in_use && !meta.mandatory()) {
                det = "当前工程正在使用此支持库 [使用中]，取消勾选前请先移除相关代码、声明或组件引用。\n" + det;
            }
            if (meta.from_project_dir) {
                det += "\n来源：当前工程目录（仅对当前工程有效，不写入全局默认启用列表）";
                if (safe_view_blocked) {
                    det += "\n安全限制：当前为安全查看模式，已禁止探测或载入工程目录中的支持库。";
                }
            }
            if (meta.ext_os_mask) {
                const auto platforms = core::format_supported_ext_os_list(meta.ext_os_mask);
                det += "\n支持平台：" + platforms;
                if (!core::library_supports_ext_os(meta.ext_os_mask,
                                                   edk::platform::from_legacy_os(active_project_target_os(*app)))) {
                    it.col4 = "[当前目标不可用] " + it.col4;
                }
            }
            it.detail = std::move(det);
        }

        void set_count_status(const std::string& text, bool is_error) const {
            if (!count_lbl) return;
            const bool lt = active_light_theme();
            const alg_color col = is_error
                ? (lt ? alg_color{220, 38, 38, 255} : alg_color{243, 139, 168, 255})
                : (lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});
            alg_widget_set_style_color_all(count_lbl, ALG_STYLE_TEXT_COLOR, col);
            alg_widget_set_text(count_lbl, text.c_str());
        }

        void sync_count() {
            if (!count_lbl) return;
            int32_t loaded_cnt = 0;
            int32_t probe_done = 0, probe_total = 0;
            bool probing = false;
            if (app) {
                loaded_cnt = static_cast<int32_t>(app->fne_host.active_libraries().size());
                probing = is_async_probe_running(*app, &probe_done, &probe_total);
            }
            int32_t meta_cnt = 0;
            for (const auto& e : entries) {
                if (e.has_meta) ++meta_cnt;
            }
            std::string s = "已勾选 " + std::to_string(model.checked_count()) + " / " +
                            std::to_string(model.all_items.size()) + "（已探测/缓存 " +
                            std::to_string(meta_cnt) + " · 实载 " + std::to_string(loaded_cnt) + "）";
            if (probing && probe_total > 0) {
                s += "  ·  隔离沙盒读取中 " + std::to_string(probe_done) + "/" + std::to_string(probe_total);
            }
            set_count_status(s, false);
        }

        void sync_detail(int32_t vis_row) {
            const auto* entry = vis_row >= 0 && vis_row < static_cast<int32_t>(model.visible_idx.size())
                ? &entries[static_cast<size_t>(model.visible_idx[static_cast<size_t>(vis_row)])] : nullptr;
            if (remove_btn) alg_widget_set_enabled(remove_btn, entry && !entry->mandatory());
            const bool allow_probe = entry && !entry->is_core && !entry->is_com &&
                                     !(app && app->safe_view_only && entry->from_project_dir);
            if (probe_btn) alg_widget_set_enabled(probe_btn, allow_probe);
            if (!detail) return;
            if (vis_row >= 0 && vis_row < static_cast<int32_t>(model.visible_idx.size())) {
                const auto& it = model.all_items[static_cast<size_t>(model.visible_idx[static_cast<size_t>(vis_row)])];
                alg_widget_set_text(detail, it.detail.c_str());
            } else {
                const std::string empty_msg =
                    "当前筛选条件下无匹配的支持库（工作列表共 " + std::to_string(entries.size()) + " 项）。";
                alg_widget_set_text(detail, empty_msg.c_str());
            }
        }

        void apply_current_filter(const std::string& preferred_stem = "") {
            if (platform_cmb) {
                using edk::platform::ExtOs;
                using edk::platform::Raw;
                constexpr uint64_t masks[]{
                    0ull,
                    0ull,
                    Raw(ExtOs::Windows),
                    Raw(ExtOs::Linux),
                    Raw(ExtOs::Android),
                    Raw(ExtOs::Unix),
                    Raw(ExtOs::HarmonyOS),
                };
                const auto idx = std::clamp(algui_combo_box_selected(platform_cmb), 0, 6);
                platform_filter = idx == 1
                    ? Raw(edk::platform::from_legacy_os(active_project_target_os(*app)))
                    : masks[idx];
            }
            const std::string q = search ? alg_widget_get_text(search) : "";
            model.rebuild_filter(q);
            if (model.list) {
                const auto os = edk::platform::from_legacy_os(active_project_target_os(*app));
                const alg_color gray = app->light_theme ? alg_color{125, 130, 140, 255}
                                                        : alg_color{145, 150, 160, 255};
                for (size_t row = 0; row < model.visible_idx.size(); ++row) {
                    const auto mask = entries[model.visible_idx[row]].ext_os_mask;
                    const bool dim = mask && !core::library_supports_ext_os(mask, os);
                    for (int col = 1; col < 5; ++col)
                        algui_list_view_set_cell_color(model.list, static_cast<int32_t>(row), col, dim ? gray : alg_color{});
                }
            }
            int32_t sel_vis = -1;
            if (!preferred_stem.empty()) {
                for (size_t vi = 0; vi < model.visible_idx.size(); ++vi) {
                    const size_t ri = static_cast<size_t>(model.visible_idx[vi]);
                    if (ri < entries.size() && entries[ri].stem == preferred_stem) {
                        sel_vis = static_cast<int32_t>(vi);
                        break;
                    }
                }
            }
            if (sel_vis < 0 && !model.visible_idx.empty()) sel_vis = 0;
            if (model.list && sel_vis >= 0) {
                algui_list_view_set_selected(model.list, sel_vis);
            }
            sync_detail(sel_vis);
            sync_count();
        }

        void rebuild_entries(bool preserve_checks) {
            if (!app) return;
            std::unordered_map<std::string, bool> prev_checks;
            std::string prev_stem;
            if (preserve_checks) {
                for (size_t i = 0; i < entries.size() && i < model.all_items.size(); ++i) {
                    prev_checks[entries[i].stem] = model.all_items[i].checked;
                }
                if (model.list) {
                    const int32_t vis = algui_list_view_selected(model.list);
                    if (vis >= 0 && vis < static_cast<int32_t>(model.visible_idx.size())) {
                        const size_t ri = static_cast<size_t>(model.visible_idx[static_cast<size_t>(vis)]);
                        if (ri < entries.size()) prev_stem = entries[ri].stem;
                    }
                }
            }

            entries.clear();
            model.all_items.clear();

            if (dir_edit) {
                alg_widget_set_text(dir_edit, app->fne_host.lib_dir_utf8().c_str());
            }

            const auto& scanned = app->fne_host.scanned_libraries();
            const std::string active_core_stem = app->fne_host.core_stem();
            std::set<std::string> default_set;
            for (const auto& nm : app->support_lib_settings.default_enabled) {
                default_set.insert(lib_stem_lower(nm));
            }
            default_set.insert(active_core_stem);

            const auto required = app->project_doc.loaded
                ? core::required_ui_provider(app->project_doc.raw) : std::string_view{};
            std::set<uint32_t> used_slots;
            if (app->project_doc.loaded) {
                used_slots = core::compute_used_library_slots(app->project_doc.raw, app->sdk_meta);
            }
            auto resolve_project_slot = [&](const FneLibrarySummary& s, const std::string& stem) -> uint32_t {
                if (app->project_doc.loaded) {
                    const auto& libs = app->project_doc.raw.program.libraries;
                    for (size_t li = 0; li < libs.size(); ++li) {
                        if ((!libs[li].guid.empty() && !s.guid.empty() &&
                             edk::runtime::same_id(libs[li].guid, s.guid)) ||
                            (!libs[li].file.empty() && lib_stem_lower(libs[li].file) == stem)) {
                            return static_cast<uint32_t>(li);
                        }
                    }
                }
                if (s.loaded_slot != 0xFFFFu) return static_cast<uint32_t>(s.loaded_slot);
                return 0xFFFFFFFFu;
            };

            if (!scanned.empty()) {
                std::vector<size_t> order;
                order.reserve(scanned.size());
                for (size_t i = 0; i < scanned.size(); ++i) {
                    const auto& s = scanned[i];
                    const std::string stem = lib_stem_lower(s.file_name);
                    if (s.loaded_slot != 0u) {
                        if (core::is_core_lib_guid(s.guid) || core::is_core_lib_stem(stem)) continue;
                        if (stem != required && removed_stems.count(stem) > 0) continue;
                    }
                    order.push_back(i);
                }
                const bool use_default_pref =
                    !app->project_doc.loaded && app->fne_host.active_libraries().size() <= 1;
                auto rank_of = [&](size_t idx) -> int {
                    const auto& s = scanned[idx];
                    const std::string stem = lib_stem_lower(s.file_name);
                    if (s.loaded_slot == 0u) return 0;
                    if (!required.empty() && stem == required) return 0;
                    if (s.loaded_slot != 0xFFFFu) return 1;
                    if (use_default_pref && default_set.count(stem) > 0) return 2;
                    if (!s.is_com && (s.loaded || s.cached)) return 3;
                    if (!s.is_com) return 4;
                    return 5; // COM 包装支持库排在末尾
                };
                std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                    const int ra = rank_of(a);
                    const int rb = rank_of(b);
                    if (ra != rb) return ra < rb;
                    if (ra == 0 && (scanned[a].loaded_slot == 0u) != (scanned[b].loaded_slot == 0u)) {
                        return scanned[a].loaded_slot == 0u;
                    }
                    if (ra == 1 && scanned[a].loaded_slot != scanned[b].loaded_slot) {
                        return scanned[a].loaded_slot < scanned[b].loaded_slot;
                    }
                    return lib_stem_lower(scanned[a].file_name) < lib_stem_lower(scanned[b].file_name);
                });

                entries.reserve(order.size());
                model.all_items.reserve(order.size());
                for (size_t idx : order) {
                    const auto& s = scanned[idx];
                    EntryMeta meta;
                    meta.scanned_idx = idx;
                    meta.file_name = s.file_name;
                    meta.stem = lib_stem_lower(s.file_name);
                    meta.is_core = s.loaded_slot == 0u;
                    meta.required_ui = !s.is_com && !required.empty() && required == meta.stem;
                    meta.is_com = s.is_com;
                    meta.from_project_dir = s.from_project_dir;
                    meta.project_slot = resolve_project_slot(s, meta.stem);
                    meta.in_use = (meta.project_slot != 0xFFFFFFFFu && used_slots.count(meta.project_slot) > 0u);

                    bool checked = s.loaded_slot != 0xFFFFu;
                    if (preserve_checks) {
                        if (auto pit = prev_checks.find(meta.stem); pit != prev_checks.end()) {
                            checked = pit->second;
                        }
                    } else if (!checked && !meta.is_com && use_default_pref && default_set.count(meta.stem) > 0) {
                        checked = true;
                    }
                    CheckedListItem it;
                    fill_item_from_summary(s, meta, checked, it);
                    entries.push_back(std::move(meta));
                    model.all_items.push_back(std::move(it));
                }
            }

            if (model.list) {
                apply_current_filter(prev_stem);
            }
        }
    };
    auto* st = new State{&app};
    st->rebuild_entries(/*preserve_checks=*/false);

    const std::string init_stem = initial_select_stem ? lib_stem_lower(initial_select_stem) : std::string{};
    return open_json_dialog(
        app.engine, app.window, "lib_config", "支持库配置（以 ★ 开头为 COM 包装支持库）", 760, 568, true,
        [st, init_stem, show](DialogSession& sess) {
            st->dir_edit = sess.find("lc_dir");
            st->search = sess.find("lc_search");
            st->filter_cmb = sess.find("lc_filter");
            st->platform_cmb = sess.find("lc_platform");
            st->detail = sess.find("lc_detail");
            st->count_lbl = sess.find("lc_count");
            st->probe_btn = sess.find("lc_probe");
            st->remove_btn = sess.find("lc_remove");
            if (st->dir_edit && st->app) {
                alg_widget_set_text(st->dir_edit, st->app->fne_host.lib_dir_utf8().c_str());
            }
            st->model.extra_filter = [st](size_t i) -> bool {
                if (i >= st->entries.size() || i >= st->model.all_items.size()) return false;
                if (st->platform_filter && !(st->entries[i].ext_os_mask & st->platform_filter)) return false;
                if (st->filter_mode == 1) return st->model.all_items[i].checked;
                if (st->filter_mode == 2) return st->entries[i].has_win_units;
                if (st->filter_mode == 3) return st->entries[i].has_meta;
                return true;
            };
            st->model.extra_match = [st](size_t i, const std::string& q) -> bool {
                if (i >= st->entries.size() || i >= st->model.all_items.size()) return false;
                return static_cast<bool>(core::match_symbol_utf8(st->model.all_items[i].col1, st->entries[i].stem, q));
            };
            st->model.on_changed = [st] { st->sync_count(); };
            alg_widget lv = sess.find("lc_list");
            if (lv) {
                alg_list_column cols[5]{
                    {"启用", 44.0f, 40.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"支持库名称", 216.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"版本", 52.0f, 44.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"命令/类型/组件", 104.0f, 82.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态 / 说明", 0.0f, 150.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(lv, cols, 5);
                algui_list_view_on_select(
                    lv,
                    [](alg_widget, int32_t row, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_detail(row);
                    },
                    st);
            }
            if (st->search) {
                algui::EditBox(st->search).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->apply_current_filter();
                    },
                    st);
            }
            if (st->filter_cmb) {
                algui_combo_box_set_selected(st->filter_cmb, 0);
                algui_combo_box_on_change(
                    st->filter_cmb,
                    [](alg_widget, int32_t idx, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s) return;
                        s->filter_mode = std::clamp<int32_t>(idx, 0, 3);
                        s->apply_current_filter();
                    },
                    st);
            }
            if (st->platform_cmb) {
                algui_combo_box_on_change(st->platform_cmb,
                    [](alg_widget, int32_t, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->apply_current_filter();
                    }, st);
            }
            st->apply_current_filter(init_stem);
            if (st->app && show) {
                std::shared_ptr<bool> alive = st->alive;
                st->app->lib_config_refresh_cb = [st, alive]() {
                    if (!alive || !*alive || !st->app) return;
                    st->rebuild_entries(/*preserve_checks=*/true);
                };
                if (!is_async_probe_running(*st->app)) {
                    (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                }
            }
            sess.cleanup = [st] {
                if (st->app) st->app->lib_config_refresh_cb = nullptr;
                if (st->alive) *st->alive = false;
                st->model.unbind();
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "apply_filter") == 0) {
                if (st->filter_cmb) {
                    st->filter_mode = std::clamp<int32_t>(algui_combo_box_selected(st->filter_cmb), 0, 3);
                }
                st->apply_current_filter();
            } else if (std::strcmp(cmd, "browse_dir") == 0 && st->app) {
                std::shared_ptr<bool> alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_FOLDER, "选择易语言支持库目录 (lib)", nullptr,
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || !st->app) return;
                        std::string msg;
                        if (change_support_lib_directory(*st->app, p, msg)) {
                            st->removed_stems.clear();
                            st->rebuild_entries(/*preserve_checks=*/true);
                            (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                        } else if (!msg.empty()) {
                            log_out(*st->app, ALG_CONSOLE_WARN, msg);
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "refresh_dir") == 0 && st->app) {
                const std::string dir = st->app->fne_host.lib_dir_utf8();
                if (!dir.empty()) {
                    rescan_support_library_directory(*st->app, dir);
                }
                st->removed_stems.clear();
                st->rebuild_entries(/*preserve_checks=*/true);
                populate_library_tree(*st->app);
                (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                log_out(*st->app, ALG_CONSOLE_INFO,
                        "已刷新支持库目录，共检测到 " +
                            std::to_string(st->app->fne_host.scanned_libraries().size()) + " 个支持库文件");
            } else if (std::strcmp(cmd, "install_lib") == 0 && st->app) {
                std::shared_ptr<bool> alive = st->alive;
                open_install_lib_dialog(
                    *st->app, true, nullptr, sess.win,
                    [st, alive]() {
                        if (!alive || !*alive || !st->app) return;
                        st->removed_stems.clear();
                        st->rebuild_entries(/*preserve_checks=*/true);
                        (void)start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/false);
                    });
            } else if (std::strcmp(cmd, "scan_all") == 0 && st->app) {
                if (start_async_probe_unprobed_libraries(*st->app, /*include_failed=*/true)) {
                    log_out(*st->app, ALG_CONSOLE_INFO,
                            "已启动独立隔离沙盒后台扫描全部未缓存/重试支持库名称与元数据...");
                    st->sync_count();
                } else {
                    st->rebuild_entries(/*preserve_checks=*/true);
                    log_out(*st->app, ALG_CONSOLE_INFO, "当前目录下全部支持库均已有名称缓存，无需重复扫描");
                }
            } else if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (int32_t idx : st->model.visible_idx) {
                    const size_t ui = static_cast<size_t>(idx);
                    if (ui >= st->entries.size()) continue;
                    auto& item = st->model.all_items[ui];
                    if (!item.check_locked) item.checked = on;
                }
                if (st->model.list) {
                    algui_list_view_notify(st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                }
                st->sync_count();
            } else if (std::strcmp(cmd, "remove_lib") == 0 && st->model.list && st->app) {
                const int32_t vis = algui_list_view_selected(st->model.list);
                if (vis >= 0 && vis < static_cast<int32_t>(st->model.visible_idx.size())) {
                    const size_t real = static_cast<size_t>(st->model.visible_idx[static_cast<size_t>(vis)]);
                    if (real < st->entries.size()) {
                        if (st->entries[real].mandatory()) {
                            log_out(*st->app, ALG_CONSOLE_WARN, "当前工程必需 " + st->entries[real].stem + "，不可移除");
                        } else {
                            if (st->app->project_doc.loaded && st->entries[real].project_slot != 0xFFFFFFFFu) {
                                const auto hits = core::find_library_usages(
                                    st->app->project_doc.raw, st->app->sdk_meta,
                                    st->entries[real].project_slot, 64u);
                                if (!hits.empty()) {
                                    const std::string& lib_disp = !st->entries[real].display_name.empty()
                                        ? st->entries[real].display_name : st->entries[real].stem;
                                    const std::string diag = core::format_uncheck_blocked_message(lib_disp, hits);
                                    st->set_count_status(diag, true);
                                    if (st->detail) alg_widget_set_text(st->detail, diag.c_str());
                                    log_out(*st->app, ALG_CONSOLE_WARN, diag);
                                    return;
                                }
                            }
                            const std::string rm_stem = st->entries[real].stem;
                            const std::string rm_name = st->model.all_items[real].col1;
                            st->removed_stems.insert(rm_stem);
                            st->rebuild_entries(/*preserve_checks=*/true);
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "已从当前配置列表移除支持库：" + rm_name + "（未删除磁盘文件，点击「刷新」可恢复显示）");
                        }
                    }
                }
            } else if (std::strcmp(cmd, "probe_lib") == 0 && st->model.list && st->app) {
                const int32_t vis = algui_list_view_selected(st->model.list);
                if (vis >= 0 && vis < static_cast<int32_t>(st->model.visible_idx.size())) {
                    const size_t real = static_cast<size_t>(st->model.visible_idx[static_cast<size_t>(vis)]);
                    if (real < st->entries.size()) {
                        if (st->entries[real].is_core) return;
                        if (st->entries[real].is_com) {
                            log_out(*st->app, ALG_CONSOLE_INFO,
                                    "COM 包装支持库 [" + st->entries[real].file_name + "] 仅展示，不进入 .fne 沙盒探测");
                        } else if (st->entries[real].scanned_idx < st->app->fne_host.scanned_libraries().size()) {
                            const size_t sidx = st->entries[real].scanned_idx;
                            auto run_probe = [st, alive = st->alive, real, sidx]() {
                                if (!alive || !*alive || !st->app) return;
                                if (real >= st->entries.size() || sidx >= st->app->fne_host.scanned_libraries().size()) return;
                                std::string err;
                                const bool ok = probe_scanned_library_and_cache(*st->app, sidx, err);
                                const auto& updated = st->app->fne_host.scanned_libraries()[sidx];
                                st->fill_item_from_summary(
                                    updated, st->entries[real], st->model.all_items[real].checked,
                                    st->model.all_items[real]);
                                st->apply_current_filter(st->entries[real].stem);
                                log_out(*st->app, ok ? ALG_CONSOLE_INFO : ALG_CONSOLE_WARN,
                                        ok ? ("已在独立沙盒探测并缓存支持库: " + updated.name + " [" + updated.file_name + "]")
                                           : ("探测支持库失败 [" + updated.file_name + "]: " + err));
                            };
                            auto untrusted = collect_untrusted_selected_libraries(*st->app, {st->entries[real].stem});
                            if (!untrusted.empty()) {
                                ensure_libraries_trusted(
                                    *st->app, "安全信任确认 — 探测未认证支持库", std::move(untrusted),
                                    /*allow_safe_view=*/false,
                                    [run_probe](int decision) {
                                        if (decision == 2) run_probe();
                                    },
                                    sess.win);
                            } else {
                                run_probe();
                            }
                        }
                    }
                }
            } else if (std::strcmp(cmd, "ok") == 0 && st->app) {
                if (st->app->project_doc.loaded) {
                    std::vector<std::string> blocked_messages;
                    bool any_rechecked = false;
                    for (size_t i = 0; i < st->model.all_items.size() && i < st->entries.size(); ++i) {
                        const auto& meta = st->entries[i];
                        if (meta.is_com || meta.mandatory()) continue;
                        if (st->model.all_items[i].checked) continue;
                        if (meta.project_slot == 0xFFFFFFFFu) continue;
                        const auto hits = core::find_library_usages(
                            st->app->project_doc.raw, st->app->sdk_meta, meta.project_slot, 64u);
                        if (!hits.empty()) {
                            st->model.all_items[i].checked = true;
                            any_rechecked = true;
                            const std::string& lib_disp = !meta.display_name.empty()
                                ? meta.display_name : meta.stem;
                            blocked_messages.push_back(core::format_uncheck_blocked_message(lib_disp, hits));
                        }
                    }
                    if (any_rechecked) {
                        if (st->model.list) {
                            algui_list_view_notify(
                                st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                        }
                        st->set_count_status(blocked_messages.front(), true);
                        if (st->detail) {
                            std::string full_diag;
                            for (size_t bi = 0; bi < blocked_messages.size(); ++bi) {
                                if (bi > 0u) full_diag += "\n";
                                full_diag += blocked_messages[bi];
                            }
                            alg_widget_set_text(st->detail, full_diag.c_str());
                        }
                        for (const auto& bm : blocked_messages) {
                            log_out(*st->app, ALG_CONSOLE_WARN, bm);
                        }
                        return;
                    }
                }
                std::vector<std::string> selected_stems;
                for (size_t i = 0; i < st->model.all_items.size() && i < st->entries.size(); ++i) {
                    if (st->entries[i].is_com) continue;
                    if (st->app->safe_view_only && st->entries[i].from_project_dir) continue;
                    if (st->model.all_items[i].checked || st->entries[i].mandatory()) {
                        selected_stems.push_back(st->entries[i].stem);
                    }
                }
                auto apply_and_close = [st, alive = st->alive, sess_ptr = &sess, selected_stems]() {
                    if (!alive || !*alive || !st->app) return;
                    std::string summary;
                    const bool applied = apply_support_library_selection(
                        *st->app, selected_stems, /*persist_settings=*/true, /*sync_project=*/true, &summary,
                        /*persist_cache=*/true);
                    if (!summary.empty()) {
                        log_out(*st->app, applied ? ALG_CONSOLE_INFO : ALG_CONSOLE_ERROR, summary);
                        if (!applied) {
                            st->set_count_status(summary, true);
                            if (st->detail) alg_widget_set_text(st->detail, summary.c_str());
                        }
                    }
                    if (applied) sess_ptr->request_close();
                };
                auto untrusted = collect_untrusted_selected_libraries(*st->app, selected_stems);
                if (!untrusted.empty()) {
                    ensure_libraries_trusted(
                        *st->app, "安全信任确认 — 启用未认证支持库", std::move(untrusted),
                        /*allow_safe_view=*/false,
                        [apply_and_close](int decision) {
                            if (decision == 2) apply_and_close();
                        },
                        sess.win);
                } else {
                    apply_and_close();
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30773：整体搜寻对话框（扫描整个真实工程的程序集/表格/窗体组件并输出到「查找符号结果」支持双击跳转）
std::unique_ptr<DialogSession> open_global_search_dialog(IdeApp& app, bool show,
                                                                bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "global_search", "整体搜寻", 472, 294, false,
        [&app](DialogSession& sess) {
            if (auto cmb = sess.find("gs_query")) {
                const std::string seed = suggest_find_seed_text(app);
                for (const auto& q : app.recent_search_queries) {
                    if (!q.empty()) algui_combo_box_add_item(cmb, q.c_str());
                }
                if (!seed.empty()) algui_combo_box_set_text(cmb, seed.c_str());
                alg_widget_set_focus(cmb);
            }
            if (auto chk = sess.find("gs_case")) {
                algui_check_box_set_checked(chk, (app.last_find_flags & ALG_FR_MATCHCASE) ? 1 : 0);
            }
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                char qbuf[256]{};
                if (auto cmb = sess.find("gs_query")) algui_combo_box_text(cmb, qbuf, sizeof(qbuf));
                const std::string query = qbuf;
                const int32_t scope = sess.find("gs_scope") ? algui_combo_box_selected(sess.find("gs_scope")) : 0;
                const bool match_case =
                    sess.find("gs_case") && algui_check_box_is_checked(sess.find("gs_case")) != 0;
                const bool auto_expand =
                    !sess.find("gs_expand") || algui_check_box_is_checked(sess.find("gs_expand")) != 0;
                const bool out2 =
                    sess.find("gs_out2") && algui_radio_checked(sess.find("gs_out2")) != 0;
                sess.request_close();
                if (!query.empty()) {
                    (void)run_project_global_search(app, query, std::max(0, scope), match_case, auto_expand, out2);
                }
            } else if (std::strcmp(cmd, "open_replace") == 0) {
                char qbuf[256]{};
                if (auto cmb = sess.find("gs_query")) algui_combo_box_text(cmb, qbuf, sizeof(qbuf));
                if (qbuf[0]) app.last_find_query = qbuf;
                sess.request_close();
                defer_ui_task(app, [&app]() { (void)open_global_replace_dialog(app, true); });
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
