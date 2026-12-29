#include "command.hpp"

// 命令 33「置日期格式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    constexpr std::wstring_view formats[] = {
        L"%Y年%m月%d日", L"%Y-%m-%d", L"%Y/%m/%d", L"%Y.%m.%d",
        L"%B %d, %Y", L"%m-%d-%Y", L"%d-%b-%Y", L"%m-%d-%y",
        L"%Y-%m-%d %H:%M", L"%Y-%m-%d %H:%M:%S", L"%H:%M", L"%H:%M:%S",
    };
    const int col = a.integer(1), choice = a.integer(2);
    if (valid_col(*grid, col) && choice >= 1 && choice <= static_cast<int>(std::size(formats)) && grid->column(col).type == CellType::Date) {
        grid->column(col).date = formats[choice - 1];
        grid->redraw();
        result->m_bool = TRUE;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号",
        .m_szExplain = "需要置日期格式的列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "日期格式",
        .m_szExplain = "日期格式的类型，值为以下常量值之一: 1、#表格常量.长日期格式； 2、#表格常量.短日期格式1； 3、#表格常量.短日期格式2； 4、#表格常量.短日期格式3、5、#表格常量.美式格式1；  6、#表格常量.美式格式2；   7、#表格常量.美式格式3；   8、#表格常量.美式格式4； 9、#表格常量.日期时间格式1； 10、#表格常量.日期时间格式2； 11、#表格常量.时间格式1； 12、#表格常量.时间格式2。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置日期格式",
    .m_szEgName = "SetDateFormat",
    .m_szExplain = "设置日期显示格式。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 33, egrid_fnSetDateFormat,
    egrid::run_command<&implement>, command)
