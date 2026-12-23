#include "../library.hpp"

// 命令 107「设置点大小」

namespace {
    void implement(float 大小) {
        glPointSize(大小);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 107, opengl__glPointSize, implement,
    (edk::command_desc{"设置点大小", "glPointSize",
        "为所画的点设置点的大小。通过启用和停用“光滑点”功能，来控制点的放样效果。", 3}),
    edk::arg("大小", "以像素为单位的正数，负数自动取正，零还原为1。默认为1个像素大小。"))
