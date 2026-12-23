#include "../library.hpp"

// 命令 70「生成列表号」

namespace {
    std::int32_t implement(std::int32_t 列表长度) {
        return glGenLists(列表长度);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 70, opengl__glGenLists, implement,
    (edk::command_desc{"生成列表号", "glGenLists",
        "按次序自动生成一串连续的空列表号。返回其中的第一个列表号。失败返回-1", 8}),
    edk::arg("列表长度", "必须是大于0的整数"))
