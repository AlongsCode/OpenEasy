#include "../library.hpp"

// 命令 4「删除着色描述表」

namespace {
    bool implement(std::int32_t 着色描述表号) {
        return easygl::destroy(着色描述表号);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 4, opengl__wglDeleteContext, implement,
    (edk::command_desc{"删除着色描述表", "wglDeleteContext",
        "删除当前的着色描述表，解除OPenGL命令对指定的设备的作用。成功返回真，失败返回假。", 1}),
    edk::arg("着色描述表号", "需要删除的着色描述表。"))
