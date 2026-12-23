#include "../library.hpp"

// 命令 158「取关键色」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_158 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetColorKey, dx::entry<158>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 158, edirectx_fn_CDXSurface_GetColorKey, dx_meta_158::signature,
    (edk::command_desc{"取关键色", "GetColorKey",
        "取当前页面的关键色", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
