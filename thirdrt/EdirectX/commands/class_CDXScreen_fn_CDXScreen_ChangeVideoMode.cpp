#include "../library.hpp"

// 命令 92「改变显示模式」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_92 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 宽度,
        std::int32_t 高度,
        std::int32_t 色深,
        bool 标志);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_ChangeVideoMode, dx::entry<92>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 92, edirectx_fn_CDXScreen_ChangeVideoMode, dx_meta_92::signature,
    (edk::command_desc{"改变显示模式", "ChangeVideoMode",
        "改变当前的显示模式为参数指定的值", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("宽度", "新的显示模式的宽度"),
    edk::arg("高度", "新的显示模式的高度"),
    edk::arg("色深", "新的显示模式的色深"),
    edk::arg("标志", "是否允许老的VGA显示模式的分辨率"))
