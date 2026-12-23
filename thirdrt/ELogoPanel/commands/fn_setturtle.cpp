#include "../components.hpp"

// 命令 28「激活对象」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "激活数",
        .m_szExplain = "激活对象的个数",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "激活对象",
    .m_szEgName = "setturtle",
    .m_szExplain = "激活指定个数的对象，如参数为5，则激活从0到5的对象，并且5号对象为当前使用的对象，范围是从0到19",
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

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 28, elogopanel_fn_setturtle,
    support_components::logo_command<support_components::LogoCommand::setturtle>, command)
