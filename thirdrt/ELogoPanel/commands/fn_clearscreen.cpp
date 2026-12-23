#include "../components.hpp"

// 命令 7「清屏」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清屏",
    .m_szEgName = "clearscreen",
    .m_szExplain = "清空屏幕，回到初始状态",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 7, elogopanel_fn_clearscreen,
    support_components::logo_command<support_components::LogoCommand::clearscreen>, command)
