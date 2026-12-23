#include "../library.hpp"

// 命令 94「创建空心八面体」

namespace {
    void implement() {
        easygl::shape(94);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 94, opengl__glutWireOctahedron, implement,
    (edk::command_desc{"创建空心八面体", "glutWireOctahedron",
        "创建一个中心在坐标原点的外切球半径为一的空心八面体。", 11}))
