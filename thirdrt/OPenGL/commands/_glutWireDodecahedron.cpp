#include "../library.hpp"

// 命令 92「创建空心十二面体」

namespace {
    void implement() {
        easygl::shape(92);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 92, opengl__glutWireDodecahedron, implement,
    (edk::command_desc{"创建空心十二面体", "glutWireDodecahedron",
        "创建一个中心在坐标原点的外接球半径为三分之二根号三的空心十二面体。", 11}))
