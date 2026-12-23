#include "../library.hpp"

// 命令 123「到屏幕坐标」

namespace {
    bool implement(
        double 空间坐标横向位置,
        double 空间坐标竖向位置,
        double 空间坐标纵向位置,
        edk::byref<double> 存放屏幕坐标横向位置的变量,
        edk::byref<double> 存放屏幕坐标纵向位置的变量,
        edk::byref<double> 存放屏幕深度的变量) {
        return easygl::project(true, 空间坐标横向位置, 空间坐标竖向位置, 空间坐标纵向位置, 存放屏幕坐标横向位置的变量, 存放屏幕坐标纵向位置的变量, 存放屏幕深度的变量);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 123, opengl__gluProject, implement,
    (edk::command_desc{"到屏幕坐标", "gluProject",
        "将OPenGL的空间坐标转换到组件的屏幕坐标。成功返回真，否则返回假。", 13}),
    edk::arg("空间坐标横向位置", "OPenGL的空间坐标系中的横向位置"),
    edk::arg("空间坐标竖向位置", "OPenGL的空间坐标系中的竖向位置"),
    edk::arg("空间坐标纵向位置", "OPenGL的空间坐标系中的纵向位置"),
    edk::arg("存放屏幕坐标横向位置的变量", "窗口组件中的横向位置"),
    edk::arg("存放屏幕坐标纵向位置的变量", "窗口组件中的纵向位置"),
    edk::arg("存放屏幕深度的变量", "0表示与投影坐标系中的最近的平面,1表示最远的平面。"))
