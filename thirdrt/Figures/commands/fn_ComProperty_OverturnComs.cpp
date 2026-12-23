#include "../components.hpp"

// 命令 114「翻转」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(114, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "翻转方式",
        .m_szExplain = "可以为以下常量之一：#水平翻转、#垂直翻转。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "翻转",
    .m_szEgName = "Overturn",
    .m_szExplain = "",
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

EDK_DEFINE_NAMED_RAW_CMD(Figures, 114, figures_fn_ComProperty_OverturnComs,
    implement, command)
