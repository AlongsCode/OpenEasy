#include "../library.hpp"

// 命令 101「取窗口句柄」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_101 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetWindowHandle, dx::entry<101>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 101, edirectx_fn_CDXScreen_GetWindowHandle, dx_meta_101::signature,
    (edk::command_desc{"取窗口句柄", "GetWindowHandle",
        "取当前窗口的句柄", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
