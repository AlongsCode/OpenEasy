#include "../library.hpp"

// 命令 93「创建实心八面体」

namespace {
    void implement() {
        easygl::shape(93);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 93, opengl__glutSolidOctahedron, implement,
    (edk::command_desc{"创建实心八面体", "glutSolidOctahedron",
        "创建一个中心在坐标原点的外接球半径为一的实心八面体。", 11}))
