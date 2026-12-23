#include "../library.hpp"

// 命令 79「取宽度」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_79 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetWidth, dx::entry<79>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 79, edirectx_fn_CDXScreen_GetWidth, dx_meta_79::signature,
    (edk::command_desc{"取宽度", "GetWidth",
        "取当前屏幕的宽度值，单位为像素", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
