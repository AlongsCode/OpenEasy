#include "../library.hpp"

// 命令 97「创建实心二十面体」

namespace {
    void implement() {
        easygl::shape(97);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 97, opengl__glutSolidIcosahedron, implement,
    (edk::command_desc{"创建实心二十面体", "glutSolidIcosahedron",
        "创建一个中心在坐标原点的外接球半径为一的实心二十面体。", 11}))
