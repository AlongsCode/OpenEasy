#include "command.hpp"

// 命令 9「置数据」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    result->m_bool = a.has(4) && grid->set_data(position(a), static_cast<CellType>(a.integer(3)), a.data[4], a.data[0].m_dtDataType);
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
        .m_szName = "数据类型",
        .m_szExplain = "指定要置入的数据类型，为以下常量值之一： 1: #表格常量.文本型； 5: #表格常量.选择型； 6: #表格常量.图片型； 9: #表格常量.组件型； 10: #表格常量.宽文本型；",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "数据",
        .m_szExplain = "要置入单元格的数据：如类型为图片型，则为字节集数据或图片文件名；如类型为选择型，则真为选中，假为取消选中；如类型为组件型，则为表格按钮等组件数据类型；如类型为宽文本型，则为Unicode文本字节集；日期型列也可直接置入日期时间型数据。",
        .m_dtType = abi::sdt_all,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置数据",
    .m_szEgName = "SetData",
    .m_szExplain = "设置指定单元格的值。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 9, egrid_fnSetData,
    egrid::run_command<&implement>, command)
