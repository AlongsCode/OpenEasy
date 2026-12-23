#include "../library.hpp"

// 命令 97「选择显卡驱动」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_97 {
    bool signature(edk::self<support_types::CDXScreen> self, std::int32_t 索引);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_SelectDriver, dx::entry<97>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 97, edirectx_fn_CDXScreen_SelectDriver, dx_meta_97::signature,
    (edk::command_desc{"选择显卡驱动", "SelectDriver",
        "选择机器已经安装的显卡驱动", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("索引", "机器已经安装的显卡索引"))
