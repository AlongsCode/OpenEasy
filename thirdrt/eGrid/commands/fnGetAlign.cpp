#include "command.hpp"

// 命令 67「取对齐方式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const auto p = position(a);
    result->m_int = -1;
    if (grid->valid(p)) {
        auto align = grid->read_cell(p).format;
        result->m_int = align & DT_RIGHT ? 3 : align & DT_CENTER ? 2 : 1;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行号",
        .m_szExplain = "行号从0开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列号",
        .m_szExplain = "列号从0开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取对齐方式",
    .m_szEgName = "GetAlign",
    .m_szExplain = "取表格中指定单元格在显示时所使用的对齐方式。返回以下值之一：1、左对齐； 2、居中对齐； 3、右对齐； -1、失败。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 67, egrid_fnGetAlign,
    egrid::run_command<&implement>, command)
