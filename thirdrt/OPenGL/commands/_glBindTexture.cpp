#include "../library.hpp"

// 命令 59「绑定纹理号」

namespace {
    void implement(std::int32_t 纹理维数, std::int32_t 纹理号) {
        glBindTexture(纹理维数, 纹理号);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 59, opengl__glBindTexture, implement,
    (edk::command_desc{"绑定纹理号", "glBindTexture",
        nullptr, 7}),
    edk::arg("纹理维数", "参数值可以为以下常量：\r\n\t3552、#一维纹理；\r\n\t3553、#二维纹理"),
    edk::arg("纹理号", nullptr))
