#include "../library.hpp"

// 命令 48「设置颜色」

namespace {
    void implement(
        double 红色位,
        double 绿色位,
        double 蓝色位,
        double 通道位) {
        glColor4d(红色位, 绿色位, 蓝色位, 通道位);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 48, opengl__glColor, implement,
    (edk::command_desc{"设置颜色", "glColor",
        "设置接下来的图元的颜色。能在“开始画”和“停止画”之间执行本语句。只有在红绿蓝混合通道模式下有效。", 5}),
    edk::arg("红色位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("绿色位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("蓝色位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("通道位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 1))
