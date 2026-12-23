#include "command.hpp"

// 命令 40「置计算公式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const int left = a.integer(1), right = a.integer(2), operation = a.integer(3), target = a.integer(4);
    if (numeric_col(*grid, left) && numeric_col(*grid, right) && numeric_col(*grid, target) &&
        operation >= 1 && operation <= 4 && target != left && target != right) {
        std::erase_if(grid->formulas, [target](const Formula &rule) { return rule.result == target; });
        grid->formulas.push_back({left, right, static_cast<Arithmetic>(500 + operation), target});
        grid->recalculate();
        grid->redraw();
        result->m_bool = TRUE;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号1",
        .m_szExplain = "指定自动计算的第一列，该列必须为数值型或货币型。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列号2",
        .m_szExplain = "指定自动计算的第二列，该列必须为数值型或货币型。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "计算操作符",
        .m_szExplain = "指定自动计算的操作符，值为以下常量值之一：1、#表格常量.加；2、#表格常量.减；3、#表格常量.乘；4、#表格常量.除。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "结果列",
        .m_szExplain = "指定自动计算的结果列，该列必须为数值型或货币型。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置计算公式",
    .m_szEgName = "SetAutoCala",
    .m_szExplain = "指定表格中任意两个数字列可以进行简单的数学计算后将结果赋予表格中的另一列。成功返回真，失败返回假。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 40, egrid_fnSetAutoCala,
    egrid::run_command<&implement>, command)
