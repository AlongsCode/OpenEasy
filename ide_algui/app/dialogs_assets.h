#pragma once

#include "dialog_host.h"
#include "ide_core/ide_resource_utils.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace easycore_ide {

struct IdeApp;

namespace detail {
using core::format_grouped_u64;
using core::format_res_byte_size;
using core::read_binary_res_file;
using core::write_binary_res_file;
using core::generate_unique_res_name;
using core::WavHeaderInfo;
using core::parse_wav_header_info;
using core::format_sound_format_label;
using core::format_sound_size_label;
} // namespace detail

std::unique_ptr<DialogSession> open_image_slice_dialog(
    IdeApp& app, std::function<void(const std::string&, int32_t, int32_t)> on_ok = nullptr,
    bool show = true, bool* out_zero_diag = nullptr, alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_image_group_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_image_res_prop_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    uint32_t edit_res_id = 0);

std::unique_ptr<DialogSession> open_sound_res_prop_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    uint32_t edit_res_id = 0);

std::unique_ptr<DialogSession> open_image_browser_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_image_prop_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_new_folder_dialog(
    IdeApp& app, std::function<void(const std::string&)> on_ok = nullptr,
    bool show = true, bool* out_zero_diag = nullptr, alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_folder_organize_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_long_text_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    const std::string& initial_text_utf8 = {},
    std::function<void(const std::string&)> on_confirm = nullptr,
    const std::string& title_override_utf8 = {},
    const std::string& prompt_override_utf8 = {});

std::unique_ptr<DialogSession> open_password_input_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    const std::string& hint_utf8 = {},
    std::function<void(const std::string&, bool)> on_submit = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_list_select_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_install_lib_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0, std::function<void()> on_installed = nullptr);

std::unique_ptr<DialogSession> open_loading_tip_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_print_status_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_print_progress_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr,
    alg_window custom_owner = 0);

std::unique_ptr<DialogSession> open_print_preview_bar_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

std::unique_ptr<DialogSession> open_dialog_gallery_dialog(
    IdeApp& app, bool show = true, bool* out_zero_diag = nullptr);

} // namespace easycore_ide
