#include "../library.hpp"

// 命令 108「设置曲线控制点」

namespace {
    std::int32_t implement(
        double U参数上限,
        double U参数下限,
        edk::array_view<double> 控制点) {
        return easygl::curve(U参数上限, U参数下限, 控制点);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 108, opengl__glMap1, implement,
    (edk::command_desc{"设置曲线控制点", "glMap1",
        "为Bezier曲线定义控制点。定义了控制点后，才可以画曲线。成功返回有效的控制点数，失败返回0。始终保持这样的曲线，直到再次使用本命令改变控制点。\r\n\t本命令使用参数方程来定义曲线上的每个顶点。\r\n\t\tX = f （U ）\r\n\t\tY = f （U ）\r\n\t\tZ = f （U ）\r\n\t其中X、Y、Z分别代表曲线上的点的横向位置、竖向位置和纵向位置，U代表参数方程f（）的参数\r\n当参数 U 发生变化的时候，X、Y、Z也相应的改变。", 3}),
    edk::arg("U参数上限", "U参数的起始值。"),
    edk::arg("U参数下限", "U参数的终止值。"),
    edk::arg("控制点", "用来描述控制点的数组，按照U1（X、Y、Z），U2（X、Y、Z），U3（X、Y、Z）...的顺序排列。"))
