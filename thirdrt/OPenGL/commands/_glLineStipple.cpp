#include "../library.hpp"

// 命令 28「设置线型」

namespace {
    void implement(std::int32_t 放大倍数, std::int16_t 线型) {
        glLineStipple(放大倍数, 线型);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 28, opengl__glLineStipple, implement,
    (edk::command_desc{"设置线型", "glLineStipple",
        "设置线段的类型。默认使用实线。必须启用“#线型”才有效，不使用的时候需要关闭。", 3}),
    edk::arg("放大倍数", "用来拉伸线型"),
    edk::arg("线型", "按照循序排列的16位二进制数其中每一位代表一个象素，且从低位开始，1表示用当前颜色绘制一个象素，0表示当前不绘制。"))
