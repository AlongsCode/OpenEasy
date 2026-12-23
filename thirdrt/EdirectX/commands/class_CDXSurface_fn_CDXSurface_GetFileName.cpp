#include "../library.hpp"

// 命令 174「取文件名」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_174 {
    std::string signature(edk::self<support_types::CDXSurface> self, std::int32_t arg1);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetFileName, dx::entry<174>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 174, edirectx_fn_CDXSurface_GetFileName, dx_meta_174::signature,
    (edk::command_desc{"取文件名", "GetFileName",
        "取文件名", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg(""))
