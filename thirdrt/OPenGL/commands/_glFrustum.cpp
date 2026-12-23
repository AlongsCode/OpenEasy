#include "../library.hpp"

// 命令 13「创建透视投影」

namespace {
    void implement(
        double 最左端,
        double 最右端,
        double 最底端,
        double 最顶端,
        double 最近端,
        double 最远端) {
        glFrustum(最左端, 最右端, 最底端, 最顶端, 最近端, 最远端);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 13, opengl__glFrustum, implement,
    (edk::command_desc{"创建透视投影", "glFrustum",
        "在屏幕里面建立一个长方体形状的透视投影的三维坐标空间。长方体的前后两面平行于屏幕，左右两面垂直屏幕并竖直，上下两面垂直屏幕并水平。近处物体大，远处物体小。", 2}),
    edk::arg("最左端", "长方体形状的三维坐标空间的最左端"),
    edk::arg("最右端", "长方体形状的三维坐标空间的最右端"),
    edk::arg("最底端", "长方体形状的三维坐标空间的最底端"),
    edk::arg("最顶端", "长方体形状的三维坐标空间的最顶端"),
    edk::arg("最近端", "长方体形状的三维坐标空间的最近端"),
    edk::arg("最远端", "长方体形状的三维坐标空间的最远端"))
