#include "../components.hpp"

// 命令 21「显示对象」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "显示对象",
    .m_szEgName = "showturtle",
    .m_szExplain = "显示当前操作的对象",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 21, elogopanel_fn_showturtle,
    support_components::logo_command<support_components::LogoCommand::showturtle>, command)
