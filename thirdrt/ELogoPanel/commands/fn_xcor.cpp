#include "../components.hpp"

// 命令 23「取横坐标」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取横坐标",
    .m_szEgName = "xcor",
    .m_szExplain = "取得横坐标",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_double,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 23, elogopanel_fn_xcor,
    support_components::logo_command<support_components::LogoCommand::xcor>, command)
