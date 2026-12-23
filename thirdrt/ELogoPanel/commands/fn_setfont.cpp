#include "../components.hpp"

// 命令 33「设置字体」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字体",
        .m_szExplain = "写出文字的字体，注意字体中的角度参数无效，字体的角度与对象的角度相同",
        .m_dtType = 0x00010004u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "设置字体",
    .m_szEgName = "setfont",
    .m_szExplain = "设置写文字使用的字体",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 33, elogopanel_fn_setfont,
    support_components::logo_command<support_components::LogoCommand::setfont>, command)
