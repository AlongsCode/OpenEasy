#include "../library.hpp"

// 命令 124「填充页面」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_124 {
    bool signature(edk::self<support_types::CDXSurface> self, std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_Fill, dx::entry<124>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 124, edirectx_fn_CDXSurface_Fill, dx_meta_124::signature,
    (edk::command_desc{"填充页面", "Fill",
        "用指定颜色填充整个页面", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("颜色值", "填充颜色值"))
