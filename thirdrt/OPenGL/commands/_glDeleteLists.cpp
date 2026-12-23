#include "../library.hpp"

// 命令 73「删除列表列」

namespace {
    bool implement(std::int32_t 起始列表号, std::int32_t 列表数) {
        glDeleteLists(起始列表号, 列表数); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 73, opengl__glDeleteLists, implement,
    (edk::command_desc{"删除列表列", "glDeleteLists",
        "删除一列连续的列表。成功返回真，失败返回假", 8}),
    edk::arg("起始列表号", "必须是大于0的整数"),
    edk::arg("列表数", "必须是大于0的整数"))
