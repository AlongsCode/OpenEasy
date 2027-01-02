#include "dialogs_ide_sys_config_internal.hpp"
#include "dialogs_ide.h"
#include "dialogs_config.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide {

using dialogs_ide_detail::dialog_number_value;
using namespace dialogs_ide_detail::sys_config;

/// DLG 282：系统配置对话框（基本 / 输入与编辑 / 显示与配色 / 语法配色 / 编译与目录 / 编译事件）
std::unique_ptr<DialogSession> open_sys_config_dialog(IdeApp& app, bool show,
                                                      bool* out_zero_diag) {
    auto* st = new SysCfgState(app);
    const int init_idx = scheme_index_of(st->draft, app.light_theme);
    st->pre_actions = app.general_settings.pre_build_actions;
    st->post_actions = app.general_settings.post_build_actions;
    for (int i = 0; i < kFieldCount; ++i) st->bindings[i] = {st, i};

    auto rebuild_action_list = [](std::vector<core::IdeBuildAction>& actions,
                                  CheckedListModel& model, int32_t select_row) {
        model.all_items.clear();
        model.all_items.reserve(actions.size());
        for (size_t i = 0; i < actions.size(); ++i) {
            const auto& act = actions[i];
            CheckedListItem it;
            it.checked = act.enabled;
            it.col1 = std::to_string(i + 1);
            it.col2 = act.name.empty() ? "(未命名动作)" : act.name;
            it.col3 = act.command;
            it.col4 = core::build_action_ignores_failure(act) ? "忽略" : "中止";
            model.all_items.push_back(std::move(it));
        }
        model.rebuild_filter("");
        if (model.list && !actions.empty()) {
            const int32_t clamped = std::clamp(select_row, 0, static_cast<int32_t>(actions.size()) - 1);
            algui_list_view_set_selected(model.list, clamped);
        }
    };

    auto edit_action_at = [rebuild_action_list](SysCfgState* s, bool is_post, int32_t row) {
        if (!s || !s->app) return;
        auto& vec = is_post ? s->post_actions : s->pre_actions;
        if (row < 0 || row >= static_cast<int32_t>(vec.size())) return;
        const core::IdeBuildAction cur = vec[static_cast<size_t>(row)];
        std::shared_ptr<bool> alive = s->alive;
        open_build_action_edit_dialog(
            *s->app, is_post, cur,
            [s, alive, is_post, row, rebuild_action_list](const core::IdeBuildAction& updated) {
                if (!alive || !*alive) return;
                auto& dst = is_post ? s->post_actions : s->pre_actions;
                auto& dmdl = is_post ? s->post_model : s->pre_model;
                if (row >= 0 && row < static_cast<int32_t>(dst.size())) {
                    dst[static_cast<size_t>(row)] = updated;
                    rebuild_action_list(dst, dmdl, row);
                }
            },
            true, nullptr, s->dlg_win);
    };

    auto refresh_font_summary = [&app](DialogSession& sess) {
        if (auto lbl = sess.find("sc_font_label")) {
            const std::string text = app.editor_settings.font_family + ", " +
                                     std::to_string(app.editor_settings.font_size) + "px";
            alg_widget_set_text(lbl, text.c_str());
        }
        if (auto num_pt = sess.find("sc_font_size")) {
            algui_number_box_set(num_pt, app.editor_settings.font_size);
        }
    };

    auto sync_manifest_input_state = [](DialogSession& sess) {
        alg_widget r_custom = sess.find("sc_manifest_custom");
        const bool is_custom = r_custom && (algui_radio_checked(r_custom) != 0);
        if (auto ed = sess.find("sc_manifest_path")) alg_widget_set_enabled(ed, is_custom ? 1 : 0);
        if (auto btn = sess.find("sc_manifest_browse")) alg_widget_set_enabled(btn, is_custom ? 1 : 0);
    };

    auto populate_general_widgets = [&app, st, sync_manifest_input_state, rebuild_action_list](DialogSession& sess) {
        const auto& g = app.general_settings;
        const auto& es = app.editor_settings;
        const uint32_t ep = g.effective_entry_preference();
        if (auto w = sess.find("sc_boot_form")) algui_radio_set_checked(w, ep == 1u ? 1 : 0);
        if (auto w = sess.find("sc_boot_sub"))  algui_radio_set_checked(w, ep == 2u ? 1 : 0);
        if (auto w = sess.find("sc_autosave"))  algui_number_box_set(w, g.auto_save_minutes);
        if (auto w = sess.find("sc_undo_kb"))   algui_number_box_set(w, g.undo_memory_kb);
        if (auto w = sess.find("sc_bak"))       algui_check_box_set_checked(w, g.save_backup ? 1 : 0);
        if (auto w = sess.find("sc_author"))    algui_check_box_set_checked(w, g.save_author_info ? 1 : 0);
        if (auto w = sess.find("sc_dbg_out"))   alg_widget_set_text(w, g.debug_output_file.c_str());

        if (auto w = sess.find("sc_ime_full"))   algui_radio_set_checked(w, g.ime_mode == 0 ? 1 : 0);
        if (auto w = sess.find("sc_ime_double")) algui_radio_set_checked(w, g.ime_mode == 1 ? 1 : 0);
        if (auto w = sess.find("sc_ime_en"))     algui_radio_set_checked(w, g.ime_mode == 2 ? 1 : 0);
        if (auto w = sess.find("sc_autoclose"))            algui_check_box_set_checked(w, g.auto_close_pairs ? 1 : 0);
        if (auto w = sess.find("sc_autocomplete"))         algui_check_box_set_checked(w, g.auto_complete ? 1 : 0);
        if (auto w = sess.find("sc_autoformat"))           algui_check_box_set_checked(w, g.auto_format ? 1 : 0);
        if (auto w = sess.find("sc_decl_defaults"))        algui_check_box_set_checked(w, g.decl_insert_with_defaults ? 1 : 0);
        if (auto w = sess.find("sc_precompile_prompt_var")) algui_check_box_set_checked(w, g.precompile_prompt_new_var ? 1 : 0);
        if (auto w = sess.find("sc_auto_infer_var"))       algui_check_box_set_checked(w, g.auto_infer_var_type ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_silent"))     algui_check_box_set_checked(w, g.smart_var_auto_create_silent ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_prefix"))     algui_check_box_set_checked(w, g.smart_var_prefix_routing ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_strip"))      algui_check_box_set_checked(w, g.smart_var_strip_prefix ? 1 : 0);
        if (auto w = sess.find("sc_smart_var_global_pfx")) alg_widget_set_text(w, g.smart_var_global_prefixes.c_str());
        if (auto w = sess.find("sc_smart_var_asm_pfx"))    alg_widget_set_text(w, g.smart_var_asm_prefixes.c_str());

        if (auto w = sess.find("sc_stmt_lead"))     algui_number_box_set(w, es.statement_lead);
        if (auto w = sess.find("sc_code_header_pos")) {
            algui_combo_box_set_selected(w, std::clamp(es.code_header_position, 0, 1));
        }
        if (auto w = sess.find("sc_linenum"))       algui_check_box_set_checked(w, es.show_line_numbers ? 1 : 0);
        if (auto w = sess.find("sc_code_grid"))     algui_check_box_set_checked(w, es.show_code_grid ? 1 : 0);
        if (auto w = sess.find("sc_scroll_beyond")) algui_check_box_set_checked(w, es.scroll_beyond_last_line ? 1 : 0);
        if (auto w = sess.find("sc_block_lines"))   algui_check_box_set_checked(w, es.show_block_lines ? 1 : 0);
        if (auto w = sess.find("sc_dotted_branch")) algui_check_box_set_checked(w, es.dotted_branch_lines ? 1 : 0);
        if (auto w = sess.find("sc_arg_lines"))     algui_check_box_set_checked(w, es.show_argument_lines ? 1 : 0);
        if (auto w = sess.find("sc_arg_names"))     algui_check_box_set_checked(w, es.show_argument_names ? 1 : 0);
        if (auto w = sess.find("sc_param_expand_style")) {
            algui_combo_box_set_selected(w, std::clamp(es.param_expand_style, 0, 1));
        }
        if (auto w = sess.find("sc_hover_tip_style")) {
            algui_combo_box_set_selected(w, std::clamp(es.hover_tip_style, 0, 1));
        }
        if (auto w = sess.find("sc_auto_sig_help")) {
            algui_check_box_set_checked(w, es.auto_signature_help ? 1 : 0);
        }
        if (auto w = sess.find("sc_visual_style")) {
            algui_combo_box_set_selected(w, std::clamp(es.visual_interaction_preset(), 0, 2));
        }

        if (auto w = sess.find("sc_design_grid"))    algui_check_box_set_checked(w, app.show_grid ? 1 : 0);
        if (auto w = sess.find("sc_snap_grid"))      algui_check_box_set_checked(w, g.snap_to_grid ? 1 : 0);
        if (auto w = sess.find("sc_nonvisual_tray")) algui_check_box_set_checked(w, g.nonvisual_component_tray ? 1 : 0);
        if (auto w = sess.find("sc_grid_w"))         algui_number_box_set(w, std::clamp(g.grid_width, 2, 64));
        if (auto w = sess.find("sc_grid_h"))         algui_number_box_set(w, std::clamp(g.grid_height, 2, 64));

        if (auto w = sess.find("sc_target_arch")) {
            const auto arch = core::parse_build_arch_key(g.target_arch);
            algui_combo_box_set_selected(w, static_cast<int32_t>(arch));
        }
        if (auto w = sess.find("sc_out_dir"))     alg_widget_set_text(w, g.default_output_dir.c_str());
        if (auto w = sess.find("sc_lib_dir")) {
            alg_widget_set_text(w, app.support_lib_settings.lib_dir.c_str());
        }
        if (auto w = sess.find("sc_mod_dirs")) {
            const std::string joined = core::join_ide_module_dirs(g.module_dirs);
            alg_widget_set_text(w, joined.c_str());
        }
        if (auto w = sess.find("sc_fast_array"))       algui_check_box_set_checked(w, g.fast_array_access ? 1 : 0);
        if (auto w = sess.find("sc_dll_stack"))        algui_check_box_set_checked(w, g.dll_stack_check ? 1 : 0);
        if (auto w = sess.find("sc_check_byref"))      algui_check_box_set_checked(w, g.check_byref ? 1 : 0);
        if (auto w = sess.find("sc_check_dead_loop"))  algui_check_box_set_checked(w, g.check_dead_loop ? 1 : 0);
        if (auto w = sess.find("sc_ask_deps"))         algui_check_box_set_checked(w, g.ask_write_deps ? 1 : 0);
        if (auto w = sess.find("sc_save_before_build")) algui_check_box_set_checked(w, g.save_before_build ? 1 : 0);
        if (auto w = sess.find("sc_hint_view")) {
            algui_combo_box_set_selected(w, g.hint_view_mode == 1 ? 1 : 0);
        }
        if (auto w = sess.find("sc_tree_icon_style")) {
            algui_combo_box_set_selected(w, g.tree_icon_style == "phosphor" ? 1 : 0);
        }
        if (auto w = sess.find("sc_show_splash")) {
            algui_check_box_set_checked(w, g.show_splash_screen ? 1 : 0);
        }
        if (auto w = sess.find("sc_show_start_win")) {
            algui_check_box_set_checked(w, g.show_start_window ? 1 : 0);
        }

        const int32_t mm = std::clamp(g.manifest_mode, 0, 2);
        if (auto w = sess.find("sc_manifest_default")) algui_radio_set_checked(w, mm == 0 ? 1 : 0);
        if (auto w = sess.find("sc_manifest_none"))    algui_radio_set_checked(w, mm == 1 ? 1 : 0);
        if (auto w = sess.find("sc_manifest_custom"))  algui_radio_set_checked(w, mm == 2 ? 1 : 0);
        if (auto w = sess.find("sc_manifest_path"))    alg_widget_set_text(w, g.custom_manifest_path.c_str());
        sync_manifest_input_state(sess);
        if (auto w = sess.find("sc_noise_level")) {
            algui_number_box_set(w, static_cast<int32_t>(g.effective_noise_level()));
        }
        if (auto w = sess.find("sc_events_on_debug")) {
            algui_check_box_set_checked(w, g.run_build_actions_on_debug ? 1 : 0);
        }
        st->pre_actions = g.pre_build_actions;
        st->post_actions = g.post_build_actions;
        rebuild_action_list(st->pre_actions, st->pre_model, 0);
        rebuild_action_list(st->post_actions, st->post_model, 0);
    };

    auto apply_settings = [&app, st, refresh_font_summary](DialogSession& sess) {
        if (!st->validate_colors()) {
            algui_tab_set_selected(sess.find("sc_tabs"), 3);
            return false;
        }
        st->flush_backdrop();
        auto editor = app.editor_settings;
        if (auto num_pt = sess.find("sc_font_size")) {
            editor.font_size = std::clamp(
                dialog_number_value(num_pt), core::kMinIdeCodeFontSize, core::kMaxIdeCodeFontSize);
        }
        if (auto num_lead = sess.find("sc_stmt_lead")) {
            editor.statement_lead = std::clamp(
                dialog_number_value(num_lead), core::kMinIdeStatementLead, core::kMaxIdeStatementLead);
        }
        if (auto combo_hdr = sess.find("sc_code_header_pos")) {
            editor.code_header_position = std::clamp(algui_combo_box_selected(combo_hdr), 0, 1);
        }
        if (auto chk_ln = sess.find("sc_linenum")) {
            editor.show_line_numbers = algui_check_box_is_checked(chk_ln) != 0;
        }
        if (auto chk_cg = sess.find("sc_code_grid")) {
            editor.show_code_grid = algui_check_box_is_checked(chk_cg) != 0;
        }
        if (auto chk_sb = sess.find("sc_scroll_beyond")) {
            editor.scroll_beyond_last_line = algui_check_box_is_checked(chk_sb) != 0;
        }
        if (auto w = sess.find("sc_block_lines")) {
            editor.show_block_lines = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_dotted_branch")) {
            editor.dotted_branch_lines = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_arg_lines")) {
            editor.show_argument_lines = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_arg_names")) {
            editor.show_argument_names = algui_check_box_is_checked(w) != 0;
        }
        if (auto w = sess.find("sc_param_expand_style")) {
            editor.param_expand_style = std::clamp(algui_combo_box_selected(w), 0, 1);
        }
        if (auto w = sess.find("sc_hover_tip_style")) {
            editor.hover_tip_style = std::clamp(algui_combo_box_selected(w), 0, 1);
        }
        if (auto w = sess.find("sc_auto_sig_help")) {
            editor.auto_signature_help = (algui_check_box_is_checked(w) != 0);
        }
        const std::string prev_scheme = app.editor_settings.color_scheme;
        SysCfgState::copy_colors(st->draft, editor);
        if (!st->scheme_touched && !st->colors_dirty) {
            editor.color_scheme = prev_scheme;
        }
        // 只有写入成功后，才把当前预览作为取消时的恢复点。
        std::string save_error;
        if (!core::save_ide_editor_settings(editor, &save_error)) {
            algui_tab_set_selected(sess.find("sc_tabs"), 3);
            alg_widget_set_text(st->hint, "编辑器设置未保存，请检查配置文件权限后重试。");
            log_out(app, ALG_CONSOLE_WARN, "保存编辑器设置失败：" + save_error);
            return false;
        }
        app.editor_settings = std::move(editor);
        if ((st->scheme_touched || st->colors_dirty) && app.light_theme != st->working_light) {
            app.light_theme = st->working_light;
            apply_ide_theme(app);
        }

        auto& g = app.general_settings;
        g.light_theme = app.light_theme;
        g.light_theme_explicit = true;
        if (auto w = sess.find("sc_boot_sub"))  g.entry_preference = (algui_radio_checked(w) != 0) ? 2u : 1u;
        if (auto w = sess.find("sc_autosave"))  g.auto_save_minutes = std::clamp(dialog_number_value(w), 0, 120);
        if (auto w = sess.find("sc_undo_kb"))   g.undo_memory_kb = std::clamp(dialog_number_value(w), 0, 65536);
        if (auto w = sess.find("sc_bak"))       g.save_backup = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_author"))    g.save_author_info = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_dbg_out")) {
            const char* raw = alg_widget_get_text(w);
            g.debug_output_file = raw ? raw : "";
        }

        if (sess.find("sc_ime_en") && algui_radio_checked(sess.find("sc_ime_en")) != 0) g.ime_mode = 2;
        else if (sess.find("sc_ime_double") && algui_radio_checked(sess.find("sc_ime_double")) != 0) g.ime_mode = 1;
        else g.ime_mode = 0;
        if (auto w = sess.find("sc_autoclose"))            g.auto_close_pairs = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_autocomplete"))         g.auto_complete = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_autoformat"))           g.auto_format = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_decl_defaults"))        g.decl_insert_with_defaults = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_precompile_prompt_var")) g.precompile_prompt_new_var = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_auto_infer_var"))       g.auto_infer_var_type = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_silent"))     g.smart_var_auto_create_silent = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_prefix"))     g.smart_var_prefix_routing = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_strip"))      g.smart_var_strip_prefix = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_smart_var_global_pfx")) {
            const char* raw = alg_widget_get_text(w);
            g.smart_var_global_prefixes = raw ? raw : "";
        }
        if (auto w = sess.find("sc_smart_var_asm_pfx")) {
            const char* raw = alg_widget_get_text(w);
            g.smart_var_asm_prefixes = raw ? raw : "";
        }

        apply_code_editor_settings(app);
        st->preview.update(app, app.editor_settings, app.light_theme, false);
        refresh_font_summary(sess);

        if (auto w = sess.find("sc_snap_grid")) g.snap_to_grid = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_nonvisual_tray")) {
            g.nonvisual_component_tray = (algui_check_box_is_checked(w) != 0);
            if (app.view_menu && app.view_menu_tray_id >= 0) {
                algui_menu_set_item_check(app.view_menu, app.view_menu_tray_id, g.nonvisual_component_tray ? 1 : 0);
            }
        }
        if (auto w = sess.find("sc_grid_w"))    g.grid_width = std::clamp(dialog_number_value(w), 2, 64);
        if (auto w = sess.find("sc_grid_h"))    g.grid_height = std::clamp(dialog_number_value(w), 2, 64);
        if (auto chk_dg = sess.find("sc_design_grid")) {
            app.show_grid = algui_check_box_is_checked(chk_dg) != 0;
            g.show_design_grid = app.show_grid;
            if (app.fne_host.is_bridged() && app.fne_host.core_loaded()) {
                app.fne_host.set_grid_options(app.show_grid, g.grid_width, g.grid_height);
            }
            if (app.prop_grid) algui_prop_grid_set_value(app.prop_grid, 8, app.show_grid ? "真" : "假");
            sync_native_form(app);
        }
        if (auto w = sess.find("sc_target_arch")) {
            const int32_t sel_arch = algui_combo_box_selected(w);
            if (sel_arch >= 0 && sel_arch <= 5)
                g.target_arch = core::build_arch_key(static_cast<core::BuildArch>(sel_arch));
        }
        if (auto w = sess.find("sc_out_dir")) {
            const char* raw = alg_widget_get_text(w);
            g.default_output_dir = raw ? raw : "";
        }
        if (auto w = sess.find("sc_mod_dirs")) {
            const char* raw = alg_widget_get_text(w);
            g.module_dirs = core::split_ide_module_dirs(raw ? raw : "");
            g.module_dirs_explicit = true;
        }
        const bool prev_check_dead_loop = g.check_dead_loop;
        if (auto w = sess.find("sc_fast_array"))       g.fast_array_access = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_dll_stack"))        g.dll_stack_check = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_check_byref"))      g.check_byref = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_check_dead_loop"))  g.check_dead_loop = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_ask_deps"))         g.ask_write_deps = (algui_check_box_is_checked(w) != 0);
        if (auto w = sess.find("sc_save_before_build")) g.save_before_build = (algui_check_box_is_checked(w) != 0);

        if (sess.find("sc_manifest_custom") && algui_radio_checked(sess.find("sc_manifest_custom")) != 0) {
            g.manifest_mode = 2;
        } else if (sess.find("sc_manifest_none") && algui_radio_checked(sess.find("sc_manifest_none")) != 0) {
            g.manifest_mode = 1;
        } else {
            g.manifest_mode = 0;
        }
        if (auto w = sess.find("sc_manifest_path")) {
            const char* raw = alg_widget_get_text(w);
            g.custom_manifest_path = raw ? raw : "";
        }
        if (auto w = sess.find("sc_noise_level")) {
            g.noise_level = std::clamp(dialog_number_value(w), 0, 10);
        }
        if (auto w = sess.find("sc_events_on_debug")) {
            g.run_build_actions_on_debug = (algui_check_box_is_checked(w) != 0);
        }
        if (auto w = sess.find("sc_hint_view")) {
            g.hint_view_mode = algui_combo_box_selected(w) == 1 ? 1 : 0;
        }
        const std::string prev_tree_icon_style = g.tree_icon_style;
        if (auto w = sess.find("sc_tree_icon_style")) {
            g.tree_icon_style = (algui_combo_box_selected(w) == 1) ? "phosphor" : "classic";
        }
        if (auto w = sess.find("sc_show_splash")) {
            g.show_splash_screen = (algui_check_box_is_checked(w) != 0);
        }
        if (auto w = sess.find("sc_show_start_win")) {
            g.show_start_window = (algui_check_box_is_checked(w) != 0);
        }
        g.pre_build_actions = st->pre_actions;
        g.post_build_actions = st->post_actions;
        g.build_actions_explicit = true;

        const bool saved_general = core::save_ide_general_settings(g, &save_error);
        if (prev_tree_icon_style != g.tree_icon_style) {
            rebuild_ide_icon_tables(app);
        }
        sync_auto_save_timer(app);
        sync_title_theme_switcher(app);
        refresh_welcome_winform_desc(app);
        sync_status_and_title(app);

        if (auto w = sess.find("sc_lib_dir")) {
            const char* raw_dir = alg_widget_get_text(w);
            const std::string entered_dir = raw_dir ? raw_dir : "";
            if (entered_dir != app.support_lib_settings.lib_dir) {
                std::string message;
                const bool changed = change_support_lib_directory(app, entered_dir, message);
                if (!message.empty()) {
                    log_out(app, changed ? ALG_CONSOLE_INFO : ALG_CONSOLE_WARN, message);
                }
            }
        }

        if (!saved_general) {
            algui_tab_set_selected(sess.find("sc_tabs"), 3);
            alg_widget_set_text(st->hint, "编辑器设置已保存，常规设置未能写入。请检查文件权限后重试。");
            log_out(app, ALG_CONSOLE_WARN, "保存系统配置失败：" + save_error);
            return false;
        }
        alg_widget_set_text(st->hint, "配置已保存。");
        apply_hint_view_mode(app, g.hint_view_mode == 1, /*persist=*/false);
        if (prev_check_dead_loop != g.check_dead_loop) {
            revalidate_all_code_tabs(app);
        }
        log_out(app, ALG_CONSOLE_INFO, "已保存系统配置。");
        return true;
    };

    return open_json_dialog(
        app.engine, app.window, "sys_config", "系统配置", 672, 646, false,
        [&app, st, init_idx, refresh_font_summary, populate_general_widgets, sync_manifest_input_state, rebuild_action_list, edit_action_at](DialogSession& sess) {
            st->dlg_win = sess.win;
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                st->cancel_path_timer();
                st->preview.close(*st->app);
                st->pre_model.unbind();
                st->post_model.unbind();
                delete st;
            };

            // 绑定「编译事件」前/后动作有序列表（启用复选框 + 序号 + 名称 + 命令行 + 失败策略 + 双击编辑）
            alg_list_column ev_cols[5]{
                {"启用",   42.0f, 38.0f, ALG_ALIGN_CENTER, 0,                      ALG_LIST_CELL_CHECKBOX},
                {"#",      28.0f, 26.0f, ALG_ALIGN_CENTER, 0,                      ALG_LIST_CELL_TEXT},
                {"名称",  204.0f, 96.0f, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"命令行",  0.0f, 180.0f, ALG_ALIGN_LEFT,  ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                {"失败",   48.0f, 44.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            };
            st->pre_model.on_changed = [st] {
                for (size_t i = 0; i < st->pre_actions.size() && i < st->pre_model.all_items.size(); ++i) {
                    st->pre_actions[i].enabled = st->pre_model.all_items[i].checked;
                }
            };
            st->post_model.on_changed = [st] {
                for (size_t i = 0; i < st->post_actions.size() && i < st->post_model.all_items.size(); ++i) {
                    st->post_actions[i].enabled = st->post_model.all_items[i].checked;
                }
            };
            if (alg_widget pre_lv = sess.find("sc_pre_list")) {
                st->pre_model.bind(pre_lv, ev_cols, 5);
                algui_list_view_on_activate(
                    pre_lv,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<SysCfgState*>(u);
                        if (!s || !s->app || row < 0 || row >= static_cast<int32_t>(s->pre_actions.size())) return;
                        const core::IdeBuildAction cur = s->pre_actions[static_cast<size_t>(row)];
                        std::shared_ptr<bool> alive = s->alive;
                        open_build_action_edit_dialog(
                            *s->app, false, cur,
                            [s, alive, row](const core::IdeBuildAction& updated) {
                                if (!alive || !*alive) return;
                                if (row >= 0 && row < static_cast<int32_t>(s->pre_actions.size())) {
                                    s->pre_actions[static_cast<size_t>(row)] = updated;
                                    s->pre_model.all_items[static_cast<size_t>(row)].checked = updated.enabled;
                                    s->pre_model.all_items[static_cast<size_t>(row)].col2 =
                                        updated.name.empty() ? "(未命名动作)" : updated.name;
                                    s->pre_model.all_items[static_cast<size_t>(row)].col3 = updated.command;
                                    s->pre_model.all_items[static_cast<size_t>(row)].col4 =
                                        core::build_action_ignores_failure(updated) ? "忽略" : "中止";
                                    if (s->pre_model.list) algui_list_view_notify(s->pre_model.list, row, 1);
                                }
                            },
                            true, nullptr, s->dlg_win);
                    },
                    st);
            }
            if (alg_widget post_lv = sess.find("sc_post_list")) {
                st->post_model.bind(post_lv, ev_cols, 5);
                algui_list_view_on_activate(
                    post_lv,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<SysCfgState*>(u);
                        if (!s || !s->app || row < 0 || row >= static_cast<int32_t>(s->post_actions.size())) return;
                        const core::IdeBuildAction cur = s->post_actions[static_cast<size_t>(row)];
                        std::shared_ptr<bool> alive = s->alive;
                        open_build_action_edit_dialog(
                            *s->app, true, cur,
                            [s, alive, row](const core::IdeBuildAction& updated) {
                                if (!alive || !*alive) return;
                                if (row >= 0 && row < static_cast<int32_t>(s->post_actions.size())) {
                                    s->post_actions[static_cast<size_t>(row)] = updated;
                                    s->post_model.all_items[static_cast<size_t>(row)].checked = updated.enabled;
                                    s->post_model.all_items[static_cast<size_t>(row)].col2 =
                                        updated.name.empty() ? "(未命名动作)" : updated.name;
                                    s->post_model.all_items[static_cast<size_t>(row)].col3 = updated.command;
                                    s->post_model.all_items[static_cast<size_t>(row)].col4 =
                                        core::build_action_ignores_failure(updated) ? "忽略" : "中止";
                                    if (s->post_model.list) algui_list_view_notify(s->post_model.list, row, 1);
                                }
                            },
                            true, nullptr, s->dlg_win);
                    },
                    st);
            }
            (void)rebuild_action_list;
            (void)edit_action_at;

            refresh_font_summary(sess);
            populate_general_widgets(sess);
            auto* sp_manifest = &sess;
            auto on_manifest_radio = [](alg_widget, int32_t, void* u) {
                auto* s = static_cast<DialogSession*>(u);
                if (!s) return;
                alg_widget r_custom = s->find("sc_manifest_custom");
                const bool is_custom = r_custom && (algui_radio_checked(r_custom) != 0);
                if (auto ed = s->find("sc_manifest_path")) alg_widget_set_enabled(ed, is_custom ? 1 : 0);
                if (auto btn = s->find("sc_manifest_browse")) alg_widget_set_enabled(btn, is_custom ? 1 : 0);
            };
            for (const char* rid : {"sc_manifest_default", "sc_manifest_none", "sc_manifest_custom"}) {
                if (auto r = sess.find(rid)) algui_radio_on_change(r, on_manifest_radio, sp_manifest);
            }
            (void)sync_manifest_input_state;

            // 视觉交互风格预设 <-> 参数展开 / 悬停提示 / 自动签名提示 双向联动（不含左侧程序树图标）
            struct VisualSync {
                DialogSession* sess = nullptr;
                bool busy = false;
            };
            auto vsync = std::make_shared<VisualSync>();
            vsync->sess = &sess;
            auto sync_visual_preset_label = [](VisualSync* v) {
                if (!v || !v->sess || v->busy) return;
                v->busy = true;
                core::IdeEditorSettings probe;
                if (auto p = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                if (auto h = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                if (auto s = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(s) != 0;
                if (auto vs = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(vs, probe.visual_interaction_preset());
                v->busy = false;
            };
            if (auto w = sess.find("sc_visual_style")) {
                algui_combo_box_on_change(w, [](alg_widget, int32_t idx, void* u) {
                    auto* v = static_cast<VisualSync*>(u);
                    if (!v || !v->sess || v->busy || (idx != 0 && idx != 1)) return;
                    v->busy = true;
                    core::IdeEditorSettings probe;
                    probe.apply_visual_interaction_preset(idx);
                    if (auto p = v->sess->find("sc_param_expand_style")) algui_combo_box_set_selected(p, probe.param_expand_style);
                    if (auto h = v->sess->find("sc_hover_tip_style")) algui_combo_box_set_selected(h, probe.hover_tip_style);
                    if (auto s = v->sess->find("sc_auto_sig_help")) algui_check_box_set_checked(s, probe.auto_signature_help ? 1 : 0);
                    v->busy = false;
                }, vsync.get());
            }
            auto on_visual_detail_combo = [](alg_widget, int32_t, void* u) {
                auto* v = static_cast<VisualSync*>(u);
                if (!v || !v->sess || v->busy) return;
                v->busy = true;
                core::IdeEditorSettings probe;
                if (auto p = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                if (auto h = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                if (auto s = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(s) != 0;
                if (auto vs = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(vs, probe.visual_interaction_preset());
                v->busy = false;
            };
            if (auto w = sess.find("sc_param_expand_style")) algui_combo_box_on_change(w, on_visual_detail_combo, vsync.get());
            if (auto w = sess.find("sc_hover_tip_style")) algui_combo_box_on_change(w, on_visual_detail_combo, vsync.get());
            if (auto w = sess.find("sc_auto_sig_help")) {
                alg_widget_on_click(w, [](alg_widget, void* u) {
                    auto* v = static_cast<VisualSync*>(u);
                    if (!v || !v->sess || v->busy) return;
                    v->busy = true;
                    core::IdeEditorSettings probe;
                    if (auto p = v->sess->find("sc_param_expand_style")) probe.param_expand_style = std::clamp(algui_combo_box_selected(p), 0, 1);
                    if (auto h = v->sess->find("sc_hover_tip_style")) probe.hover_tip_style = std::clamp(algui_combo_box_selected(h), 0, 1);
                    if (auto s = v->sess->find("sc_auto_sig_help")) probe.auto_signature_help = algui_check_box_is_checked(s) != 0;
                    if (auto vs = v->sess->find("sc_visual_style")) algui_combo_box_set_selected(vs, probe.visual_interaction_preset());
                    v->busy = false;
                }, vsync.get());
            }
            (void)sync_visual_preset_label;
            auto prev_cleanup_vs = std::move(sess.cleanup);
            sess.cleanup = [prev_cleanup_vs = std::move(prev_cleanup_vs), vsync]() mutable {
                if (vsync) vsync->sess = nullptr;
                if (prev_cleanup_vs) prev_cleanup_vs();
            };

            setup_color_and_scheme_widgets(app, sess, st, init_idx);
        },
        [&app, st, apply_settings, refresh_font_summary, populate_general_widgets, rebuild_action_list, edit_action_at](DialogSession& sess, const char* cmd, const char*) {
            auto handle_action_list_cmd = [&](bool is_post, const char* op) {
                auto& vec = is_post ? st->post_actions : st->pre_actions;
                auto& mdl = is_post ? st->post_model : st->pre_model;
                const int32_t sel = mdl.list ? algui_list_view_selected(mdl.list) : -1;
                if (std::strcmp(op, "add") == 0) {
                    core::IdeBuildAction blank;
                    blank.enabled = true;
                    std::shared_ptr<bool> alive = st->alive;
                    open_build_action_edit_dialog(
                        app, is_post, blank,
                        [st, alive, is_post, rebuild_action_list](const core::IdeBuildAction& added) {
                            if (!alive || !*alive) return;
                            auto& dst = is_post ? st->post_actions : st->pre_actions;
                            auto& dmdl = is_post ? st->post_model : st->pre_model;
                            dst.push_back(added);
                            rebuild_action_list(dst, dmdl, static_cast<int32_t>(dst.size()) - 1);
                        },
                        true, nullptr, sess.win);
                } else if (std::strcmp(op, "edit") == 0) {
                    if (sel >= 0 && sel < static_cast<int32_t>(vec.size())) {
                        edit_action_at(st, is_post, sel);
                    }
                } else if (std::strcmp(op, "del") == 0) {
                    if (sel >= 0 && sel < static_cast<int32_t>(vec.size())) {
                        vec.erase(vec.begin() + sel);
                        rebuild_action_list(vec, mdl, std::min(sel, static_cast<int32_t>(vec.size()) - 1));
                    }
                } else if (std::strcmp(op, "up") == 0) {
                    if (sel > 0 && sel < static_cast<int32_t>(vec.size())) {
                        std::swap(vec[static_cast<size_t>(sel)], vec[static_cast<size_t>(sel - 1)]);
                        rebuild_action_list(vec, mdl, sel - 1);
                    }
                } else if (std::strcmp(op, "down") == 0) {
                    if (sel >= 0 && sel + 1 < static_cast<int32_t>(vec.size())) {
                        std::swap(vec[static_cast<size_t>(sel)], vec[static_cast<size_t>(sel + 1)]);
                        rebuild_action_list(vec, mdl, sel + 1);
                    }
                }
            };

            if (std::strcmp(cmd, "ok") == 0) {
                if (apply_settings(sess)) sess.request_close();
            } else if (std::strcmp(cmd, "apply") == 0) {
                apply_settings(sess);
            } else if (std::strcmp(cmd, "pre_add") == 0) {
                handle_action_list_cmd(false, "add");
            } else if (std::strcmp(cmd, "pre_edit") == 0) {
                handle_action_list_cmd(false, "edit");
            } else if (std::strcmp(cmd, "pre_del") == 0) {
                handle_action_list_cmd(false, "del");
            } else if (std::strcmp(cmd, "pre_up") == 0) {
                handle_action_list_cmd(false, "up");
            } else if (std::strcmp(cmd, "pre_down") == 0) {
                handle_action_list_cmd(false, "down");
            } else if (std::strcmp(cmd, "post_add") == 0) {
                handle_action_list_cmd(true, "add");
            } else if (std::strcmp(cmd, "post_edit") == 0) {
                handle_action_list_cmd(true, "edit");
            } else if (std::strcmp(cmd, "post_del") == 0) {
                handle_action_list_cmd(true, "del");
            } else if (std::strcmp(cmd, "post_up") == 0) {
                handle_action_list_cmd(true, "up");
            } else if (std::strcmp(cmd, "post_down") == 0) {
                handle_action_list_cmd(true, "down");
            } else if (std::strcmp(cmd, "pick_code_font") == 0) {
                DialogSession* sp = &sess;
                open_ide_font_dialog(app, true, [sp, refresh_font_summary]() {
                    refresh_font_summary(*sp);
                }, sess.win);
            } else if (std::strcmp(cmd, "open_hint_table") == 0) {
                open_hint_table_settings_dialog(app, true, sess.win);
            } else if (handle_color_scheme_command(app, sess, st, cmd)) {
                return;
            } else if (std::strcmp(cmd, "reset_defaults") == 0) {
                // 系统恢复默认值时，配色仍留在草稿中，直到用户明确应用。
                core::IdeEditorSettings defaults;
                SysCfgState::copy_colors(app.editor_settings, defaults);
                app.editor_settings = std::move(defaults);
                const std::string prev_icon_style = app.general_settings.tree_icon_style;
                app.general_settings = core::IdeGeneralSettings{};
                app.general_settings.light_theme = app.light_theme;
                app.general_settings.light_theme_explicit = true;
                app.general_settings.onboarding_done = true;
                app.general_settings.noise_level = 0;
                app.general_settings.module_dirs_explicit = true;
                app.general_settings.build_actions_explicit = true;
                app.show_grid = app.general_settings.show_design_grid;
                st->draft = {};
                st->draft.profiles = app.editor_settings.profiles;
                st->rebuild_labels();
                st->scheme_touched = false;
                st->colors_dirty = false;
                apply_code_editor_settings(app);
                set_working_scheme(st, app.light_theme ? 1 : 0, false);
                (void)core::save_ide_editor_settings(app.editor_settings);
                (void)core::save_ide_general_settings(app.general_settings);
                if (prev_icon_style != app.general_settings.tree_icon_style) {
                    rebuild_ide_icon_tables(app);
                }
                sync_auto_save_timer(app);
                sync_title_theme_switcher(app);
                refresh_welcome_winform_desc(app);
                if (app.fne_host.is_bridged() && app.fne_host.core_loaded()) {
                    app.fne_host.set_grid_options(app.show_grid, app.general_settings.grid_width,
                                                  app.general_settings.grid_height);
                }
                sync_native_form(app);
                refresh_font_summary(sess);
                populate_general_widgets(sess);
                sync_status_and_title(app);
                log_out(app, ALG_CONSOLE_INFO, "系统配置已恢复默认值，默认配色将在点击“应用”或“确定”后保存。");
            } else if (std::strcmp(cmd, "browse_dbg_out") == 0) {
                alg_widget target = sess.find("sc_dbg_out");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_SAVE, "选择调试输出文件名", "可执行文件 (*.exe)|*.exe|所有文件|*.*",
                    [target](const std::string& p) {
                        if (target) alg_widget_set_text(target, p.c_str());
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "browse_out_dir") == 0) {
                alg_widget target = sess.find("sc_out_dir");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_FOLDER, "选择默认编译输出目录", nullptr,
                    [target](const std::string& p) {
                        if (target) alg_widget_set_text(target, p.c_str());
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "browse_mod_dir") == 0) {
                alg_widget target = sess.find("sc_mod_dirs");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_FOLDER, "添加模块搜索目录", nullptr,
                    [target](const std::string& p) {
                        if (!target || p.empty()) return;
                        const char* cur = alg_widget_get_text(target);
                        auto dirs = core::split_ide_module_dirs(cur ? cur : "");
                        if (std::find(dirs.begin(), dirs.end(), p) == dirs.end()) dirs.push_back(p);
                        const std::string joined = core::join_ide_module_dirs(dirs);
                        alg_widget_set_text(target, joined.c_str());
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "browse_manifest") == 0) {
                alg_widget target = sess.find("sc_manifest_path");
                alg_widget r_def = sess.find("sc_manifest_default");
                alg_widget r_none = sess.find("sc_manifest_none");
                alg_widget r_cust = sess.find("sc_manifest_custom");
                alg_widget btn_br = sess.find("sc_manifest_browse");
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_OPEN, "选择自定义外部清单文件", "清单文件 (*.manifest;*.xml)|*.manifest;*.xml|所有文件|*.*",
                    [target, r_def, r_none, r_cust, btn_br](const std::string& p) {
                        if (target) {
                            alg_widget_set_enabled(target, 1);
                            alg_widget_set_text(target, p.c_str());
                        }
                        if (btn_br) alg_widget_set_enabled(btn_br, 1);
                        if (r_def) algui_radio_set_checked(r_def, 0);
                        if (r_none) algui_radio_set_checked(r_none, 0);
                        if (r_cust) algui_radio_set_checked(r_cust, 1);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "edit_phrases") == 0) {
                open_phrase_editor_dialog(app, true, nullptr, sess.win);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
