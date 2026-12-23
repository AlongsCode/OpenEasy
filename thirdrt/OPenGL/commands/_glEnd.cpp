#include "../library.hpp"

// 命令 22「停止画」

namespace {
    void implement() {
        glEnd();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 22, opengl__glEnd, implement,
    (edk::command_desc{"停止画", "glEnd",
        "必须与“开始画”搭配使用，单独使用不会有效果。", 3}))
