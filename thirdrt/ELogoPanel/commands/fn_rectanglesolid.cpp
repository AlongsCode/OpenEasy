#include "../components.hpp"

// 命令 18「画实心矩形」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "高度",
        .m_szExplain = "矩形的高度",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "宽度",
        .m_szExplain = "矩形的宽度",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "画实心矩形",
    .m_szEgName = "rectanglesolid",
    .m_szExplain = "画实心的矩形，矩形内部的颜色通过“置填充颜色”设置，注意本命令只支持“窗口”模式",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 18, elogopanel_fn_rectanglesolid,
    support_components::logo_command<support_components::LogoCommand::rectanglesolid>, command)
