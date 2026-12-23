#include "../library.hpp"

// 命令 79「设置像素存储字节数」

namespace {
    void implement(std::int32_t 存储的字节数) {
        glPixelStorei(GL_UNPACK_ALIGNMENT,存储的字节数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 79, opengl__glPixelStore, implement,
    (edk::command_desc{"设置像素存储字节数", "glPixelStore",
        "设置位图像素数据在计算机内存中存储的方式", 9}),
    edk::arg("存储的字节数", "只能是1、2、4或8，其他数值无效。"))
