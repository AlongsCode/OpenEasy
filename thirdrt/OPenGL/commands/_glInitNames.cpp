#include "../library.hpp"

// 命令 118「清空名字栈」

namespace {
    std::int32_t implement() {
        GLint size=0; glGetIntegerv(GL_MAX_NAME_STACK_DEPTH,&size); glInitNames(); return size;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 118, opengl__glInitNames, implement,
    (edk::command_desc{"清空名字栈", "glInitNames",
        "清空名字栈中的所有名字。返回最大名字栈长度。必须在选择模式下使用。否则无效。", 13, abi::CommandState::None, abi::level::high}))
