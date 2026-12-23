#include "../library.hpp"

// 命令 96「创建空心四面体」

namespace {
    void implement() {
        easygl::shape(96);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 96, opengl__glutWireTetrahedron, implement,
    (edk::command_desc{"创建空心四面体", "glutWireTetrahedron",
        "创建一个中心在坐标原点的外接球半径为根号三的空心四面体。", 11}))
