#include "command.hpp"

// 命令 13「取文本」

namespace {
void fnGetCells(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    auto row = editable_row(*list, a.integer(1));
    int column = a.integer(2);
    if (row && (column == 0 || column == 1))
        result->m_pText = edk::host::clone_text(column == 0 ? row->key : row->value);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行",
        .m_szExplain = "行索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列",
        .m_szExplain = "列索引从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取文本",
    .m_szEgName = "GetCells",
    .m_szExplain = "失败返回空文本。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 13, vclbase_GetCells, vclbase::run_command<&fnGetCells>, command)
