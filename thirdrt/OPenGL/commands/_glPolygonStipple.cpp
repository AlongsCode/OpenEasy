#include "../library.hpp"

// 命令 29「设置图案填充」

namespace {
    void implement(edk::array_view<std::uint8_t> 图案) {
        auto items = easygl::values(图案, 128);
        if (!items.empty()) glPolygonStipple(items.data());
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 29, opengl__glPolygonStipple, implement,
    (edk::command_desc{"设置图案填充", "glPolygonStipple",
        "设置多边形的填充方式。必须启用“#图案填充”才有效，不使用的时候需要关闭。", 3}),
    edk::arg("图案", "一个拥有128个成员的数组，其中每个字节代表八个位，每一位代表一个象素，最后呈现出一个32×32位的图案。且从低位开始。1表示用当前颜色绘制一个象素，0表示当前不绘制。多余部分无效。"))
