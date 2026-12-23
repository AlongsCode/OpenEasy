// cmds/cmd_area.cpp
#include "../common.hpp"

double calc_area(double width, std::optional<double> height) {
    return width * height.value_or(1.0);
}

EDK_DEFINE_CMD(modlib, /*id=*/1, calc_area, "计算面积", "计算矩形面积", CAT_MATH,
    edk::arg("宽度", "矩形宽度"),
    edk::arg("高度", "矩形高度，省略默认 1.0"));
