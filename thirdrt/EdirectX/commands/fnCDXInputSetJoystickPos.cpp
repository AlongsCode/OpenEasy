#include "../library.hpp"

// 命令 24「置控制器有界位置」

#ifndef __E_STATIC_LIB
namespace dx_meta_24 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横向位置",
        .m_szExplain = "横向(X轴)的位置。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向位置",
        .m_szExplain = "纵向(Y轴)的位置。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置控制器有界位置",
    .m_szEgName = "SetJoystickPos",
    .m_szExplain = "设置控制器有边界位置,不能超过最小和最大位置。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 24, edirectx_fnCDXInputSetJoystickPos, dx::entry<24>, dx_meta_24::command)
