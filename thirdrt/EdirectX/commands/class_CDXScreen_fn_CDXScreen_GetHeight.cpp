#include "../library.hpp"

// 命令 80「取高度」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_80 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetHeight, dx::entry<80>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 80, edirectx_fn_CDXScreen_GetHeight, dx_meta_80::signature,
    (edk::command_desc{"取高度", "GetHeight",
        "取当前屏幕的高度值，单位为像素", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
