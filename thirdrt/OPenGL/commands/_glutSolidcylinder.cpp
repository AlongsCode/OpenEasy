#include "../library.hpp"

// 命令 99「创建实心圆柱体」

namespace {
    void implement(
        double 底圆半径,
        double 高度,
        std::int32_t 经线条数) {
        easygl::shape(99, 底圆半径,高度,0,经线条数,1);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 99, opengl__glutSolidcylinder, implement,
    (edk::command_desc{"创建实心圆柱体", "glutSolidcylinder",
        "创建一个中心在坐标原点的实心圆柱体。", 11}),
    edk::arg("底圆半径", "负数自动被转化为正数，如果等于0，将由1来取代。"),
    edk::arg("高度", "负数自动被转化为正数，如果等于0，将由1来取代。"),
    edk::arg("经线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"))
