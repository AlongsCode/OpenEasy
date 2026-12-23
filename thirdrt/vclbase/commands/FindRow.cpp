#include "command.hpp"

// 命令 32「查找行」

namespace {
void fnFindRow(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    result->m_int = -1;
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    auto key = a.text(1);
    auto found =
        std::find_if(list->rows.begin(), list->rows.end(), [&](const auto &row) { return row.key == key; });
    if (found != list->rows.end())
        result->m_int = static_cast<int>(found - list->rows.begin());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键名称",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "查找行",
    .m_szEgName = "FindRow",
    .m_szExplain = "成功返回行索引，失败返回-1。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 32, vclbase_FindRow, vclbase::run_command<&fnFindRow>, command)
