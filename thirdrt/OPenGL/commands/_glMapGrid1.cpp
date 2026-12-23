#include "../library.hpp"

// 命令 110「设置曲线等分点」

namespace {
    void implement(
        std::int32_t U向等分数,
        double U向等分上限,
        double U向等分下限) {
        glMapGrid1d(U向等分数, U向等分上限, U向等分下限);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 110, opengl__glMapGrid1, implement,
    (edk::command_desc{"设置曲线等分点", "glMapGrid1",
        "先使用“设置曲线控制点”命令生成曲线，然后设置曲线的等分点数，让曲线光滑的过度。\r\n\t最终得到的每两个相邻U参数的间隔为：（U向等分下限 - U向等分上限）/ U向等分数。", 3}),
    edk::arg("U向等分数", "等分数目越多，曲线越光滑，占用的系统资源也越大。"),
    edk::arg("U向等分上限", "U参数的起始值。"),
    edk::arg("U向等分下限", "U参数的终止值。"))
