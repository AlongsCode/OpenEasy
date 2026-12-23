#include "../components.hpp"

// 命令 25「取坐标」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取坐标",
    .m_szEgName = "getxy",
    .m_szExplain = "取得横坐标与竖坐标",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_double,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 25, elogopanel_fn_getxy,
    support_components::logo_command<support_components::LogoCommand::getxy>, command)
