#include "../library.hpp"

// 命令 7「释放设备句柄」

namespace {
    std::int32_t implement(std::int32_t 窗口句柄, std::int32_t 设备句柄) {
        return ReleaseDC(easygl::window(窗口句柄), easygl::dc(设备句柄));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 7, opengl__ReleaseDC, implement,
    (edk::command_desc{"释放设备句柄", "ReleaseDC",
        "释放由调用“取任意设备句柄”命令获取的指定设备场景，执行成功为1，失败为0。", 1}),
    edk::arg("窗口句柄", nullptr),
    edk::arg("设备句柄", "需要释放的设备句柄。"))
