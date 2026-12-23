#include "../library.hpp"

// 命令 24「画矩形」

namespace {
    void implement(
        double 左上角横坐标,
        double 左上角纵坐标,
        double 右下角横坐标,
        double 右下角纵坐标) {
        glRectd(左上角横坐标, 左上角纵坐标, 右下角横坐标, 右下角纵坐标);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 24, opengl__glRect, implement,
    (edk::command_desc{"画矩形", "glRect",
        "在当前坐标原点指定的深度，使用先前选定的颜色画出一个填充颜色的矩形。", 3}),
    edk::arg("左上角横坐标", nullptr),
    edk::arg("左上角纵坐标", nullptr),
    edk::arg("右下角横坐标", nullptr),
    edk::arg("右下角纵坐标", nullptr))
