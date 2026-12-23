#include "../library.hpp"

// 命令 120「名字出栈」

namespace {
    void implement() {
        glPopName();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 120, opengl__glPopName, implement,
    (edk::command_desc{"名字出栈", "glPopName",
        "停止使用当前的名称。并把栈顶名称退出栈顶名称，不能在名字栈为空的时候出栈。必须在选择模式下使用。否则无效。", 13, abi::CommandState::None, abi::level::high}))
