#pragma once

#include "dialog_host.h"

#include <functional>
#include <memory>
#include <string>

namespace easycore_ide {

struct IdeApp;

std::unique_ptr<DialogSession> open_compile_cond_dialog(
    IdeApp& app, const std::string& init_name = "专业版",
    const std::string& init_macros = "PRO, ENABLE_LOG",
    std::function<void(const std::string&, const std::string&)> on_ok = nullptr,
    bool show = true, bool* out_zero_diag = nullptr, alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_program_config_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_phrase_editor_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_lib_config_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    const char* initial_select_stem = nullptr);

std::unique_ptr<DialogSession> open_global_search_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

} // namespace easycore_ide
