#include "../library.hpp"

// 命令 5「取任意设备句柄」

namespace {
    std::int32_t implement(std::int32_t 窗口句柄) {
        return static_cast<int>((INT_PTR)GetDC(easygl::window(窗口句柄)));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 5, opengl__gethdc, implement,
    (edk::command_desc{"取任意设备句柄", "gethdc",
        "可以取得任意一个窗口组件的设备句柄，成功返回着色描述表号，失败返回0。", 1}),
    edk::arg("窗口句柄", nullptr))
