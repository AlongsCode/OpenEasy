#include "../library.hpp"

// 命令 19「乘入矩阵」

namespace {
    void implement(edk::array_view<double> 指定矩阵) {
        auto items = easygl::values(指定矩阵, 16);
        if (!items.empty()) glMultMatrixd(items.data());
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 19, opengl__glMultMatrix, implement,
    (edk::command_desc{"乘入矩阵", "glMultMatrix",
        "把当前坐标模式再乘以指定的矩阵使它变换成目标的矩阵。", 2}),
    edk::arg("指定矩阵", "矩阵为一个拥有16个成员的数组，多余部分无效。"))
