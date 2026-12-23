#include "../library.hpp"

// 命令 33「通道混合测试」

namespace {
    void implement(std::int32_t 比较函数, float 测试值) {
        glAlphaFunc(比较函数, 测试值);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 33, opengl__glAlphaFunc, implement,
    (edk::command_desc{"通道混合测试", "glAlphaFunc",
        "当比较函数返回真的时候才显示出效果来。只有在红绿蓝混合通道模式下，启用“#通道测试”后才有效。不使用的时候需要关闭。", 4}),
    edk::arg("比较函数", "参数值可以为以下常量：\r\n\t512、#失效，始终为假；\r\n\t513、#小于，如果输入值小于测试值时为真；\r\n\t514、#等于，如果输入值等于测试值时为真；\r\n\t515、#小于等于，如果输入值小于等于测试值时为真；\r\n\t516、#大于，如果输入值大于测试值时为真；\r\n\t517、#不等于，如果输入值不等于测试值时为真；\r\n\t518、#大于等于，如果输入值大于等于测试值时为真；\r\n\t519、#有效，始终为真"),
    edk::arg("测试值", "范围在[0，1]内的数值。否则无效"))
