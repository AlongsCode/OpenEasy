#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 63「隐藏开始按钮」

namespace {

void fnHideStartButton() {
#if defined(_WIN32)
    if (HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr)) {
        HWND startBtn = ::FindWindowExW(tray, nullptr, L"Start", nullptr);
        if (!startBtn) {
            startBtn = ::FindWindowExW(tray, nullptr, L"Button", nullptr);
        }
        if (!startBtn) {
            startBtn = ::GetDlgItem(tray, 304);
        }
        if (startBtn) {
            ::ShowWindow(startBtn, SW_HIDE);
            ::UpdateWindow(startBtn);
        }
        ::UpdateWindow(tray);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 63, eapi_fnHideStartButton, fnHideStartButton,
    (edk::command_desc{"隐藏开始按钮", "HideStartButton",
        "", 3, edk::cmd_state_win_only()}))
