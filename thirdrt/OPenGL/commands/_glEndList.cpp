#include "../library.hpp"

// 命令 69「停止创建列表」

namespace {
    void implement() {
        glEndList();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 69, opengl__glEndList, implement,
    (edk::command_desc{"停止创建列表", "glEndList",
        "与“开始创建列表”搭配使用。", 8}))
