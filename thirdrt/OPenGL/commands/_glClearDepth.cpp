#include "../library.hpp"

// 命令 45「清除深度缓存」

namespace {
    void implement(double 深度) {
        glClearDepth(深度);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 45, opengl__glClearDepth, implement,
    (edk::command_desc{"清除深度缓存", "glClearDepth",
        "设置深度缓存的默认值。", 5}),
    edk::arg("深度", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 1))
