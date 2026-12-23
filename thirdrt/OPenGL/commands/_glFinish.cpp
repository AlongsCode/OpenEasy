#include "../library.hpp"

// 命令 39「结束绘图操作」

namespace {
    void implement() {
        glFinish();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 39, opengl__glFinish, implement,
    (edk::command_desc{"结束绘图操作", "glFinish",
        "单缓存模式下才可以使用。等待所有已经提交的OpenGL命令执行完毕后才返回。不能在“开始画”和“停止画”之间执行本语句。", 5}))
