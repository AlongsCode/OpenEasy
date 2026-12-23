#include "../library.hpp"

// 命令 98「创建空心二十面体」

namespace {
    void implement() {
        easygl::shape(98);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 98, opengl__glutWireIcosahedron, implement,
    (edk::command_desc{"创建空心二十面体", "glutWireIcosahedron",
        "创建一个中心在坐标原点的外接球半径为一的空心二十面体。", 11}))
