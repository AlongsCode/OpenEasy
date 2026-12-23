#include "../library.hpp"

// 命令 125「载入TGA图片」

namespace {
    bool implement(
        std::string_view 位图文件名,
        std::optional<std::int32_t> 背景色,
        edk::byref<std::int32_t> 宽度,
        edk::byref<std::int32_t> 高度) {
        int width=0,height=0; bool loaded=easygl::image(位图文件名,背景色,width,height,true);
        宽度.set(width); 高度.set(height);
        return loaded;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 125, opengl__glTGALoad, implement,
    (edk::command_desc{"载入TGA图片", "glTGALoad",
        "成功载入返回真，失败返回假", 7}),
    edk::arg("位图文件名", "允许使用24位、32位的压缩和非压缩的TGA文件格式"),
    edk::arg("背景色", "位图中指定为背景色的区域，其颜色值的通道部分将被定义为0。如果为空，将被定义为1。可以通过使用“通道混合测试”进行处理。\r\n\t如果希望将背景色部分显示为透明，可以执行：\r\n\t  启用功能 (#通道测试)\r\n\t  通道混合测试 (#大于, 0)\r\n\t  设置纹理映射方式 (#纹理映射模式, #调节处理)"),
    edk::arg("宽度", "保存图片的宽度的变量"),
    edk::arg("高度", "保存图片的高度的变量"))
