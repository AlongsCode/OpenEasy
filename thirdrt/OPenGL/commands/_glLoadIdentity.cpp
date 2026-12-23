#include "../library.hpp"

// 命令 8「矩阵复位」

namespace {
    void implement() {
        glLoadIdentity();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 8, opengl__glLoadIdentity, implement,
    (edk::command_desc{"矩阵复位", "glLoadIdentity",
        "让当前选中的坐标系回到原点。", 2}))
