#include "../library.hpp"

// 命令 81「取色深」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_81 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetBPP, dx::entry<81>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 81, edirectx_fn_CDXScreen_GetBPP, dx_meta_81::signature,
    (edk::command_desc{"取色深", "GetBPP",
        "取当前的颜色深度值", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
