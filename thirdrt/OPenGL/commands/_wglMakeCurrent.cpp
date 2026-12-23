#include "../library.hpp"

// 命令 3「置当前着色描述表」

namespace {
    bool implement(std::int32_t 设备句柄, std::int32_t 着色描述表号) {
        return easygl::current(设备句柄, 着色描述表号);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 3, opengl__wglMakeCurrent, implement,
    (edk::command_desc{"置当前着色描述表", "wglMakeCurrent",
        "设置当前的着色描述表，成功以后所有OPenGL命令都作用在指定的设备上。成功返回真，失败返回假。在不使用着色描述表的时候要释放当前着色描述表。", 1}),
    edk::arg("设备句柄", "需要设置着色描述表的设备句柄。0表示释放当前着色描述表。"),
    edk::arg("着色描述表号", "需要设置的着色描述表，0表示释放当前着色描述表。"))
