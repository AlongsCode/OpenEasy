#include "command.hpp"

// 命令 61「取列类型」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const int index = a.integer(1);
    result->m_int = valid_col(*grid, index) ? static_cast<int>(grid->column(index).type) : 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号",
        .m_szExplain = "列号从0开始",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取列类型",
    .m_szEgName = "GetColType",
    .m_szExplain = "取得指定单元列的数据类型。返回值为以下常量值之一: 0、失败； 1、#表格常量.文本型； 2、#表格常量.数值型； 3、#表格常量.日期型； 4、#表格常量.列表型； 5、#表格常量.选择型； 6、#表格常量.图片型； 7、#表格常量.货币型；8、#表格常量.不可编辑列表型；9、#表格常量.组件型；10、#表格常量.宽文本型。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 61, egrid_fnGetColType,
    egrid::run_command<&implement>, command)
