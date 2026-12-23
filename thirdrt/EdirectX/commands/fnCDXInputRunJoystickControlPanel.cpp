#include "../library.hpp"

// 命令 34「控制器控制面板」

#ifndef __E_STATIC_LIB
namespace dx_meta_34 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "父窗口句柄",
        .m_szExplain = "父窗口的句柄",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "控制器控制面板",
    .m_szEgName = "RunJoystickControlPanel",
    .m_szExplain = "控制器控制面板。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 34, edirectx_fnCDXInputRunJoystickControlPanel, dx::entry<34>, dx_meta_34::command)
