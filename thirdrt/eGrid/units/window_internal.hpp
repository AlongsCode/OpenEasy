#pragma once

#include "grid.hpp"

namespace egrid::window_detail {

inline constexpr UINT_PTR k_keydown_tracker_id = 0x45475244u; // 'EGRD'
inline constexpr UINT k_msg_finish_edit = WM_APP + 0x47;
inline constexpr UINT_PTR k_flash_timer_id = 0x45475246u; // 'EGRF'

inline COLORREF native_color(int color, int fallback) {
    if (color == static_cast<int>(0xff000000u) || color == -1)
        return GetSysColor(fallback);
    return static_cast<COLORREF>(color) & 0xffffff;
}

void paint_buffered(Grid &grid, HDC target, RECT rect);

} // namespace egrid::window_detail
