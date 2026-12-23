#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 61「隐藏系统时钟」

namespace {

void fnHideClock() {
#if defined(_WIN32)
    if (HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr)) {
        if (HWND notify = ::FindWindowExW(tray, nullptr, L"TrayNotifyWnd", nullptr)) {
            if (HWND clock = ::FindWindowExW(notify, nullptr, L"TrayClockWClass", nullptr)) {
                ::ShowWindow(clock, SW_HIDE);
                ::UpdateWindow(clock);
            }
            ::UpdateWindow(notify);
        }
        ::UpdateWindow(tray);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 61, eapi_fnHideClock, fnHideClock,
    (edk::command_desc{"隐藏系统时钟", "HideClock",
        "", 3, edk::cmd_state_win_only()}))
