#include "../library.hpp"

// 命令 27「设置多边形模式」

namespace {
    void implement(std::int32_t 应用面, std::int32_t 模式) {
        glPolygonMode(应用面, 模式);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 27, opengl__glPolygonMode, implement,
    (edk::command_desc{"设置多边形模式", "glPolygonMode",
        "当绘出图形为封闭的多边形时才起作用。默认设置正面和背面都为面。", 3}),
    edk::arg("应用面", "参数值可以为以下常量：\r\n\t1028、#正面；\r\n\t1029、#背面；\r\n\t1032、#正面和背面"),
    edk::arg("模式", "参数值可以为以下常量：\r\n\t6912、#点，将画出的多边形显示为点；\r\n\t6913、#线，将画出的多边形显示为线段；\r\n\t6914、#面，将画出的多边形显示为填充颜色的多边形"))
