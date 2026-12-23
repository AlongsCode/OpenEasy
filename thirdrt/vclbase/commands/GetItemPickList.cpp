#include "command.hpp"

// 命令 17「取下拉列表文本」

namespace {
void fnGetItemPickList(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    if (auto row = editable_row(*list, a.integer(1)))
        result->m_pText = edk::host::clone_text(row->pickList);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "索引",
        .m_szExplain = "从0开始。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取下拉列表文本",
    .m_szEgName = "GetItemPickList",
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

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 17, vclbase_GetItemPickList, vclbase::run_command<&fnGetItemPickList>, command)
