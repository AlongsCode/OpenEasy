#include "../library.hpp"

// 命令 29「取鼠标滚动」

#ifndef __E_STATIC_LIB
namespace dx_meta_29 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "滚动方向",
        .m_szExplain = "鼠标滚轮的滚动方向,0为上，1为下。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "滚动距离",
        .m_szExplain = "鼠标滚动的距离。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取鼠标滚动",
    .m_szEgName = "GetMouseScroll",
    .m_szExplain = "获取鼠标滚轮滚动值。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 29, edirectx_fnCDXInputGetMouseScroll, dx::entry<29>, dx_meta_29::command)
