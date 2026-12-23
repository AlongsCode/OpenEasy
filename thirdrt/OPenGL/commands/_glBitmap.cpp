#include "../library.hpp"

// 命令 77「画出位图」

namespace {
    void implement(
        std::int32_t 宽度,
        std::int32_t 高度,
        float 原点横坐标,
        float 原点竖坐标,
        float 横向平移,
        float 纵向平移,
        edk::bytes_view 位图数据) {
        easygl::bitmap(宽度, 高度, 原点横坐标, 原点竖坐标, 横向平移, 纵向平移, 位图数据);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 77, opengl__glBitmap, implement,
    (edk::command_desc{"画出位图", "glBitmap",
        "必须先使用“设置像素存储字节数”。坐标的原点只与“设置光栅位置”有关与坐标变换命令无关。", 9}),
    edk::arg("宽度", "“位图数据”中将要显示的宽度，必须大于0。"),
    edk::arg("高度", "“位图数据”中将要显示的高度，必须大于0。"),
    edk::arg("原点横坐标", "坐标原点与位图左下角的横向素数距离，正数时在原点左边，反之在右边。"),
    edk::arg("原点竖坐标", "坐标原点与位图左下角的竖向素数距离，正数时在原点下边，反之在上边。"),
    edk::arg("横向平移", "本次画出结束后，坐标原点向右移动的像素距离，负数为反方向。只会影响下一次“画出位图”时的画出位置，与本次画出无关。"),
    edk::arg("纵向平移", "本次画出结束后，坐标原点向上移动的像素距离，负数为反方向。只会影响下一次“画出位图”时的画出位置，与本次画出无关。"),
    edk::arg("位图数据", nullptr))
