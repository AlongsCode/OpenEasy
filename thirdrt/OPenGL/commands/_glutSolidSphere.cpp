#include "../library.hpp"

// 命令 83「创建实心球」

namespace {
    void implement(
        double 半径,
        std::int32_t 经线条数,
        std::int32_t 纬线条数) {
        easygl::shape(83, 半径,0,0,经线条数,纬线条数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 83, opengl__glutSolidSphere, implement,
    (edk::command_desc{"创建实心球", "glutSolidSphere",
        "创建一个圆心在坐标原点的实心球。", 11}),
    edk::arg("半径", "负数自动被转化为正数，如果等于0，将由1来取代。"),
    edk::arg("经线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"),
    edk::arg("纬线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"))
