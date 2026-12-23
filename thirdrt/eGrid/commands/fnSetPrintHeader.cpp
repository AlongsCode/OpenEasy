#include "command.hpp"

// 命令 46「置打印表头」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const int size = a.integer(3, 20);
    const int alignment = a.integer(5, 2);
    grid->print_title = wide(a, 1);
    grid->print_font = wide(a, 2);
    grid->print_params = {size > 0 && size <= 100 ? size : 20, a.integer(4, 1),
                          alignment >= 1 && alignment <= 3 ? alignment : 2};
    result->m_bool = TRUE;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "表头名称",
        .m_szExplain = "表格打印时的表头名称。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "字体名称",
        .m_szExplain = "表格打印时的表头字体名称。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "字体尺寸",
        .m_szExplain = "表格打印时的表头字体尺寸。字体尺寸为0-100之间的整数。如果本参数被省略，默认值为20。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "是否为粗体",
        .m_szExplain = "如果本参数被省略，默认值为真。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "对齐方式",
        .m_szExplain = "表格打印时表头的对齐方式，可以为以下常量值之一: 1、#表格常量.左对齐； 2、#表格常量.居中对齐； 3、#表格常量.右对齐。如果本参数被省略，默认值为2。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置打印表头",
    .m_szEgName = "SetPrintHeader",
    .m_szExplain = "指定表格打印时的表头名称及字体。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 46, egrid_fnSetPrintHeader,
    egrid::run_command<&implement>, command)
