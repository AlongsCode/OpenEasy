#include "../components.hpp"

// 命令 24「取竖坐标」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取竖坐标",
    .m_szEgName = "ycor",
    .m_szExplain = "取得竖坐标",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_double,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 24, elogopanel_fn_ycor,
    support_components::logo_command<support_components::LogoCommand::ycor>, command)
