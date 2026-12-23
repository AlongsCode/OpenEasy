#include "../components.hpp"

// 命令 30「取当前对象号」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取当前对象号",
    .m_szEgName = "turtle",
    .m_szExplain = "取得当前对象的代号",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 30, elogopanel_fn_turtle,
    support_components::logo_command<support_components::LogoCommand::turtle>, command)
