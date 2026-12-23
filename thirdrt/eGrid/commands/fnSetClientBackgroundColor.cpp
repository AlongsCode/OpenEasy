#include "command.hpp"

// 命令 70「客户区背景颜色」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    if (a.has(1)) {
        grid->num(ClientBackColor) = a.integer(1);
        grid->redraw();
    }
    result->m_int = grid->num(ClientBackColor);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "颜色值",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "客户区背景颜色",
    .m_szEgName = "ClientBackgroundColor",
    .m_szExplain = "设置并返回窗口边框以内所有单元格以外的区域背景颜色。如果省略参数，则直接返回当前客户区背景颜色。由于新增了同名属性，此方法已被隐藏。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 70, egrid_fnSetClientBackgroundColor,
    egrid::run_command<&implement>, command)
