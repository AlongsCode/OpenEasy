#include "../library.hpp"

// 命令 89「创建实心圆环」

namespace {
    void implement(
        double 内圆半径,
        double 外圆半径,
        std::int32_t 边数,
        std::int32_t 环数) {
        easygl::shape(89, 内圆半径,外圆半径,0,边数,环数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 89, opengl__glutSolidTorus, implement,
    (edk::command_desc{"创建实心圆环", "glutSolidTorus",
        "创建一个中心在坐标原点的实心圆环。", 11}),
    edk::arg("内圆半径", "负数自动被转化为正数，如果等于0，将由1来取代。如果内圆半径大于外圆半径,就交换内圆半径和外圆半径的值。如果内圆半径和外圆半径的值相等，外圆半径自动加1。"),
    edk::arg("外圆半径", "负数自动被转化为正数，如果等于0，将由1来取代。如果内圆半径大于外圆半径,就交换内圆半径和外圆半径的值。如果内圆半径和外圆半径的值相等，外圆半径自动加1。"),
    edk::arg("边数", "负数自动被转化为正数，如果小于3，将由3来取代。数值越大越逼真，占用的系统资源也越大。"),
    edk::arg("环数", "负数自动被转化为正数，如果小于3，将由3来取代。数值越大越逼真，占用的系统资源也越大。"))
