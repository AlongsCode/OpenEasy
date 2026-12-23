#include "../components.hpp"

// 命令 0「绘图模式」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "模式",
        .m_szExplain = "当前未实现",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "绘图模式",
    .m_szEgName = "drawmode",
    .m_szExplain = "当前未实现",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 0, elogopanel_fn_drawmode,
    support_components::logo_command<support_components::LogoCommand::drawmode>, command)
