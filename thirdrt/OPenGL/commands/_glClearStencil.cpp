#include "../library.hpp"

// 命令 46「清除模板缓存」

namespace {
    void implement(std::int32_t 模板值) {
        glClearStencil(模板值);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 46, opengl__glClearStencil, implement,
    (edk::command_desc{"清除模板缓存", "glClearStencil",
        "设置模板缓存的默认值。不执行本命令前模板值为0。", 5}),
    edk::arg("模板值", nullptr, abi::Raw(abi::ArgState::None), 0))
