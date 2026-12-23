#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 57「隐藏桌面图标」

namespace {

#if defined(_WIN32)
HWND find_desktop_defview() noexcept {
    if (HWND progman = ::FindWindowW(L"Progman", nullptr)) {
        if (HWND defView = ::FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr)) {
            return defView;
        }
    }
    HWND found = nullptr;
    ::EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        if (HWND defView = ::FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr)) {
            *reinterpret_cast<HWND*>(lParam) = defView;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&found));
    return found;
}
#endif

void fnHideDesktopIcon() {
#if defined(_WIN32)
    if (HWND defView = find_desktop_defview()) {
        ::ShowWindow(defView, SW_HIDE);
        ::UpdateWindow(defView);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 57, eapi_fnHideDesktopIcon, fnHideDesktopIcon,
    (edk::command_desc{"隐藏桌面图标", "HideDesktopIcon",
        "", 3, edk::cmd_state_win_only()}))
