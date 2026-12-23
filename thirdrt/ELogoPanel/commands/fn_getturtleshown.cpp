#include "../components.hpp"

// 命令 36「取对象显示状态」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "对象索引",
        .m_szExplain = "待获得状态的对象的索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取对象显示状态",
    .m_szEgName = "getturtleshown",
    .m_szExplain = "取指定对象的显示状态，索引为空则返回当前对象，可视返回真，隐藏返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(ELogoPanel, 36, elogopanel_fn_getturtleshown,
    support_components::logo_command<support_components::LogoCommand::getturtleshown>, command)
