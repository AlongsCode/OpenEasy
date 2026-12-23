#include "../library.hpp"

// 命令 40「强制结束绘图操作」

namespace {
    void implement() {
        glFlush();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 40, opengl__glFlush, implement,
    (edk::command_desc{"强制结束绘图操作", "glFlush",
        "单缓存模式下才可以使用。强制结束，并且返回，不管已经提交的OpenGL命令是否执行完毕。不能在“开始画”和“停止画”之间执行本语句。", 5}))
