#pragma once

#include "ide_app.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace easycore_ide::dialogs_config_detail {

inline void set_themed_status_label(alg_widget lbl, const std::string& text, bool is_error) {
    if (!lbl) return;
    const bool lt = active_light_theme();
    const alg_color col = is_error
        ? (lt ? alg_color{220, 38, 38, 255} : alg_color{243, 139, 168, 255})
        : (lt ? alg_color{90, 90, 102, 255} : alg_color{166, 166, 172, 255});
    alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, col);
    alg_widget_set_text(lbl, text.c_str());
}

inline std::string flatten_oneline(const std::string& raw, size_t max_bytes = 120) {
    std::string out;
    out.reserve(std::min(raw.size(), max_bytes + 4));
    bool prev_sp = false;
    size_t i = 0;
    bool truncated = false;
    while (i < raw.size()) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!prev_sp && !out.empty()) {
                if (out.size() + 1 > max_bytes) { truncated = true; break; }
                out.push_back(' ');
            }
            prev_sp = true;
            ++i;
            continue;
        }
        size_t step = 1;
        if ((c & 0x80u) == 0u) step = 1;
        else if ((c & 0xE0u) == 0xC0u) step = 2;
        else if ((c & 0xF0u) == 0xE0u) step = 3;
        else if ((c & 0xF8u) == 0xF0u) step = 4;
        if (i + step > raw.size()) break;
        if (out.size() + step > max_bytes) {
            truncated = true;
            break;
        }
        out.append(raw, i, step);
        prev_sp = (step == 1 && c == ' ');
        i += step;
    }
    if (truncated && !out.empty()) out += "...";
    return out;
}

inline std::string parent_dir_utf8(const std::string& path_utf8) {
    if (path_utf8.empty()) return {};
    const auto p = core::utf8_to_fs_path(path_utf8);
    return core::fs_path_to_utf8(p.parent_path());
}

inline uint64_t resolve_lib_platform_filter_mask(int32_t combo_idx, edk::abi::OsFlag active_os) {
    using edk::platform::ExtOs;
    using edk::platform::Raw;
    constexpr uint64_t kMasks[]{
        0ull,
        0ull,
        Raw(ExtOs::Windows),
        Raw(ExtOs::Linux),
        Raw(ExtOs::Android),
        Raw(ExtOs::Unix),
        Raw(ExtOs::HarmonyOS),
    };
    const int32_t idx = std::clamp(combo_idx, 0, 6);
    return idx == 1 ? Raw(edk::platform::from_legacy_os(active_os)) : kMasks[idx];
}

} // namespace easycore_ide::dialogs_config_detail
