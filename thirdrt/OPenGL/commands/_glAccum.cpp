#include "../library.hpp"

// 命令 41「操作累积缓存」

namespace {
    void implement(std::int32_t 操作方式, float 操作值) {
        glAccum(操作方式, 操作值);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 41, opengl__glAccum, implement,
    (edk::command_desc{"操作累积缓存", "glAccum",
        "对裁剪区域里的缓存颜色进行累积缓存操作。", 5}),
    edk::arg("操作方式", "参数值可以为以下常量：\r\n\t256、#获取缓存，获取红绿蓝以及混合通道的数据，并加入到累积缓存里；\r\n\t257、#载入缓存，获取红绿蓝以及混合通道的数据，并加入到累积缓存里，但是不包括缓存现有的数据；\r\n\t258、#返回缓存，将累积缓存里的数据返回到颜色缓存中去；\r\n\t259、#缩放缓存，按照操作值来缩放累积缓存里的数据；\r\n\t260、#加入缓存，增加累积缓存里每个红绿蓝以及混合通道的数据"),
    edk::arg("操作值", "范围在[-1，1]内的数值。"))
