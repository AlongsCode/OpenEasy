#include "../library.hpp"

// 命令 12「坐标缩放」

namespace {
    void implement(
        double 横向位置缩放,
        double 竖向位置缩放,
        double 纵向位置缩放) {
        glScaled(横向位置缩放, 竖向位置缩放, 纵向位置缩放);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 12, opengl__glScale, implement,
    (edk::command_desc{"坐标缩放", "glScale",
        "缩放当前坐标矩阵。在矩阵复位以前，将影响接下来的坐标操作。", 2}),
    edk::arg("横向位置缩放", "默认情况下水平向右为正数，向左为负数，绝对值大于1表示放大，绝对值小于1表示缩小，如果坐标已经变换，那么在上一次坐标系的基础上继续叠加。", abi::Raw(abi::ArgState::None), 1),
    edk::arg("竖向位置缩放", "默认情况下竖直向上为正数，向下为负数，绝对值大于1表示放大，绝对值小于1表示缩小，如果坐标已经变换，那么在上一次坐标系的基础上继续叠加。", abi::Raw(abi::ArgState::None), 1),
    edk::arg("纵向位置缩放", "默认情况下屏幕前方为正数，后方为负数，绝对值大于1表示放大，绝对值小于1表示缩小，如果坐标已经变换，那么在上一次坐标系的基础上继续叠加。", abi::Raw(abi::ArgState::None), 1))
