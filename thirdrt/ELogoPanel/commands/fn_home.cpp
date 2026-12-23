#include "../components.hpp"

// 命令 8「回家」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "回家",
    .m_szEgName = "home",
    .m_szExplain = "回到开始位置",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 8, elogopanel_fn_home,
    support_components::logo_command<support_components::LogoCommand::home>, command)
