#include "../library.hpp"

// 命令 190「取页面代码」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_190 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetSurfaceId, dx::entry<190>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 190, edirectx_fn_CDXSurface_GetSurfaceId, dx_meta_190::signature,
    (edk::command_desc{"取页面代码", "GetSurfaceId",
        "取得当前的页面代码", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
