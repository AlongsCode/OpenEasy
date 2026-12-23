#include "../library.hpp"

// 命令 15「设置视口」

namespace {
    void implement(
        std::int32_t 左下角横坐标,
        std::int32_t 左下角竖坐标,
        std::int32_t 宽度,
        std::int32_t 高度) {
        glViewport(左下角横坐标, 左下角竖坐标, 宽度, 高度);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 15, opengl__glViewport, implement,
    (edk::command_desc{"设置视口", "glViewport",
        "设置设备中可以显示的范围。", 2}),
    edk::arg("左下角横坐标", "必须大于0。如果需要全部显示就设为0"),
    edk::arg("左下角竖坐标", "必须大于0。如果需要全部显示就设为0"),
    edk::arg("宽度", "必须大于0。如果需要全部显示就设为组件的完整宽度"),
    edk::arg("高度", "必须大于0。如果需要全部显示就设为组件的完整高度"))
