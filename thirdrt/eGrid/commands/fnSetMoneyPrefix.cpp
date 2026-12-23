#include "command.hpp"

// 命令 34「置货币前缀」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    constexpr std::wstring_view prefixes[] = {L"＄", L"￥", L"€ ", L"￡"};
    const int col = a.integer(1), choice = a.integer(2);
    if (valid_col(*grid, col) && grid->column(col).type == CellType::Money && choice >= 1 && choice <= 5) {
        grid->column(col).money = choice == 5 ? wide(a, 3) : std::wstring(prefixes[choice - 1]);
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
        .m_szExplain = "需要置货币前缀的列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "货币类型",
        .m_szExplain = "货币型单元格的货币类型，值为以下常量值之一: 1、#人民币； 2、#美元； 3、#欧元；4、#英镑；5、#自定义货币。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "自定义前缀",
        .m_szExplain = "货币型单元格的显示前缀，仅当货币类型为自定义货币时有效。如果本参数被省略，默认值为空。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置货币前缀",
    .m_szEgName = "SetMoneyPrefix",
    .m_szExplain = "设置货币型单元格的显示前缀。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 34, egrid_fnSetMoneyPrefix,
    egrid::run_command<&implement>, command)
