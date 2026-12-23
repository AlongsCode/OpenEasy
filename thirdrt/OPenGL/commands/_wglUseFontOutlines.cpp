#include "../library.hpp"

// 命令 82「创建文字轮廓」

namespace {
    bool implement(
        std::int32_t 设备句柄,
        std::int32_t 欲使用其外形的首个字符的代码,
        std::int32_t 字符数,
        std::int32_t 基列表号,
        float 轮廓偏移量,
        float 拉伸厚度,
        bool 实心) {
        return easygl::outline(设备句柄, 欲使用其外形的首个字符的代码, 字符数, 基列表号, 轮廓偏移量, 拉伸厚度, 实心);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 82, opengl__wglUseFontOutlines, implement,
    (edk::command_desc{"创建文字轮廓", "wglUseFontOutlines",
        "创建三维的文字外形轮廓。如果成功返回真，否则返回假。", 10}),
    edk::arg("设备句柄", nullptr),
    edk::arg("欲使用其外形的首个字符的代码", nullptr),
    edk::arg("字符数", "必须是大于0。如果为1就显示首个字符，2就显示首个字符后面的一个字符。中文为双字节一个字符，不能大于1"),
    edk::arg("基列表号", nullptr),
    edk::arg("轮廓偏移量", "数值越小越逼真，0的时候最好。"),
    edk::arg("拉伸厚度", "沿着Z轴方向拉伸的距离。"),
    edk::arg("实心", "真表示使用实心字体，否则生成空心轮廓。", abi::Raw(abi::ArgState::None), 1))
