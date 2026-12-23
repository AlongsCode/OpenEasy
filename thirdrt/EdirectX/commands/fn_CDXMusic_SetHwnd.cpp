#include "../library.hpp"

// 命令 195「置窗口句柄」

#ifndef __E_STATIC_LIB
namespace dx_meta_195 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "窗口句柄",
        .m_szExplain = "要播放MIDI文件的窗口句柄。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置窗口句柄",
    .m_szEgName = "SetHwnd",
    .m_szExplain = "设置要播放MIDI音乐的窗口。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 195, edirectx_fn_CDXMusic_SetHwnd, dx::entry<195>, dx_meta_195::command)
