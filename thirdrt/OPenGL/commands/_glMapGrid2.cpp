#include "../library.hpp"

// 命令 114「设置曲面等分网格」

namespace {
    void implement(
        std::int32_t U向等分数,
        double U向等分上限,
        double U向等分下限,
        std::int32_t V向等分数,
        double V向等分上限,
        double V向等分下限) {
        glMapGrid2d(U向等分数, U向等分上限, U向等分下限, V向等分数, V向等分上限, V向等分下限);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 114, opengl__glMapGrid2, implement,
    (edk::command_desc{"设置曲面等分网格", "glMapGrid2",
        "先使用“设置曲面控制点”命令生成曲面，然后设置曲面的等分网格，让曲面光滑的过度。\r\n\t最终得到的每两个相邻U参数的间隔为：（U向等分下限 - U向等分上限）/ U向等分数。\r\n\t最终得到的每两个相邻V参数的间隔为：（V向等分下限 - V向等分上限）/ V向等分数。", 3}),
    edk::arg("U向等分数", "等分数目越多，曲线越光滑，占用的系统资源也越大。"),
    edk::arg("U向等分上限", "U参数的起始值。"),
    edk::arg("U向等分下限", "U参数的终止值。"),
    edk::arg("V向等分数", "等分数目越多，曲线越光滑，占用的系统资源也越大。"),
    edk::arg("V向等分上限", "V参数的起始值。"),
    edk::arg("V向等分下限", "V参数的终止值。"))
