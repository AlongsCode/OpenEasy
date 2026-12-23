#include "../components.hpp"

// 命令 26「取对象角度」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取对象角度",
    .m_szEgName = "heading",
    .m_szExplain = "取得对象的角度",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_double,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 26, elogopanel_fn_heading,
    support_components::logo_command<support_components::LogoCommand::heading>, command)
