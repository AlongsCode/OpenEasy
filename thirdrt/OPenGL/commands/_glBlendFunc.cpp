#include "../library.hpp"

// 命令 34「混合测试」

namespace {
    void implement(std::int32_t 源值, std::int32_t 目标值) {
        glBlendFunc(源值, 目标值);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 34, opengl__glBlendFunc, implement,
    (edk::command_desc{"混合测试", "glBlendFunc",
        "为混合运算设定运算方法。必须启用“#混合测试”才有效。不使用的时候需要关闭。", 4}),
    edk::arg("源值", "参数值可以为以下常量：\r\n\t0、0；\r\n\t1、1；\r\n\t770、#源值通道比例；\r\n\t771、#源值通道比例反；\r\n\t774、#目标值颜色比例；\r\n\t775、#目标值颜色比例反；\r\n\t776、#源值饱和通道"),
    edk::arg("目标值", "参数值可以为以下常量：\r\n\t0、0； \r\n\t1、1； \r\n\t768、#源值颜色比例；\r\n\t769、#源值颜色比例反；\r\n\t770、#源值通道比例；\r\n\t771、#源值通道比例反；\r\n\t772、#目标值通道比例；\r\n\t773、#目标值通道比例反"))
