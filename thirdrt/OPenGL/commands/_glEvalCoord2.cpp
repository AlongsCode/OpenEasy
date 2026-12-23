#include "../library.hpp"

// 命令 113「设置曲面点」

namespace {
    void implement(double U参数, double V参数) {
        glEvalCoord2d(U参数, V参数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 113, opengl__glEvalCoord2, implement,
    (edk::command_desc{"设置曲面点", "glEvalCoord2",
        "插入到“开始画”和“停止画”中来设置曲线上的点。先使用“设置曲面控制点”命令生成曲线，然后指定U参数的值，计算出曲线上点的坐标。必须启用“#曲面坐标”才有效，不使用的时候需要关闭。", 3}),
    edk::arg("U参数", "参数值应该介于“设置曲面控制点”命令中的“U参数上限”和“U参数下限”之间。"),
    edk::arg("V参数", "参数值应该介于“设置曲面控制点”命令中的“V参数上限”和“V参数下限”之间。"))
