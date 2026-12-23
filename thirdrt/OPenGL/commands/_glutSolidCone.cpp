#include "../library.hpp"

// 命令 87「创建实心圆锥体」

namespace {
    void implement(
        double 底面半径,
        double 圆锥体高度,
        std::int32_t 经线条数,
        std::int32_t 纬线条数) {
        easygl::shape(87, 底面半径,圆锥体高度,0,经线条数,纬线条数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 87, opengl__glutSolidCone, implement,
    (edk::command_desc{"创建实心圆锥体", "glutSolidCone",
        "创建一个中心在坐标原点的实心圆锥体。", 11}),
    edk::arg("底面半径", "负数自动被转化为正数，如果等于0，将由1来取代。"),
    edk::arg("圆锥体高度", "负数自动被转化为正数，如果等于0，将由1来取代。"),
    edk::arg("经线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"),
    edk::arg("纬线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"))
