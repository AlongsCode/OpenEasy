#include "command.hpp"

// 命令 18「置只读」

namespace {
void fnSetItemReadOnly(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto list = a.unit<ValueList>();
    if (!list)
        return;
    if (auto row = editable_row(*list, a.integer(1))) {
        row->readOnly = a.integer(2) != 0;
        result->m_bool = TRUE;
    }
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
    {
        .m_szName = "只读",
        .m_szExplain = "",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置只读",
    .m_szEgName = "SetItemReadOnly",
    .m_szExplain = "",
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

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 18, vclbase_SetItemReadOnly, vclbase::run_command<&fnSetItemReadOnly>, command)
