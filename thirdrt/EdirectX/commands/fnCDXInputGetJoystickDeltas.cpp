#include "../library.hpp"

// 命令 32「取控制器偏移位置」

#ifndef __E_STATIC_LIB
namespace dx_meta_32 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横向位置",
        .m_szExplain = "横向(X轴)的位置。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "纵向位置",
        .m_szExplain = "纵向(Y轴)的位置。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取控制器偏移位置",
    .m_szEgName = "GetJoystickDeltas",
    .m_szExplain = "获取控制器偏移位置,与上一次位置之差。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 32, edirectx_fnCDXInputGetJoystickDeltas, dx::entry<32>, dx_meta_32::command)
