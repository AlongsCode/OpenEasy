#include "../components.hpp"

// 命令 10「填充颜色」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "填充颜色",
    .m_szEgName = "fill",
    .m_szExplain = "在对象所在的最小闭合图形中填充颜色，填充时使用画笔颜色。注意：使用本命令时需要把画笔尺寸设为1，否则系统会认为画笔所画图形为最小闭合图形",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 10, elogopanel_fn_fill,
    support_components::logo_command<support_components::LogoCommand::fill>, command)
