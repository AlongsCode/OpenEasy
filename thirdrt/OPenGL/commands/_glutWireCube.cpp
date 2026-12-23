#include "../library.hpp"

// 命令 86「创建空心正方体」

namespace {
    void implement(double 棱长) {
        easygl::shape(86, 棱长);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 86, opengl__glutWireCube, implement,
    (edk::command_desc{"创建空心正方体", "glutWireCube",
        "创建一个中心在坐标原点的空心正方体。", 11}),
    edk::arg("棱长", "负数自动被转化为正数，如果等于0，将由1来取代。"))
