#include "../library.hpp"

// 命令 119「名字入栈」

namespace {
    void implement(std::int32_t 名字) {
        glPushName(名字);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 119, opengl__glPushName, implement,
    (edk::command_desc{"名字入栈", "glPushName",
        "设置接下来的图元的名称。并把指定名称压入栈顶,不能超出最大名字栈长度。每个图元的名字与当时出现在名字栈中所有的名字有关。因此一个图元可以拥有多个名字。连续重复使用本命令即可达到命名多级名字的效果。必须在选择模式下使用。否则无效。", 13, abi::CommandState::None, abi::level::high}),
    edk::arg("名字", "压入栈顶的名字。"))
