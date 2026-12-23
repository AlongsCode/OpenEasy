#include "../library.hpp"

// 命令 9「选择矩阵模式」

namespace {
    void implement(std::int32_t 矩阵模式) {
        glMatrixMode(矩阵模式);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 9, opengl__glMatrixMode, implement,
    (edk::command_desc{"选择矩阵模式", "glMatrixMode",
        "选择接下来将要进行操作的坐标矩阵。", 2}),
    edk::arg("矩阵模式", "参数值可以为以下常量：\r\n\t5888、#观察矩阵，用来建模的坐标矩阵；\r\n\t5889、#投影矩阵，用来进行投影变换的坐标矩阵；\r\n\t5890、#纹理矩阵，用来改变纹理坐标的坐标矩阵。"))
