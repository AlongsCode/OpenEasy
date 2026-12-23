#include "../library.hpp"

// 命令 121「置栈顶名字」

namespace {
    bool implement(std::int32_t 名字) {
        glLoadName(名字); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 121, opengl__glLoadName, implement,
    (edk::command_desc{"置栈顶名字", "glLoadName",
        "设置接下来的图元的名称。如果名字栈为空，将返回假。必须在选择模式下使用。否则无效。", 13, abi::CommandState::None, abi::level::high}),
    edk::arg("名字", "栈顶的名字。"))
