#include "../components.hpp"

// 命令 2「后退」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "步数",
        .m_szExplain = "后退的步数",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "后退",
    .m_szEgName = "back",
    .m_szExplain = "后退指定步",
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

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 2, elogopanel_fn_back,
    support_components::logo_command<support_components::LogoCommand::back>, command)
