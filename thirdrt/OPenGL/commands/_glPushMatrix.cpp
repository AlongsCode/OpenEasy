#include "../library.hpp"

// 命令 16「矩阵入栈」

namespace {
    void implement() {
        glPushMatrix();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 16, opengl__glPushMatrix, implement,
    (edk::command_desc{"矩阵入栈", "glPushMatrix",
        "把当前矩阵压入栈顶。", 2}))
