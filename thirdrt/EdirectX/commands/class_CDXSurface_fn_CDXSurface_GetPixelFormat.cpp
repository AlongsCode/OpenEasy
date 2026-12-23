#include "../library.hpp"

// 命令 185「取像素格式」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_185 {
    void signature(
        edk::self<support_types::CDXSurface> self,
        edk::byref<std::int32_t> 像素位数,
        edk::byref<std::int32_t> 深度,
        edk::byref<std::int32_t> 开始位置);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetPixelFormat, dx::entry<185>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 185, edirectx_fn_CDXSurface_GetPixelFormat, dx_meta_185::signature,
    (edk::command_desc{"取像素格式", "GetPixelFormat",
        "取页面的像素格式", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("像素位数", "每个像素的位数"),
    edk::arg("深度", "每个信道的精度位数"),
    edk::arg("开始位置", "颜色开始的位置"))
