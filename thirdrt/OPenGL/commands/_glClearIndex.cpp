#include "../library.hpp"

// 命令 47「清除颜色索引」

namespace {
    void implement(float 颜色索引号) {
        glClearIndex(颜色索引号);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 47, opengl__glClearIndex, implement,
    (edk::command_desc{"清除颜色索引", "glClearIndex",
        "设置颜色索引的默认值。不执行本命令前颜色索引号为0。", 5}),
    edk::arg("颜色索引号", nullptr, abi::Raw(abi::ArgState::None), 0))
