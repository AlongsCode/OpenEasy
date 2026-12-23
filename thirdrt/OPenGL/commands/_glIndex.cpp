#include "../library.hpp"

// 命令 49「设置颜色索引」

namespace {
    void implement(float 颜色索引号) {
        glIndexf(颜色索引号);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 49, opengl__glIndex, implement,
    (edk::command_desc{"设置颜色索引", "glIndex",
        "设置接下来的图元的颜色。能在“开始画”和“停止画”之间执行本语句。只有在颜色索引模式下有效。", 5}),
    edk::arg("颜色索引号", nullptr))
