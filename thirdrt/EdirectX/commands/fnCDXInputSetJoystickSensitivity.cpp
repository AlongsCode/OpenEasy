#include "../library.hpp"

// 命令 21「置控制器灵敏度」

#ifndef __E_STATIC_LIB
namespace dx_meta_21 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "灵敏度",
        .m_szExplain = "控制器的灵敏度。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置控制器灵敏度",
    .m_szEgName = "SetJoystickSensitivity",
    .m_szExplain = "设置控制器灵敏度。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 21, edirectx_fnCDXInputSetJoystickSensitivity, dx::entry<21>, dx_meta_21::command)
