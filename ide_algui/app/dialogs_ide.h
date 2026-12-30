#pragma once

#include "dialog_host.h"
#include "ide_core/ide_plugin_contributes.hpp"
#include "ide_core/ide_settings.hpp"
#include "ide_core/ide_smart_var.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fne_codec {
struct UnitFontSpec;
}

namespace easycore_ide {

struct IdeApp;

std::string resolve_ide_file_dialog_dir(const IdeApp& app, int32_t mode,
                                        const char* explicit_dir = nullptr);

void remember_ide_file_dialog_dir(IdeApp& app, int32_t mode, const std::string& chosen_utf8);

std::unique_ptr<DialogSession> open_ide_file_dialog(
    IdeApp& app, int32_t mode, const char* title, const char* filters,
    std::function<void(const std::string&)> on_accept = nullptr, bool show = true,
    alg_window custom_owner = 0,
    std::function<void()> on_cancel = nullptr,
    const char* default_ext = "e",
    const char* initial_dir = nullptr,
    const char* initial_file = nullptr);

std::unique_ptr<DialogSession> open_ide_file_dialog_multi(
    IdeApp& app, int32_t mode, const char* title, const char* filters,
    std::function<void(const std::vector<std::string>&)> on_accept = nullptr, bool show = true,
    alg_window custom_owner = 0,
    std::function<void()> on_cancel = nullptr,
    const char* default_ext = nullptr,
    const char* initial_dir = nullptr,
    const char* initial_file = nullptr);

std::unique_ptr<DialogSession> open_ide_find_replace_dialog(
    IdeApp& app, bool replace_mode, bool show = true);

std::unique_ptr<DialogSession> open_ide_font_dialog(
    IdeApp& app, bool show = true,
    std::function<void()> on_updated = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_hint_table_font_dialog(
    IdeApp& app, bool show = true,
    std::function<void()> on_updated = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_hint_table_settings_dialog(
    IdeApp& app, bool show = true, alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_unit_font_dialog(
    IdeApp& app, const std::string& title_utf8,
    const fne_codec::UnitFontSpec& init_spec,
    std::function<void(const fne_codec::UnitFontSpec&)> on_apply,
    bool show = true);

std::unique_ptr<DialogSession> open_ide_message_dialog(
    IdeApp& app, const char* win_title, const char* instruction, const char* content,
    const char* footer, int32_t common_buttons, const char* verification_text,
    std::function<void(int32_t, bool)> on_done = nullptr, bool show = true,
    int32_t default_button = 0, alg_window owner_win = 0);

std::unique_ptr<DialogSession> open_about_dialog(IdeApp& app, bool show = true);

std::unique_ptr<DialogSession> open_update_dialog(IdeApp& app, bool show = true);

std::unique_ptr<DialogSession> open_changelog_dialog(IdeApp& app, bool show = true);

std::unique_ptr<DialogSession> open_pkg_manager_dialog(
    IdeApp& app, bool show = true, const std::string& initial_filter = {});

std::unique_ptr<DialogSession> open_deps_ask_dialog(IdeApp& app, bool show = true);

std::unique_ptr<DialogSession> open_ide_text_input_dialog(
    IdeApp& app, const char* win_title, const char* prompt,
    const std::string& initial_value,
    std::function<void(const std::string&)> on_ok = nullptr,
    bool show = true, alg_window owner = 0, bool multiline = false, bool variable_tools = false);

void clear_variable_draft(alg_widget edit);

std::unique_ptr<DialogSession> open_plugin_insert_template_dialog(
    IdeApp& app, const core::IdePluginInsertEntry& entry, bool show = true);

std::unique_ptr<DialogSession> open_ide_custom_color_dialog(
    IdeApp& app, const std::string& win_title, uint32_t initial_rgb,
    std::function<void(uint32_t rgb, const std::string& hex_utf8)> on_ok = nullptr,
    bool show = true);

std::unique_ptr<DialogSession> open_menu_editor_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_build_action_edit_dialog(
    IdeApp& app,
    bool is_post_build,
    const core::IdeBuildAction& initial,
    std::function<void(const core::IdeBuildAction&)> on_ok = nullptr,
    bool show = true,
    bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_sys_config_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_first_run_setup_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_new_variable_dialog(
    IdeApp& app,
    const core::SmartVarCandidate& candidate,
    bool show = true,
    std::function<void(const std::string& final_name, core::SmartVarScope scope,
                       const std::string& type_name, bool is_array)> on_confirm = nullptr,
    std::function<void()> on_cancel = nullptr,
    bool* out_zero_diag = nullptr);

// 定义于 ide_code_workspace.cpp：供回车提交流程与自检回归共用
bool apply_smart_var_declaration(IdeApp& app,
                                 alg_widget ce,
                                 int32_t stmt_row,
                                 const core::SmartVarCandidate& candidate,
                                 const std::string& final_name,
                                 core::SmartVarScope scope,
                                 const std::string& type_name,
                                 bool is_array);

size_t handle_statement_undefined_vars(IdeApp& app,
                                       alg_widget ce,
                                       int32_t stmt_row,
                                       std::string_view stmt_text,
                                       bool interactive,
                                       std::vector<core::SmartVarCandidate>* out_candidates = nullptr);

} // namespace easycore_ide

#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "dialogs_assets.h"

namespace easycore_ide {

/// 统一按名字打开对话框（供 --shot-dialog / --self-test / 菜单演示索引共用）
std::unique_ptr<DialogSession> open_dialog_by_name(
    IdeApp& app, const char* name, bool show, bool* out_zero_diag = nullptr);

} // namespace easycore_ide
