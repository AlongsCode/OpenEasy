#include "../library.hpp"

// 命令 189「取捕获文件名」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_189 {
    std::string signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetCaptureFileName, dx::entry<189>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 189, edirectx_fn_CDXSurface_GetCaptureFileName, dx_meta_189::signature,
    (edk::command_desc{"取捕获文件名", "GetCaptureFileName",
        "取得捕获文件名称", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
