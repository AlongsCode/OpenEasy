#include "../library.hpp"

// 命令 171「取页面句柄」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_171 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetSurfacePointer, dx::entry<171>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 171, edirectx_fn_CDXSurface_GetSurfacePointer, dx_meta_171::signature,
    (edk::command_desc{"取页面句柄", "GetSurfacePointer",
        "取得当前页面的句柄", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
