#include "../library.hpp"

// 命令 87「测试视频模式」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_87 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 宽度,
        std::int32_t 高度,
        std::int32_t 色深);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_CheckIfVideoModeExists, dx::entry<87>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 87, edirectx_fn_CDXScreen_CheckIfVideoModeExists, dx_meta_87::signature,
    (edk::command_desc{"测试视频模式", "CheckIfVideoModeExists",
        "测试当前显卡是否支持该显示模式", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("宽度", "测试视频模式是否支持的宽度值"),
    edk::arg("高度", "测试视频模式是否支持的高度值"),
    edk::arg("色深", "测试视频模式是否支持的色深值"))
