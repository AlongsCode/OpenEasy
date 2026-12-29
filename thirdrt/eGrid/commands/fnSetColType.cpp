#include "command.hpp"

// 命令 30「置列类型」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    int value = a.integer(2);
    result->m_bool = value >= 1 && value <= 10 && grid->set_type(a.integer(1), static_cast<CellType>(value));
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
    {
        .m_szName = "单元格类型",
        .m_szExplain = "单元格的数据输入类型，值为以下常量值之一: 1、#表格常量.文本型； 2、#表格常量.数值型； 3、#表格常量.日期型；4、#表格常量.列表型； 5、#表格常量.选择型； 6、#表格常量.图片型；7、#表格常量.货币型；8、#表格常量.不可编辑列表型；9、#表格常量.组件型；10、#表格常量.宽文本型。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置列类型",
    .m_szEgName = "SetColType",
    .m_szExplain = "设置单元列所包含的数据类型。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 30, egrid_fnSetColType,
    egrid::run_command<&implement>, command)
