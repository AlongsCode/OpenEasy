#include "../library.hpp"

// 命令 191「关联句柄」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_191 {
    bool signature(edk::self<support_types::CDXSurface> self, std::int32_t 页面句柄);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_Attach, dx::entry<191>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 191, edirectx_fn_CDXSurface_Attach, dx_meta_191::signature,
    (edk::command_desc{"关联句柄", "Attach",
        "释放当前页面，将当前页面关联到一个页面句柄，使当前页面具有关联句柄页面的所有属性值", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("页面句柄"))
