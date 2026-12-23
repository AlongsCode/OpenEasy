#include "../library.hpp"

// 命令 31「矩形剪切」

namespace {
    void implement(
        std::int32_t 左下角横坐标,
        std::int32_t 左下角纵坐标,
        std::int32_t 宽度,
        std::int32_t 高度) {
        glScissor(左下角横坐标, 左下角纵坐标, 宽度, 高度);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 31, opengl__glScissor, implement,
    (edk::command_desc{"矩形剪切", "glScissor",
        "定义一个矩形剪切框。裁剪框内的内容被保留下来，其余被减掉。必须启用“#裁剪测试”才有效，不使用的时候需要关闭。", 3}),
    edk::arg("左下角横坐标", "相对于显示设备的左下角，以像素为单位"),
    edk::arg("左下角纵坐标", "相对于显示设备的左下角，以像素为单位"),
    edk::arg("宽度", "以像素为单位"),
    edk::arg("高度", "以像素为单位"))
