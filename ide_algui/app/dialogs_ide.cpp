#include "dialogs_ide_internal.hpp"
#include "dialogs_ide.h"
#include "dialogs_assets.h"
#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "ide_core/ide_smart_var.hpp"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace easycore_ide {

namespace dialogs_ide_detail {

int32_t dialog_number_value(alg_widget w) {
    // 数字框的真实值：优先读内嵌编辑框文本（用户直接键入后未失焦也能拿到），否则回退控件内部值
    const int32_t fallback = algui_number_box_get(w);
    if (!w) return fallback;
    alg_widget ed = algui_number_box_edit(w);
    if (!ed) return fallback;
    const char* raw = alg_widget_get_text(ed);
    if (!raw || !*raw) return fallback;
    std::string s;
    for (const char* p = raw; *p; ++p) {
        if (*p == ',' || *p == ' ' || *p == '\t') continue;
        s.push_back(*p);
    }
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long n = std::strtol(s.c_str(), &end, 10);
    if (end && *end == '\0') return static_cast<int32_t>(n);
    return fallback;
}

} // namespace dialogs_ide_detail

/// 统一按名字打开对话框（供 --shot-dialog / --self-test / 菜单演示索引共用）
std::unique_ptr<DialogSession> open_dialog_by_name(IdeApp& app, const char* name, bool show,
                                                          bool* out_zero_diag) {
    if (!name) return nullptr;
    if (out_zero_diag) *out_zero_diag = true;
    if (std::strcmp(name, "android_settings") == 0) return open_android_settings(app, show, out_zero_diag);
    if (std::strcmp(name, "file_open") == 0)          return open_ide_file_dialog(app, ALGUI_FILE_DLG_OPEN, "打开易语言程序", nullptr, nullptr, show);
    if (std::strcmp(name, "file_save") == 0)          return open_ide_file_dialog(app, ALGUI_FILE_DLG_SAVE, "另存为", nullptr, nullptr, show);
    if (std::strcmp(name, "find") == 0)               return open_ide_find_replace_dialog(app, false, show);
    if (std::strcmp(name, "find_replace") == 0)       return open_ide_find_replace_dialog(app, true, show);
    if (std::strcmp(name, "font") == 0)               return open_ide_font_dialog(app, show);
    if (std::strcmp(name, "about") == 0)              return open_about_dialog(app, show);
    if (std::strcmp(name, "deps_ask") == 0)           return open_deps_ask_dialog(app, show);
    if (std::strcmp(name, "menu_editor") == 0)        return open_menu_editor_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "sys_config") == 0)         return open_sys_config_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "first_run_setup") == 0)    return open_first_run_setup_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "sys_config_colors") == 0) {
        auto s = open_sys_config_dialog(app, false, out_zero_diag);
        if (s) {
            if (auto tabs = s->find("sc_tabs")) {
                algui_tab_set_selected(tabs, 3);
                algui_layout_apply(alg_window_root(s->win));
            }
            if (show) {
                finalize_and_show_dialog(std::move(s), true);
                return nullptr;
            }
        }
        return s;
    }
    if (std::strcmp(name, "sys_config_events") == 0) {
        auto s = open_sys_config_dialog(app, false, out_zero_diag);
        if (s) {
            if (auto tabs = s->find("sc_tabs")) {
                algui_tab_set_selected(tabs, 6);
                algui_layout_apply(alg_window_root(s->win));
            }
            if (show) {
                finalize_and_show_dialog(std::move(s), true);
                return nullptr;
            }
        }
        return s;
    }
    if (std::strcmp(name, "build_action_edit") == 0) {
        const auto defaults = core::default_ide_post_build_actions();
        const core::IdeBuildAction seed = defaults.empty() ? core::IdeBuildAction{} : defaults.front();
        return open_build_action_edit_dialog(app, true, seed, nullptr, show, out_zero_diag);
    }
    if (std::strcmp(name, "program_config") == 0)     return open_program_config_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "compile_cond") == 0)       return open_compile_cond_dialog(app, "Debug_Win64", "DEBUG, ENABLE_LOG, WIN64", nullptr, show, out_zero_diag);
    if (std::strcmp(name, "phrase_editor") == 0)      return open_phrase_editor_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "lib_config") == 0)         return open_lib_config_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "lib_config_scanned") == 0) {
        // 视觉验证模式：在 32 位沙盒探测一批真实常用支持库（不污染磁盘 settings/cache）并选中扩展界面支持库
        static constexpr const char* kShowcaseLibs[] = {
            "iext", "spec", "eAPI", "dp1", "shell", "internet", "RegEx", "cncnv",
            "edroptarget", "eCalc", "HtmlView", "iconv", "commobj", "eImgConverter", "eGrid"
        };
        for (const char* st_name : kShowcaseLibs) {
            const size_t idx = app.fne_host.find_scanned_index(st_name);
            if (idx != static_cast<size_t>(-1)) {
                std::string perr;
                (void)probe_scanned_library_and_cache(app, idx, perr, /*persist_cache=*/false);
            }
        }
        return open_lib_config_dialog(app, show, out_zero_diag, "iext");
    }
    if (std::strcmp(name, "global_search") == 0)      return open_global_search_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "missing_var") == 0)        return open_missing_var_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "new_variable") == 0) {
        core::SmartVarCandidate demo;
        demo.name = "g_窗口标题";
        demo.inferred_type = "文本型";
        demo.inferred_array = false;
        demo.has_inference = true;
        demo.default_scope = core::SmartVarScope::Global;
        demo.matched_prefix = "g_";
        demo.reason = "由「信息框」第 1 个参数推导";
        return open_new_variable_dialog(app, demo, show, nullptr, nullptr, out_zero_diag);
    }
    if (std::strcmp(name, "missing_const") == 0)      return open_missing_const_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "eval_expr") == 0)          return open_eval_expr_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "cond_breakpoint") == 0)    return open_cond_breakpoint_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "runtime_error_loc") == 0)  return open_runtime_error_loc_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "bookmark_jump") == 0)      return open_bookmark_jump_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "lib_module_search") == 0)  return open_lib_module_search_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "module_manager") == 0)     return open_module_manager_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "module_info") == 0)        return open_module_info_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "module_tree_info") == 0)   return open_module_tree_info_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "missing_module") == 0)     return open_missing_module_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "standalone_deps") == 0)    return open_standalone_deps_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "batch_compile") == 0)      return open_batch_compile_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "code_sign") == 0)          return open_code_sign_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_res_prop") == 0)     return open_image_res_prop_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "sound_res_prop") == 0)     return open_sound_res_prop_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_group") == 0)        return open_image_group_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_slice") == 0)        return open_image_slice_dialog(app, nullptr, show, out_zero_diag);
    if (std::strcmp(name, "image_browser") == 0)      return open_image_browser_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "image_prop") == 0)         return open_image_prop_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "new_folder") == 0)         return open_new_folder_dialog(app, nullptr, show, out_zero_diag);
    if (std::strcmp(name, "folder_organize") == 0)    return open_folder_organize_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "long_text") == 0)          return open_long_text_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "password_input") == 0)     return open_password_input_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "list_select") == 0)        return open_list_select_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "install_lib") == 0)        return open_install_lib_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "loading_tip") == 0)        return open_loading_tip_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "print_status") == 0)       return open_print_status_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "print_preview_bar") == 0)  return open_print_preview_bar_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "print_progress") == 0)     return open_print_progress_dialog(app, show, out_zero_diag);
    if (std::strcmp(name, "dialog_gallery") == 0)     return open_dialog_gallery_dialog(app, show, out_zero_diag);
    return nullptr;
}

} // namespace easycore_ide
