#include "../library.hpp"

// 命令 105「取下一页面代码」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_105 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetNextId, dx::entry<105>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 105, edirectx_fn_CDXScreen_GetNextId, dx_meta_105::signature,
    (edk::command_desc{"取下一页面代码", "GetNextId",
        "取下一个页面的代码", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
