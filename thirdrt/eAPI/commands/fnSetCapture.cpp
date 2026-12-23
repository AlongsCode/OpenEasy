#include "../library.hpp"

#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 72「捕获鼠标」

namespace {

std::int32_t fnSetCapture([[maybe_unused]] std::int32_t 窗口句柄) {
#if defined(_WIN32)
    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::intptr_t>(窗口句柄));
    HWND prev = ::SetCapture(hwnd);
    return static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(prev));
#else
    return 0;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 72, eapi_fnSetCapture, fnSetCapture,
    (edk::command_desc{"捕获鼠标", "SetCapture",
        "将鼠标捕获设置到指定的窗口。在鼠标按钮按下的时候，这个窗口会为当前应用程序或整个系统接收所有鼠标输入。返回值为之前拥有鼠标捕获的窗口的句柄，如没有这样的窗口则返回空。", 3, edk::cmd_state_win_only()}),
    edk::arg("窗口句柄", "要接收所有鼠标输入的窗口的句柄。"))
