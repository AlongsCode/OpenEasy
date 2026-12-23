#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 62「显示系统时钟」

namespace {

void fnShowClock() {
#if defined(_WIN32)
    if (HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr)) {
        if (HWND notify = ::FindWindowExW(tray, nullptr, L"TrayNotifyWnd", nullptr)) {
            if (HWND clock = ::FindWindowExW(notify, nullptr, L"TrayClockWClass", nullptr)) {
                ::ShowWindow(clock, SW_SHOW);
                ::UpdateWindow(clock);
            }
            ::UpdateWindow(notify);
        }
        ::UpdateWindow(tray);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 62, eapi_fnShowClock, fnShowClock,
    (edk::command_desc{"显示系统时钟", "ShowClock",
        "", 3, edk::cmd_state_win_only()}))
