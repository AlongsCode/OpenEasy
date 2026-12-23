#include "../library.hpp"

// 命令 63「设置纹理映射坐标」

namespace {
    void implement(double 横向位置, double 竖向位置) {
        glTexCoord2d(横向位置, 竖向位置);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 63, opengl__glTexCoord, implement,
    (edk::command_desc{"设置纹理映射坐标", "glTexCoord",
        nullptr, 7}),
    edk::arg("横向位置", "纹理图片的左边为0，右边为1，超出[0，1]范围的值，纹理图片将被平移相应的距离。"),
    edk::arg("竖向位置", "纹理图片的底边为0，顶边为1，超出[0，1]范围的值，纹理图片将被平移相应的距离。如果为空，表示定义的是一维纹理的坐标"))
