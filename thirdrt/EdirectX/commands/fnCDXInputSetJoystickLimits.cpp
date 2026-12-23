#include "../library.hpp"

// 命令 18「置控制器边界」

#ifndef __E_STATIC_LIB
namespace dx_meta_18 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横向最小",
        .m_szExplain = "横向(X轴)的最小值。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向最小",
        .m_szExplain = "纵向(Y轴)的最小值。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横向最大",
        .m_szExplain = "横向(X轴)的最大值。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向最大",
        .m_szExplain = "纵向(Y轴)的最大值。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置控制器边界",
    .m_szEgName = "SetJoystickLimits",
    .m_szExplain = "设置控制器位置边界(最大值和最小值)。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 18, edirectx_fnCDXInputSetJoystickLimits, dx::entry<18>, dx_meta_18::command)
