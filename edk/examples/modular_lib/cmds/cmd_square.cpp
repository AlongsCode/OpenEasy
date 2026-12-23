// cmds/cmd_square.cpp — 写完直接上传即可，无需改任何中心表！
#include "../common.hpp"

std::int32_t get_square(std::int32_t x) {
    return x * x;
}

EDK_DEFINE_CMD(modlib, /*id=*/0, get_square, "取平方", "返回整数的平方", CAT_MATH,
    edk::arg("数值", "待计算平方的整数"));
