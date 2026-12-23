#include "../components.hpp"

// 命令 29「以作废」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "以作废",
    .m_szEgName = "cancellation",
    .m_szExplain = "已经不使用",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 29, elogopanel_fn_setturtle2,
    support_components::logo_command<support_components::LogoCommand::setturtle2>, command)
