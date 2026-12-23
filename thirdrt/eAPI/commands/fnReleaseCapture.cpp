#include "../library.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

// 命令 73「释放鼠标」

namespace {

bool fnReleaseCapture() {
#if defined(_WIN32)
    return ::ReleaseCapture() != 0;
#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 73, eapi_fnReleaseCapture, fnReleaseCapture,
    (edk::command_desc{"释放鼠标", "ReleaseCapture",
        "为当前的应用程序释放鼠标捕获。成功返回真、失败返回假。", 3, edk::cmd_state_win_only()}))
