// cmds/cmd_sum.cpp：跳过 id=3 模拟命令废弃，由 id=3 墓碑占位以保持 id=4 槽位不变
#include "../common.hpp"

double sum_all(edk::variadic<double> nums) {
    double total = 0.0;
    for (std::size_t i = 0; i < nums.size(); ++i)
        total += nums[i];
    return total;
}

EDK_DEFINE_CMD(modlib, /*id=*/4, sum_all, "求总和", "对任意个小数求和", CAT_MATH,
    edk::arg("数值", "待累加的小数"));
