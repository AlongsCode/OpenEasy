#include "../library.hpp"

// 命令 111「画曲线」

namespace {
    void implement(
        std::int32_t 画出模式,
        std::int32_t 曲线起点,
        std::int32_t 曲线终点) {
        glEvalMesh1(画出模式, 曲线起点, 曲线终点);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 111, opengl__glEvalMesh1, implement,
    (edk::command_desc{"画曲线", "glEvalMesh1",
        "先使用“设置曲线控制点”命令生成曲线，然后才能画出曲线。显示范围在“曲线起点”和“曲线终点”之间。必须启用“#曲线坐标”才有效，不使用的时候需要关闭。如果需要使用法向量，必须启用“#自动法向量”才有效，不使用的时候需要关闭。", 3}),
    edk::arg("画出模式", "参数值可以为以下常量：\r\n\t6912、#点，将画出的多边形显示为点；\r\n\t6913、#线，将画出的多边形显示为线段；\r\n"),
    edk::arg("曲线起点", "参数值应该介于 0 和“设置曲线等分点”命令中的“U向等分数”之间。"),
    edk::arg("曲线终点", "参数值应该介于 0 和“设置曲线等分点”命令中的“U向等分数”之间。"))
