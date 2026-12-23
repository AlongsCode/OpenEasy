#include "../library.hpp"

// 命令 187「FunctionMapper」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_187 {
    void signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_FunctionMapper, dx::entry<187>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 187, edirectx_fn_CDXSurface_FunctionMapper, dx_meta_187::signature,
    (edk::command_desc{"FunctionMapper", "FunctionMapper",
        "", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
