#include "../components.hpp"

// 命令 34「取字体」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取字体",
    .m_szEgName = "getfont",
    .m_szExplain = "取得写文字使用的字体",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = 0x00010004u,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 34, elogopanel_fn_getfont,
    support_components::logo_command<support_components::LogoCommand::getfont>, command)
