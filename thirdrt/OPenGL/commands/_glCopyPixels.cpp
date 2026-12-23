#include "../library.hpp"

// 命令 78「复制像素」

namespace {
    bool implement(
        std::int32_t 左下角横向位置,
        std::int32_t 左下角纵向位置,
        std::int32_t 宽度,
        std::int32_t 高度,
        std::int32_t 类型) {
        glCopyPixels(左下角横向位置, 左下角纵向位置, 宽度, 高度, 类型); return easygl::ok();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 78, opengl__glCopyPixels, implement,
    (edk::command_desc{"复制像素", "glCopyPixels",
        "复制一个矩形范围内的内容到现在的光栅位置处。成功返回真，失败返回假", 9}),
    edk::arg("左下角横向位置", "矩形的左下角距离坐标原点的横向素数个数。"),
    edk::arg("左下角纵向位置", "矩形的左下角距离坐标原点的纵向素数个数。"),
    edk::arg("宽度", "以素数为单位，必须大于0。"),
    edk::arg("高度", "以素数为单位，必须大于0。"),
    edk::arg("类型", "参数值可以为以下常量：\r\n\t6144、#颜色类型； \r\n\t6145、#深度类型； \r\n\t6146、#模板类型"))
