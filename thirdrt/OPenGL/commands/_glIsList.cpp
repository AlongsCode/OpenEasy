#include "../library.hpp"

// 命令 72「是否存在列表」

namespace {
    bool implement(std::int32_t 列表号) {
        return glIsList(列表号);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 72, opengl__glIsList, implement,
    (edk::command_desc{"是否存在列表", "glIsList",
        "如果该列表号存在已经编译的列表就返回真，否则返回假。", 8}),
    edk::arg("列表号", "可以直接指定列表号或者使用由“生成列表号”取得的返回值，必须是大于0的整数。"))
