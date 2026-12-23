#include "../library.hpp"

// 命令 124「到空间坐标」

namespace {
    bool implement(
        double 屏幕坐标横向位置,
        double 屏幕坐标纵向位置,
        double 屏幕深度,
        edk::byref<double> 存放空间坐标横向位置的变量,
        edk::byref<double> 存放空间坐标竖向位置的变量,
        edk::byref<double> 存放空间坐标纵向位置的变量) {
        return easygl::project(false, 屏幕坐标横向位置, 屏幕坐标纵向位置, 屏幕深度, 存放空间坐标横向位置的变量, 存放空间坐标竖向位置的变量, 存放空间坐标纵向位置的变量);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 124, opengl__gluUnProject, implement,
    (edk::command_desc{"到空间坐标", "gluUnProject",
        "将组件的屏幕坐标转换到OPenGL的空间坐标。成功返回真，否则返回假。", 13}),
    edk::arg("屏幕坐标横向位置", "窗口组件中的横向位置"),
    edk::arg("屏幕坐标纵向位置", "窗口组件中的纵向位置"),
    edk::arg("屏幕深度", "0表示与投影坐标系中的最近的平面,1表示最远的平面。"),
    edk::arg("存放空间坐标横向位置的变量", "OPenGL的空间坐标系中的横向位置"),
    edk::arg("存放空间坐标竖向位置的变量", "OPenGL的空间坐标系中的竖向位置"),
    edk::arg("存放空间坐标纵向位置的变量", "OPenGL的空间坐标系中的纵向位置"))
