#include "command.hpp"

// 命令 47「加线条」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    const auto p = position(a);
    if (grid->valid(p)) {
        grid->cell(p).line = static_cast<unsigned>(a.integer(3, 1) ? a.integer(3, 1) : 1);
        grid->redraw();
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
    {
        .m_szName = "斜线种类",
        .m_szExplain = "需要添加的斜线类型。可以为以下常量值之一：1、#单斜线； 2、#双斜线； 3、#交叉线。如果本参数被省略，默认值为1。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "加线条",
    .m_szEgName = "AddLine",
    .m_szExplain = "为指定的单元格添加线条。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 47, egrid_fnAddLine,
    egrid::run_command<&implement>, command)
