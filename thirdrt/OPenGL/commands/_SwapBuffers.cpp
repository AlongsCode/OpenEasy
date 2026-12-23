#include "../library.hpp"

// 命令 38「交换缓存」

namespace {
    bool implement(std::int32_t 设备句柄) {
        return SwapBuffers(easygl::dc(设备句柄)) != FALSE;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 38, opengl__SwapBuffers, implement,
    (edk::command_desc{"交换缓存", "SwapBuffers",
        "交换后台缓存与前台缓存。将后台缓存显示出来，对前台缓存进行操作。成功返回真，失败返回假。在双缓存模式下才用效。", 5}),
    edk::arg("设备句柄", nullptr))
