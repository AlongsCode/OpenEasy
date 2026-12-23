#include "../library.hpp"

// 命令 112「设置曲面控制点」

namespace {
    std::int32_t implement(
        double U参数上限,
        double U参数下限,
        std::int32_t U向控制点数,
        double V参数上限,
        double V参数下限,
        edk::array_view<double> 控制点) {
        return easygl::surface(U参数上限, U参数下限, U向控制点数, V参数上限, V参数下限, 控制点);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 112, opengl__glMap2, implement,
    (edk::command_desc{"设置曲面控制点", "glMap2",
        "为Bezier曲面定义控制点。定义了控制点后，才可以画曲面。成功返回有效的控制点数，失败返回0。必须启用“#曲面坐标”才有效，不使用的时候需要关闭。始终保持这样的曲面，直到再次使用本命令改变控制点。\r\n\t本命令使用参数方程来定义曲线上的每个顶点。\r\n\t\tX = f （U ，V）\r\n\t\tY = f （U ，V）\r\n\t\tZ = f （U ，V）\r\n\t其中X、Y、Z分别代表曲线上的点的横向位置、竖向位置和纵向位置，U、V代表参数方程f（）的参数\r\n当参数 U 、V发生变化的时候，X、Y、Z也相应的改变。", 3}),
    edk::arg("U参数上限", "U参数的起始值。"),
    edk::arg("U参数下限", "U参数的终止值。"),
    edk::arg("U向控制点数", "U向控制点的数目,必须为非零整数。负数自动取正。"),
    edk::arg("V参数上限", "V参数的起始值。"),
    edk::arg("V参数下限", "V参数的终止值。"),
    edk::arg("控制点", "用来描述控制点的数组，按照U1V1（X、Y、Z），U2V1（X、Y、Z）...，U1V2（X、Y、Z），U2V2（X、Y、Z）...的顺序排列。"))
