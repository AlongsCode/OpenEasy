#include "../library.hpp"

// 命令 74「设置偏移列表数」

namespace {
    bool implement(std::int32_t 偏移列表数) {
        glListBase(偏移列表数); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 74, opengl__glListBase, implement,
    (edk::command_desc{"设置偏移列表数", "glListBase",
        "为“调用多显示列表”设定一个起始列表号。成功返回真，失败返回假", 8}),
    edk::arg("偏移列表数", "必须是大于0的整数"))
