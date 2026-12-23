#include "../library.hpp"

// 命令 71「调用列表」

namespace {
    bool implement(std::int32_t 列表号) {
        glCallList(列表号); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 71, opengl__glCallList, implement,
    (edk::command_desc{"调用列表", "glCallList",
        "调用已经创建的列表。可以重复调用。成功返回真，失败返回假", 8}),
    edk::arg("列表号", "可以直接指定列表号或者使用由“生成列表号”取得的返回值，必须是大于0的整数。"))
