#include "../library.hpp"

// 命令 80「像素缩放」

namespace {
    bool implement(float 横向位置缩放, float 竖向位置缩放) {
        glPixelZoom(横向位置缩放, 竖向位置缩放); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 80, opengl__glPixelZoom, implement,
    (edk::command_desc{"像素缩放", "glPixelZoom",
        "设置接下来的像素操作的缩放比例。成功返回真，失败返回假", 9}),
    edk::arg("横向位置缩放", "大于1表示放大，小于1表示缩小，1表示不进行缩放，必须大于0"),
    edk::arg("竖向位置缩放", "大于1表示放大，小于1表示缩小，1表示不进行缩放，必须大于0"))
