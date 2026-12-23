#include "../library.hpp"

// 命令 188「置捕获文件名」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_188 {
    void signature(edk::self<support_types::CDXSurface> self, std::int32_t arg1);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SetCaptureFileName, dx::entry<188>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 188, edirectx_fn_CDXSurface_SetCaptureFileName, dx_meta_188::signature,
    (edk::command_desc{"置捕获文件名", "SetCaptureFileName",
        "设置捕获文件名称", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg(""))
