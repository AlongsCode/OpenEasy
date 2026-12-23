#include "../library.hpp"

// 命令 76「设置光栅位置」

namespace {
    void implement(double 横向位置, double 竖向位置) {
        glRasterPos2d(横向位置, 竖向位置);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 76, opengl__glRasterPos, implement,
    (edk::command_desc{"设置光栅位置", "glRasterPos",
        "设置下一次对光栅操作的坐标位置，会受到坐标变换的影响。如果要改变像素的颜色必须在本命令之前使用。", 9}),
    edk::arg("横向位置", "光栅原点到当前矩阵的坐标系原点的横向距离，单位与坐标系相同。正数时光栅原点在坐标原点右边，反之在左边，0表示相同。"),
    edk::arg("竖向位置", "光栅原点到当前矩阵的坐标系原点的竖向距离，单位与坐标系相同。正数时光栅原点在坐标原点上边，反之在下边，0表示相同。"))
