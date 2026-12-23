#include "../components.hpp"

// 命令 9「橡皮」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否为橡皮",
        .m_szExplain = "是否为橡皮模式",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "橡皮",
    .m_szEgName = "penerase",
    .m_szExplain = "如果参数为真，则对象走过的地方的图案会被清除，如果参数为假，则恢复画笔",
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

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 9, elogopanel_fn_penerase,
    support_components::logo_command<support_components::LogoCommand::penerase>, command)
