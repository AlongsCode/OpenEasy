#include "../library.hpp"

// 命令 57「设置法向量」

namespace {
    void implement(
        double 横向量,
        double 竖向量,
        double 纵向量) {
        glNormal3d(横向量, 竖向量, 纵向量);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 57, opengl__glNormal, implement,
    (edk::command_desc{"设置法向量", "glNormal",
        "指定下一顶点的法向量。能在“开始画”和“停止画”之间执行本语句。启用“#单位法向量”后，法向量的长度就会变成1。", 6}),
    edk::arg("横向量", nullptr),
    edk::arg("竖向量", nullptr),
    edk::arg("纵向量", nullptr))
