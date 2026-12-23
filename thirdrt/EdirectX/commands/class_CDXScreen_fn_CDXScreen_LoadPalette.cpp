#include "../library.hpp"

// 命令 66「载入调色板」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_66 {
    bool signature(edk::self<support_types::CDXScreen> self, std::string_view 文件名);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_LoadPalette, dx::entry<66>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 66, edirectx_fn_CDXScreen_LoadPalette, dx_meta_66::signature,
    (edk::command_desc{"载入调色板", "LoadPalette",
        "从一个位图文件中载入调色板。成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("文件名", "位图的全路径文件名称"))
