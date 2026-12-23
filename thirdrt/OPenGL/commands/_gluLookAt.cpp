#include "../library.hpp"

// 命令 102「设置观察坐标」

namespace {
    void implement(
        double 眼睛横坐标,
        double 眼睛竖坐标,
        double 眼睛纵坐标,
        double 中心横坐标,
        double 中心竖坐标,
        double 中心纵坐标,
        double 正上方横坐标,
        double 正上方竖坐标,
        double 正上方纵坐标) {
        gluLookAt(眼睛横坐标, 眼睛竖坐标, 眼睛纵坐标, 中心横坐标, 中心竖坐标, 中心纵坐标, 正上方横坐标, 正上方竖坐标, 正上方纵坐标);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 102, opengl__gluLookAt, implement,
    (edk::command_desc{"设置观察坐标", "gluLookAt",
        "新的视图空间以坐标中心位置为坐标原点，坐标中心位置到眼睛的矢量为纵向坐标轴的正方向，以正上方矢量为竖向坐标轴的正方向。", 2}),
    edk::arg("眼睛横坐标", nullptr),
    edk::arg("眼睛竖坐标", nullptr),
    edk::arg("眼睛纵坐标", nullptr),
    edk::arg("中心横坐标", nullptr),
    edk::arg("中心竖坐标", nullptr),
    edk::arg("中心纵坐标", nullptr),
    edk::arg("正上方横坐标", nullptr),
    edk::arg("正上方竖坐标", nullptr),
    edk::arg("正上方纵坐标", nullptr))
