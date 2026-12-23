#include "../library.hpp"

// 命令 44「清除颜色缓存」

namespace {
    void implement(
        float 红色位,
        float 绿色位,
        float 蓝色位,
        float 通道位) {
        glClearColor(红色位, 绿色位, 蓝色位, 通道位);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 44, opengl__glClearColor, implement,
    (edk::command_desc{"清除颜色缓存", "glClearColor",
        "设置颜色缓存的默认值。不执行本命令前参数全部为0。", 5}),
    edk::arg("红色位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("绿色位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("蓝色位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("通道位", "范围在[0，1]内的数值。", abi::Raw(abi::ArgState::None), 0))
