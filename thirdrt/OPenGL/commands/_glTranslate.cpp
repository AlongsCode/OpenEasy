#include "../library.hpp"

// 命令 10「坐标平移」

namespace {
    void implement(
        double 横向位置,
        double 竖向位置,
        double 纵向位置) {
        glTranslated(横向位置, 竖向位置, 纵向位置);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 10, opengl__glTranslate, implement,
    (edk::command_desc{"坐标平移", "glTranslate",
        "平移当前坐标矩阵。在矩阵复位以前，将影响接下来的坐标操作。", 2}),
    edk::arg("横向位置", "默认情况下水平向右为正数，向左为负数，如果坐标已经变换，那么在上一次坐标系的基础上继续叠加。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("竖向位置", "默认情况下竖直向上为正数，向下为负数，如果坐标已经变换，那么在上一次坐标系的基础上继续叠加。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("纵向位置", "默认情况下屏幕前方为正数，后方为负数，如果坐标已经变换，那么在上一次坐标系的基础上继续叠加。", abi::Raw(abi::ArgState::None), 0))
