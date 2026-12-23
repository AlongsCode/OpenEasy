#include "../library.hpp"

// 命令 169「取高度」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_169 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetHeight, dx::entry<169>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 169, edirectx_fn_CDXSurface_GetHeight, dx_meta_169::signature,
    (edk::command_desc{"取高度", "GetHeight",
        "取页面高度", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
