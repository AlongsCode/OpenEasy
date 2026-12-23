#include "../library.hpp"

// 命令 58「设置明暗模式」

namespace {
    void implement(std::int32_t 模式) {
        glShadeModel(模式);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 58, opengl__glShadeModel, implement,
    (edk::command_desc{"设置明暗模式", "glShadeModel",
        "设置明暗的表示方法。对点图元无效。", 6}),
    edk::arg("模式", "参数值可以为以下常量：\r\n\t7424、#平坦，明暗的过度为跳跃地变化；\r\n\t7425、#光滑，明暗的过度为连续地变化"))
