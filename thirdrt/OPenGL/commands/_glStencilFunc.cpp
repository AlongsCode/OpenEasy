#include "../library.hpp"

// 命令 36「模板测试」

namespace {
    void implement(
        std::int32_t 测试方式,
        std::int32_t 测试位,
        std::int32_t 测试值) {
        glStencilFunc(测试方式, 测试位, 测试值);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 36, opengl__glStencilFunc, implement,
    (edk::command_desc{"模板测试", "glStencilFunc",
        "为模板运算设定影响范围。必须启用“#模板测试”，才能执行测试。不使用的时候需要关闭。", 4}),
    edk::arg("测试方式", "参数值可以为以下常量：\r\n\t512、#失效，始终为假；\r\n\t513、#小于，如果测试值的测试位小于输入值的测试位时为真；\r\n\t514、#等于，如果测试值的测试位等于输入值的测试位时为真；\r\n\t515、#小于等于，如果测试值的测试位小于等于输入值的测试位时为真；\r\n\t516、#大于，如果测试值的测试位大于输入值的测试位时为真；\r\n\t517、#不等于，如果测试值的测试位不等于输入值的测试位时为真；\r\n\t518、#大于等于，如果测试值的测试位大于等于输入值的测试位时为真；\r\n\t519、#有效，始终为真"),
    edk::arg("测试位", "需要测试模板的位"),
    edk::arg("测试值", nullptr))
