#pragma once

#include "dialog_host.h"
#include "ide_core/ide_project_store.hpp"

#include <memory>
#include <string>

namespace easycore_ide {

struct IdeApp;

namespace detail {
std::string resolve_ide_module_path(const IdeApp& app, const std::string& recorded_path);
bool is_module_file_present(const IdeApp& app, const std::string& path_utf8);
std::string format_ec_module_detail(const core::EcModuleSummary& s);
std::string format_ec_password_prompt(const std::string& ec_path,
                                      const core::EcModuleSummary& sum,
                                      int attempt);
bool extract_runtime_error_pair(const std::string& text,
                                uint32_t& out_handler_id,
                                uint32_t& out_stmt_offset);
bool parse_runtime_error_location(const std::string& raw_v1,
                                  const std::string& raw_v2,
                                  uint32_t& out_handler_id,
                                  uint32_t& out_stmt_offset);
} // namespace detail

std::unique_ptr<DialogSession> open_missing_var_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_missing_const_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_eval_expr_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    const std::string& initial_expr = {});

std::unique_ptr<DialogSession> open_cond_breakpoint_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_runtime_error_loc_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_bookmark_jump_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_lib_module_search_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_module_tree_info_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0,
    const core::EcModuleSummary* summary = nullptr);

std::unique_ptr<DialogSession> open_module_info_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0,
    const core::EcModuleSummary* summary = nullptr);

std::unique_ptr<DialogSession> open_module_manager_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_missing_module_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_standalone_deps_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_batch_compile_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_code_sign_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

} // namespace easycore_ide
