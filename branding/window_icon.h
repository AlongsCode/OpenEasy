#pragma once
#ifdef _WIN32
#include <windows.h>

inline void apply_product_icon(HWND hwnd) {
    auto module = GetModuleHandleW(nullptr);
    for (int size : {ICON_BIG, ICON_SMALL}) {
        int px = GetSystemMetrics(size == ICON_BIG ? SM_CXICON : SM_CXSMICON);
        auto icon = LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, px, px, LR_SHARED);
        if (icon) SendMessageW(hwnd, WM_SETICON, size, reinterpret_cast<LPARAM>(icon));
    }
}
#endif
