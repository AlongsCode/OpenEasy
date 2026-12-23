#include "../library.hpp"

// 命令 43「清除累积缓存」

namespace {
    void implement(
        float 红色位,
        float 绿色位,
        float 蓝色位,
        float 通道位) {
        glClearAccum(红色位, 绿色位, 蓝色位, 通道位);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 43, opengl__glClearAccum, implement,
    (edk::command_desc{"清除累积缓存", "glClearAccum",
        "设置累积缓存的默认值。不执行本命令前参数全部为0。", 5}),
    edk::arg("红色位", "范围在[-1，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("绿色位", "范围在[-1，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("蓝色位", "范围在[-1，1]内的数值。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("通道位", "范围在[-1，1]内的数值。", abi::Raw(abi::ArgState::None), 0))
