#include "../library.hpp"

// 命令 14「创建正投影」

namespace {
    void implement(
        double 最左端,
        double 最右端,
        double 最底端,
        double 最顶端,
        double 最近端,
        double 最远端) {
        glOrtho(最左端, 最右端, 最底端, 最顶端, 最近端, 最远端);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 14, opengl__glOrtho, implement,
    (edk::command_desc{"创建正投影", "glOrtho",
        "在屏幕里面建立一个长方体形状的正投影的三维坐标空间。长方体的前后两面平行于屏幕，左右两面垂直屏幕并竖直，上下两面垂直屏幕并水平。近处物体和远处物体一样的大。", 2}),
    edk::arg("最左端", "长方体形状的三维坐标空间的最左端"),
    edk::arg("最右端", "长方体形状的三维坐标空间的最左端"),
    edk::arg("最底端", "长方体形状的三维坐标空间的最底端"),
    edk::arg("最顶端", "长方体形状的三维坐标空间的最顶端"),
    edk::arg("最近端", "长方体形状的三维坐标空间的最近端"),
    edk::arg("最远端", "长方体形状的三维坐标空间的最远端"))
