#include "../components.hpp"

// 命令 5「落笔」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "落笔",
    .m_szEgName = "pendown",
    .m_szExplain = "对象走过的地方会留下痕迹",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 5, elogopanel_fn_pendown,
    support_components::logo_command<support_components::LogoCommand::pendown>, command)
