#include "../components.hpp"

// 命令 20「画实心圆」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "半径",
        .m_szExplain = "圆的半径",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "画实心圆",
    .m_szEgName = "circlesolid",
    .m_szExplain = "画实心的圆，圆内部的颜色通过“置填充颜色”设置，注意本命令只支持“窗口”模式",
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

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 20, elogopanel_fn_circlesolid,
    support_components::logo_command<support_components::LogoCommand::circlesolid>, command)
