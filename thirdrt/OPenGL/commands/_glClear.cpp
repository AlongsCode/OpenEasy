#include "../library.hpp"

// 命令 42「清除缓存」

namespace {
    void implement(std::int32_t 缓存) {
        glClear(缓存);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 42, opengl__glClear, implement,
    (edk::command_desc{"清除缓存", "glClear",
        "指定清除的一项或几项缓存。", 5}),
    edk::arg("缓存", "可以使用下列参数值的位或后的数值。参数值可以为以下常量：\r\n\t256、#深度缓存位，将深度缓存恢复到默认值；\r\n\t512、#累积缓存位，将累积缓存恢复到默认值；\r\n\t1024、#模板缓存位，将模板缓存恢复到默认值；\r\n\t16384、#颜色缓存位，将颜色缓存恢复到默认值"))
