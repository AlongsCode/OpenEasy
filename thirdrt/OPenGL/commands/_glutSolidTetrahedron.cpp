#include "../library.hpp"

// 命令 95「创建实心四面体」

namespace {
    void implement() {
        easygl::shape(95);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 95, opengl__glutSolidTetrahedron, implement,
    (edk::command_desc{"创建实心四面体", "glutSolidTetrahedron",
        "创建一个中心在坐标原点的外接球半径为根号三的实心四面体。", 11}))
