#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 64「显示开始按钮」

namespace {

void fnShowStartButton() {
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
            ::ShowWindow(startBtn, SW_SHOW);
            ::UpdateWindow(startBtn);
        }
        ::UpdateWindow(tray);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 64, eapi_fnShowStartButton, fnShowStartButton,
    (edk::command_desc{"显示开始按钮", "ShowStartButton",
        "", 3, edk::cmd_state_win_only()}))
