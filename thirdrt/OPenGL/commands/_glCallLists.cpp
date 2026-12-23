#include "../library.hpp"

// 命令 75「调用多显示列表」

namespace {
    void implement(edk::array_view<std::int32_t> 列表号数组) {
        auto items = easygl::values(列表号数组, 列表号数组.size());
        if (!items.empty()) glCallLists((GLsizei)items.size(), GL_INT, items.data());
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 75, opengl__glCallLists, implement,
    (edk::command_desc{"调用多显示列表", "glCallLists",
        "等效为多次使用“调用列表”的结果。", 8}),
    edk::arg("列表号数组", "保存一系列即将被依次调用的列表号的一维数组。如果列表号不存在，将看不到效果。"))
