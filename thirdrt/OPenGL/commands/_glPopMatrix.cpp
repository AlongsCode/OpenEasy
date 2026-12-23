#include "../library.hpp"

// 命令 17「矩阵出栈」

namespace {
    void implement() {
        glPopMatrix();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 17, opengl__glPopMatrix, implement,
    (edk::command_desc{"矩阵出栈", "glPopMatrix",
        "退出栈顶矩阵。", 2}))
