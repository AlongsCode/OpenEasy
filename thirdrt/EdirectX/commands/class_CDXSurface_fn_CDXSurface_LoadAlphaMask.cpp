#include "../library.hpp"

// 命令 131「LoadAlphaMask」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_131 {
    bool signature(edk::self<support_types::CDXSurface> self, std::int32_t arg1);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_LoadAlphaMask, dx::entry<131>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 131, edirectx_fn_CDXSurface_LoadAlphaMask, dx_meta_131::signature,
    (edk::command_desc{"LoadAlphaMask", "LoadAlphaMask",
        "", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg(""))
