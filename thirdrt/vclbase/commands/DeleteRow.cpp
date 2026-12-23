#include "command.hpp"

// 命令 31「删除行」

namespace {
void fnDeleteRow(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    int index = a.integer(1);
    if (!editable_row(*list, index))
        return;
    list->rows.erase(list->rows.begin() + index);
    list->redraw();
    result->m_bool = TRUE;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行索引",
        .m_szExplain = "从1开始，第0行为标题行不可以删除。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除行",
    .m_szEgName = "DeleteRow",
    .m_szExplain = "成功返回真，失败返回假。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 31, vclbase_DeleteRow, vclbase::run_command<&fnDeleteRow>, command)
