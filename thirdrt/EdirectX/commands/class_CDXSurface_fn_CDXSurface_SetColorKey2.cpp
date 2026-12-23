#include "../library.hpp"

// 命令 157「置顶点关键色」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_157 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SetColorKey2, dx::entry<157>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 157, edirectx_fn_CDXSurface_SetColorKey2, dx_meta_157::signature,
    (edk::command_desc{"置顶点关键色", "SetColorKey2",
        "设置页面左上顶点的像素颜色为关键色，关键颜色在画到屏幕上的时候会透明", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
