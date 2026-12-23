#include "../library.hpp"

// 命令 2「创建着色描述表」

namespace {
    std::int32_t implement(std::int32_t 设备句柄) {
        return easygl::create(设备句柄);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 2, opengl__wglCreateContext, implement,
    (edk::command_desc{"创建着色描述表", "wglCreateContext",
        "为设备创建着色描述表，成功返回着色描述表号，失败返回0。在不用的时候必须删除着色描述表。", 1}),
    edk::arg("设备句柄", "需要创建着色描述表的设备句柄。"))
