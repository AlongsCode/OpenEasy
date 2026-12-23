#include "../library.hpp"

// 命令 186「重装入位图」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_186 {
    bool signature(edk::self<support_types::CDXSurface> self, std::string_view 文件名称);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_ReLoadBitmap, dx::entry<186>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 186, edirectx_fn_CDXSurface_ReLoadBitmap, dx_meta_186::signature,
    (edk::command_desc{"重装入位图", "ReLoadBitmap",
        "重新装入位图", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("文件名称", "位图的文件名称"))
