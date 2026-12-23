#include "../components.hpp"

// 命令 31「取激活对象数」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取激活对象数",
    .m_szEgName = "turtles",
    .m_szExplain = "取得被激活对象的数目",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 31, elogopanel_fn_turtles,
    support_components::logo_command<support_components::LogoCommand::turtles>, command)
