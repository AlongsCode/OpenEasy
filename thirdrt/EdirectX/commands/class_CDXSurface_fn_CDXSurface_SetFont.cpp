#include "../library.hpp"

// 命令 161「设置字体」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_161 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SetFont, dx::entry<161>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 161, edirectx_fn_CDXSurface_SetFont, dx_meta_161::signature,
    (edk::command_desc{"设置字体", "SetFont",
        "设置已经被选入设备环境中的字体", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
