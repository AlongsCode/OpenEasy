#include "../components.hpp"

// 命令 6「抬笔」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "抬笔",
    .m_szEgName = "penup",
    .m_szExplain = "对象走过的地方不会留下痕迹",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 6, elogopanel_fn_penup,
    support_components::logo_command<support_components::LogoCommand::penup>, command)
