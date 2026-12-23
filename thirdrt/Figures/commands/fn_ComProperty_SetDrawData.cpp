#include "../components.hpp"

// 命令 98「置自定义图形」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(98, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "绘图数据",
        .m_szExplain = "需提供符合特定规范的绘图数据（可由易公司提供的工具生成）。",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自定义图形",
    .m_szEgName = "SetDrawData",
    .m_szExplain = "设置自定义绘图数据，以令图形显示为自定义样式的图形。如果参数“绘图数据”的数据格式不合法，将返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 98, figures_fn_ComProperty_SetDrawData,
    implement, command)
