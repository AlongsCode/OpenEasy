#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 59「隐藏任务栏」

namespace {

void fnHideTaskBar() {
#if defined(_WIN32)
    if (HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr)) {
        ::ShowWindow(tray, SW_HIDE);
        ::UpdateWindow(tray);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 59, eapi_fnHideTaskBar, fnHideTaskBar,
    (edk::command_desc{"隐藏任务栏", "HideTaskBar",
        "", 3, edk::cmd_state_win_only()}))
