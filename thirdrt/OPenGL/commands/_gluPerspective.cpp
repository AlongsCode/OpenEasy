#include "../library.hpp"

// 命令 20「创建对称透视投影」

namespace {
    void implement(
        double 仰角,
        double 宽度除以高度的比值,
        double 最近距离,
        double 最远距离) {
        gluPerspective(仰角, 宽度除以高度的比值, 最近距离, 最远距离);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 20, opengl__gluPerspective, implement,
    (edk::command_desc{"创建对称透视投影", "gluPerspective",
        "在屏幕里面建立一个四棱台形状的透视投影的三维坐标空间。四棱台的前后两面平行于屏幕，其余四面呈喇叭口形状对称展开。近处物体大，远处物体小。", 2}),
    edk::arg("仰角", "四棱台形状的三维坐标空间的上下两面张开的角度。角度越大，看到的范围越高，范围在0-180度之间。"),
    edk::arg("宽度除以高度的比值", "只有与实际的视口大小相匹配的时候，界面看起来才不会变形。"),
    edk::arg("最近距离", "四棱台形状的三维坐标空间距离屏幕最近的面，必须为正数。"),
    edk::arg("最远距离", "四棱台形状的三维坐标空间距离屏幕最远的面，必须为正数。"))
