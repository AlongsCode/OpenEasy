#include "../library.hpp"

// 命令 104「创建实心圆台」

namespace {
    void implement(
        double 下底圆半径,
        double 上底圆半径,
        double 高度,
        std::int32_t 经线条数,
        std::int32_t 纬线条数) {
        easygl::shape(104, 下底圆半径, 上底圆半径, 高度, 经线条数, 纬线条数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 104, opengl__glutSolidtaper, implement,
    (edk::command_desc{"创建实心圆台", "glutSolidtaper",
        "创建一个中心在坐标原点的实心圆台。", 11}),
    edk::arg("下底圆半径", "负数自动被转化为正数，如果上下底圆半径都等于0，就无法显示。"),
    edk::arg("上底圆半径", "负数自动被转化为正数，如果上下底圆半径都等于0，就无法显示。"),
    edk::arg("高度", "负数自动被转化为正数，如果等于0，表示压成平面。"),
    edk::arg("经线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"),
    edk::arg("纬线条数", "负数自动被转化为正数，如果等于0，将由1来取代。数值越大越逼真，占用的系统资源也越大。"))
