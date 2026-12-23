#include "command.hpp"

// 命令 27「取值」

namespace {
void fnGetItemValue(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    if (auto row = list->find_row(a.text(1)))
        result->m_pText = edk::host::clone_text(row->value);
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
    .m_szName = "取值",
    .m_szEgName = "GetItemValue",
    .m_szExplain = "根据指定的键名称，取值。失败返回空文本。",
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

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 27, vclbase_GetItemValue, vclbase::run_command<&fnGetItemValue>, command)
