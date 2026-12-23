#include "../library.hpp"

// 命令 30「标记边界线」

namespace {
    void implement(bool 是否为边界线) {
        glEdgeFlag(是否为边界线);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 30, opengl__glEdgeFlag, implement,
    (edk::command_desc{"标记边界线", "glEdgeFlag",
        "在“设置点”之前使用，指定多边形的该点或者线是否是边界线的一部分。只有当多边形的模式为点或者线的时候才有意义。", 3}),
    edk::arg("是否为边界线", "真表示属于多边形，需要显示，假表示不显示。"))
