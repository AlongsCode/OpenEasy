#include "../library.hpp"

// 命令 184「GetSIMDInstrctionSet」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_184 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetSIMDInstrctionSet, dx::entry<184>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 184, edirectx_fn_CDXSurface_GetSIMDInstrctionSet, dx_meta_184::signature,
    (edk::command_desc{"GetSIMDInstrctionSet", "GetSIMDInstrctionSet",
        "", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
