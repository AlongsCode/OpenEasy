#include "../library.hpp"

// 命令 91「创建实心十二面体」

namespace {
    void implement() {
        easygl::shape(91);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 91, opengl__glutSolidDodecahedron, implement,
    (edk::command_desc{"创建实心十二面体", "glutSolidDodecahedron",
        "创建一个中心在坐标原点的外接球半径为三分之二根号三的实心十二面体。", 11}))
