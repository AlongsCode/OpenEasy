#include "../library.hpp"

// 命令 67「填充」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_67 {
    bool signature(edk::self<support_types::CDXScreen> self, std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_Fill, dx::entry<67>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 67, edirectx_fn_CDXScreen_Fill, dx_meta_67::signature,
    (edk::command_desc{"填充", "Fill",
        "用特定的颜色填充后台缓冲区。成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("颜色值", "填充的颜色值"))
