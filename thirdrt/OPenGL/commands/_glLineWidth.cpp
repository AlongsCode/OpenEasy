#include "../library.hpp"

// 命令 106「设置线宽」

namespace {
    bool implement(float 宽度) {
        glLineWidth(宽度); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 106, opengl__glLineWidth, implement,
    (edk::command_desc{"设置线宽", "glLineWidth",
        "为所画的线段设置线条宽度。如果操作系统支持指定的宽度大小，返回真，否则返回假。通过启用和停用“光滑线”功能，来控制线段的放样效果。", 3}),
    edk::arg("宽度", "以像素为单位的正数，负数自动取正，零还原为1。默认为1个像素大小。目前WINDOWS支持的宽度大小在0.5和10.0之间，间隔为0.125，最后使用的实际宽度为最接近这个值的宽度大小。"))
