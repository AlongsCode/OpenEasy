#include "../library.hpp"

// 命令 116「是否存在纹理号」

namespace {
    bool implement(std::int32_t 纹理) {
        return glIsTexture(纹理);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(OPenGL, 116, opengl__glIsTexture, implement,
    (edk::command_desc{"是否存在纹理号", "glIsTexture",
        "如果该纹理号已经存在就返回真，否则返回假。", 7}),
    edk::arg("纹理", "需要进行判断的纹理号。"))
