#include "../library.hpp"

// 命令 109「设置曲线点」

namespace {
    void implement(double U参数) {
        glEvalCoord1d(U参数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 109, opengl__glEvalCoord1, implement,
    (edk::command_desc{"设置曲线点", "glEvalCoord1",
        "插入到“开始画”和“停止画”中来设置曲线上的点。先使用“设置曲线控制点”命令生成曲线，然后指定U参数的值，计算出曲线上点的坐标。必须启用“#曲线坐标”才有效，不使用的时候需要关闭。", 3}),
    edk::arg("U参数", "参数值应该介于“设置曲线控制点”命令中的“U参数上限”和“U参数下限”之间。"))
