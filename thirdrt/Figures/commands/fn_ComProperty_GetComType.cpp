#include "../components.hpp"

// 命令 97「取图形类型」

namespace {
void implement(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    support_components::execute(97, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取图形类型",
    .m_szEgName = "GetFigureType",
    .m_szExplain = "如果图形是组合图形，返回值为-1；其它情况下返回值是枚举常量类型“图形类型”中的常量值之一。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(Figures, 97, figures_fn_ComProperty_GetComType,
    implement, command)
