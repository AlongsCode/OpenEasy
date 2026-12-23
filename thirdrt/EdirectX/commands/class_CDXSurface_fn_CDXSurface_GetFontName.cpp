#include "../library.hpp"

// 命令 177「取字体名称」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_177 {
    std::string signature(edk::self<support_types::CDXSurface> self, std::int32_t arg1);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetFontName, dx::entry<177>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 177, edirectx_fn_CDXSurface_GetFontName, dx_meta_177::signature,
    (edk::command_desc{"取字体名称", "GetFontName",
        "取字体名称", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg(""))
