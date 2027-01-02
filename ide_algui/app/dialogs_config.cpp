#include "dialogs_config_internal.hpp"
#include "dialogs_config.h"
#include "dialogs_ide.h"
#include "ide_core/ide_window_types.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

#include <algorithm>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// 工程配置、编译条件设置与名称词组编辑对话框（DLG 635 / 281 / 286）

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

/// DLG 281：程序配置对话框（程序信息 / 作者信息 / 编译条件 / 易模块 / 其它 5 页签，兼容经典易语言 5.95 页签结构）
std::unique_ptr<DialogSession> open_program_config_dialog(IdeApp& app, bool show,
                                                          bool* out_zero_diag) {
    if (is_debug_readonly(app)) return {};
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
            // experimental mobile native projects keep their own Easy mobile toolchain target.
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
            dialogs_config_detail::set_themed_status_label(footer_hint, msg, is_error);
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
            dialogs_config_detail::set_themed_status_label(mod_hint_count, label, over);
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

                    // 1. 完整前置校验（任何一项失败均不保存，切回对应页签并提示）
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

} // namespace easycore_ide
