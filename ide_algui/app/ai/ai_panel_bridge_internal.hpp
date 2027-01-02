#pragma once

#include "ai/ai_subsystem.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide::ai::detail {

std::string resolve_project_dir_from_app(const IdeApp& app);

void run_external_easycl_check_hook(const core::IdeProjectDoc& doc,
                                    const std::string& easycl_path,
                                    const std::string& toolchain_root,
                                    std::vector<core::BuildDiagnostic>& out_diags,
                                    std::string& out_summary);

bool commit_universal_ui_hook(IdeApp& app,
                              size_t form_idx,
                              const std::string& layout_json,
                              const std::string* style_css,
                              const char* desc,
                              std::string& out_err);

bool capture_designer_preview_hook(IdeApp& app,
                                   AiSubsystem& st,
                                   size_t form_idx,
                                   std::string& out_png_path,
                                   int& out_w,
                                   int& out_h,
                                   std::string& out_err);

void on_project_mutated_hook(IdeApp& app, IdeAiHost& host);

std::vector<std::string> list_available_libraries_hook(const IdeApp& app);
bool enable_library_hook(IdeApp& app, const std::string& stem, std::string& out_err);

std::vector<core::AiLocalModuleInfo> list_local_modules_hook(const IdeApp& app);

bool add_module_hook(IdeApp& app,
                     const std::string& name_or_path,
                     const std::string& password,
                     std::string& out_name,
                     std::string& out_path,
                     std::string& out_err);

bool remove_module_hook(IdeApp& app,
                        const std::string& name_or_path,
                        std::string& out_name,
                        std::string& out_err);

bool reload_module_hook(IdeApp& app,
                        const std::string& name_or_path,
                        const std::string& password,
                        std::string& out_name,
                        bool& out_changed,
                        std::string& out_err);

bool apply_win32_properties_hook(
    IdeApp& app,
    size_t form_idx,
    const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& unit_props,
    std::string& out_err);

bool read_win32_properties_hook(
    IdeApp& app,
    size_t form_idx,
    std::vector<std::vector<std::pair<std::string, std::string>>>& out_unit_props);

} // namespace easycore_ide::ai::detail
