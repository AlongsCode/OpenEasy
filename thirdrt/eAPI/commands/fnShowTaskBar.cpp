#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 60「显示任务栏」

namespace {

void fnShowTaskBar() {
#if defined(_WIN32)
    if (HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr)) {
        ::ShowWindow(tray, SW_SHOW);
        ::UpdateWindow(tray);
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 60, eapi_fnShowTaskBar, fnShowTaskBar,
    (edk::command_desc{"显示任务栏", "ShowTaskBar",
        "", 3, edk::cmd_state_win_only()}))
