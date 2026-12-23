#include "../components.hpp"

// 命令 22「隐藏对象」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "隐藏对象",
    .m_szEgName = "hideturtlel",
    .m_szExplain = "隐藏当前操作的对象",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 22, elogopanel_fn_hideturtle,
    support_components::logo_command<support_components::LogoCommand::hideturtle>, command)
