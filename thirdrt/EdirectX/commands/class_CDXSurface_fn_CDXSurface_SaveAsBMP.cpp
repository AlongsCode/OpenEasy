#include "../library.hpp"

// 命令 128「保存」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_128 {
    bool signature(edk::self<support_types::CDXSurface> self, std::string_view 文件名);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SaveAsBMP, dx::entry<128>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 128, edirectx_fn_CDXSurface_SaveAsBMP, dx_meta_128::signature,
    (edk::command_desc{"保存", "SaveAsBMP",
        "保存当前页面到一个位图文件", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("文件名"))
