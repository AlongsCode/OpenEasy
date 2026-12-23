#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace easy_lang {

struct UiConvertOptions {
    bool pretty = true;                    // 2 空格 JSON / 缩进 .ui.ez
    int indent_spaces = 4;
    bool validate_paths = true;            // 校验 @file:/@asset: 工程相对路径
    std::string default_backend = "algui"; // "algui" | "win32"
};

struct UiConvertResult {
    bool ok = true;
    std::string output;
    std::string error;
    uint32_t error_line = 0;
    uint32_t error_col = 0;
};

// 校验工程相对路径不越界（拒绝空路径、控制字符、绝对路径、盘符和 ..）
[[nodiscard]] bool is_safe_project_rel_path(std::string_view path) noexcept;

[[nodiscard]] UiConvertResult eui_to_json(std::string_view eui_utf8, const UiConvertOptions& opts = {});
[[nodiscard]] UiConvertResult json_to_eui(std::string_view jsonc_utf8, const UiConvertOptions& opts = {});
[[nodiscard]] UiConvertResult canonicalize_ui_json(std::string_view jsonc_utf8, const UiConvertOptions& opts = {});
[[nodiscard]] bool ui_json_structurally_equal(std::string_view jsonc_a,
                                              std::string_view jsonc_b,
                                              std::string* diff_error = nullptr);

} // namespace easy_lang
