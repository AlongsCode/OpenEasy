#include "command.hpp"

// 命令 19「取字体属性」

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
        const auto f = grid->cell_font(p);
        result->m_int = (f.lfWeight == FW_BOLD ? 1 : 0) | (f.lfItalic ? 2 : 0) |
                        (f.lfUnderline ? 4 : 0) | (f.lfStrikeOut ? 8 : 0);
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
    .m_szName = "取字体属性",
    .m_szEgName = "GetFontAttr",
    .m_szExplain = "返回表格中指定单元格在显示时所使用字体的属性。返回值为以下常量值之一或之和：1、#粗体； 2、#斜体； 4、#下划线； 8、#删除线。失败返回 -1。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 19, egrid_fnGetFontAttr,
    egrid::run_command<&implement>, command)
