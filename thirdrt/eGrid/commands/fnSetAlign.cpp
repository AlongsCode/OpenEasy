#include "command.hpp"

// 命令 25「置对齐方式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const auto value = a.integer(5);
    const UINT align = value == 2 ? DT_CENTER : value == 3 ? DT_RIGHT : DT_LEFT;
    result->m_bool = update_cells(*grid,range(*grid,a), [align](Position, Cell &cell) {
        cell.format = DT_NOPREFIX | DT_VCENTER | align | ((cell.format & DT_WORDBREAK) ? DT_WORDBREAK : DT_SINGLELINE);
    });
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "起始行",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始列",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "终止行",
        .m_szExplain = "如果本参数被省略，默认值为起始行。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "终止列",
        .m_szExplain = "如果本参数被省略，默认值为起始列。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "对齐方式",
        .m_szExplain = "表格文字的对齐方式，可以为以下常量值之一: 1、#表格常量.左对齐； 2、#表格常量.居中对齐； 3、#表格常量.右对齐。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置对齐方式",
    .m_szEgName = "SetAlign",
    .m_szExplain = "设置表格中指定区域在显示时所使用的对齐方式。成功返回真、失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 25, egrid_fnSetAlign,
    egrid::run_command<&implement>, command)
