#include "../library.hpp"

// 命令 6「显示光标」

namespace {
    std::int32_t implement(bool 是否显示) {
        return ShowCursor(是否显示);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 6, opengl__ShowCursor, implement,
    (edk::command_desc{"显示光标", "ShowCursor",
        "指定当前应用程序是否显示光标，也可以用来判断当前的光标是否显示，返回值大于0表示正在显示，返回值小于0表示正在隐藏。", 1}),
    edk::arg("是否显示", "真表示显示，假表示隐藏光标"))
