#include "../library.hpp"

// 命令 25「设置正面」

namespace {
    void implement(std::int32_t 模式) {
        glFrontFace(模式);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 25, opengl__glFrontFace, implement,
    (edk::command_desc{"设置正面", "glFrontFace",
        "为填充颜色的多边形指定正面的定义方向。当四个手指并拢依次绕着“设置点”命令所定义点的方向握紧时，大拇指所指的方向就是正面的方向。反面即为背面。必须启用“#精选面”才有效。默认为#逆时针。", 3}),
    edk::arg("模式", "参数值可以为以下常量：\r\n\t2304、#顺时针；\r\n\t2305、#逆时针"))
