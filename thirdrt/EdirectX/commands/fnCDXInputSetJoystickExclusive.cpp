#include "../library.hpp"

// 命令 43「置控制器独占」

#ifndef __E_STATIC_LIB
namespace dx_meta_43 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否独占",
        .m_szExplain = "是否独占",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置控制器独占",
    .m_szEgName = "SetJoystickExclusive",
    .m_szExplain = "设置控制器是否为独占模式。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 43, edirectx_fnCDXInputSetJoystickExclusive, dx::entry<43>, dx_meta_43::command)
