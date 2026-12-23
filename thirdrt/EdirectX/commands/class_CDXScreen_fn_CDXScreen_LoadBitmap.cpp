#include "../library.hpp"

// 命令 65「载入位图」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_65 {
    bool signature(edk::self<support_types::CDXScreen> self, std::string_view 文件名);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_LoadBitmap, dx::entry<65>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 65, edirectx_fn_CDXScreen_LoadBitmap, dx_meta_65::signature,
    (edk::command_desc{"载入位图", "LoadBitmap",
        "将位图载入后台缓冲区。成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("文件名", "位图的全路径文件名称"))
