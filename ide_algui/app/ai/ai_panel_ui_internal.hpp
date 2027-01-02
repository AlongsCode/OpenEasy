#pragma once

#include "ai/ai_subsystem.hpp"

#include <cstdint>

namespace easycore_ide::ai::detail {

void style_ai_compact_btn(alg_widget btn, bool lt, bool primary = false, bool danger = false);
void style_ai_input_edit(alg_widget ed, bool lt);
void style_ai_model_combo(alg_widget cb, bool lt, bool configured);
float compute_ai_composer_height(const AiSubsystem& st) noexcept;

void open_ai_image_picker(IdeAiHost& host);
bool try_handle_clipboard_paste_shortcut(IdeAiHost& host,
                                         int32_t key,
                                         int32_t shift,
                                         int32_t ctrl,
                                         int32_t alt);

} // namespace easycore_ide::ai::detail
